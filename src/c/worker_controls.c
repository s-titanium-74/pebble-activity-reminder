#include <pebble.h>

#include "worker_controls.h"
#include "worker_storage.h"
#include "activity_summary_storage.h"

static bool s_reminder_available = true;
static uint32_t s_acknowledged_at;
static uint16_t s_acknowledgment_session;
static bool s_acknowledgment_received;
static bool s_summary_available;
static uint16_t s_stopped_session;

static void vibrate_reminder(ReminderVibration pattern) {
  switch (pattern) {
    case REMINDER_VIBRATION_SHORT:
      vibes_short_pulse();
      break;
    case REMINDER_VIBRATION_DOUBLE:
      vibes_double_pulse();
      break;
    case REMINDER_VIBRATION_LONG:
      vibes_long_pulse();
      break;
  }
}

static int32_t write_setting(int key, int32_t value) {
  const int result = persist_write_int(key, value);
  return result == sizeof(value) ? 0 : result < 0 ? result : E_INTERNAL;
}

int32_t worker_active_interval(void) {
  return app_worker_is_running() && worker_monitoring_enabled() &&
         !persist_read_bool(WORKER_MONITORING_PAUSED_KEY)
      ? worker_read_settings().interval_minutes * ACTIVITY_MINUTE_SECONDS : 0;
}

int32_t worker_monitoring_paused(void) {
  return worker_monitoring_enabled() && persist_read_bool(WORKER_MONITORING_PAUSED_KEY);
}

int32_t worker_is_running(void) {
  return app_worker_is_running();
}

int32_t worker_settings_value(int32_t field) {
  const WorkerSettings settings = worker_read_settings();
  switch (field) {
    case 0: return settings.interval_minutes;
    case 1: return settings.window_minutes;
    case 2: return settings.step_threshold;
    case 3: return settings.vibration;
    default: return E_INVALID_ARGUMENT;
  }
}

int32_t worker_save_settings(int32_t interval, int32_t window, int32_t steps, int32_t vibration) {
  const WorkerSettings previous = worker_read_settings();
  WorkerSettings settings = {
    .version = WORKER_SETTINGS_VERSION,
    .detection_generation = previous.detection_generation,
    .interval_minutes = interval,
    .window_minutes = window,
    .step_threshold = steps,
    .vibration = vibration,
  };
  const WorkerSettingsValidation validation = worker_validate_settings(&settings);
  if (validation != SETTINGS_VALID) {
    return validation;
  }

  const bool detection_changed = worker_detection_changed(&previous, &settings);
  settings.detection_generation += detection_changed;
  const int written = persist_write_data(WORKER_SETTINGS_KEY, &settings, sizeof(settings));
  if (written != sizeof(settings)) {
    return written < 0 ? written : E_INTERNAL;
  }
  if (detection_changed && worker_active_interval()) {
    AppWorkerMessage message = {0};
    app_worker_send_message(WORKER_SETTINGS_CHANGED, &message);
  }
  return 0;
}

int32_t worker_schedule_value(int32_t field) {
  const MonitoringSchedule schedule = worker_read_schedule();
  switch (field) {
    case 0: return schedule.enabled;
    case 1: return schedule.start_minute;
    case 2: return schedule.end_minute;
    default: return E_INVALID_ARGUMENT;
  }
}

int32_t worker_ensure_schedule(void) {
  if (app_worker_is_running() || !worker_read_schedule().enabled) {
    return APP_WORKER_RESULT_SUCCESS;
  }
  wakeup_cancel_all();
  return app_worker_launch();
}

int32_t worker_release_idle(void) {
  if (!worker_read_schedule().enabled && !worker_monitoring_enabled() && app_worker_is_running()) {
    return app_worker_kill();
  }
  return APP_WORKER_RESULT_SUCCESS;
}

int32_t worker_save_schedule(int32_t enabled, int32_t start, int32_t end) {
  if (!schedule_valid(start, end) || (enabled != 0 && enabled != 1)) {
    return E_INVALID_ARGUMENT;
  }
  const int32_t result = write_setting(WORKER_SCHEDULE_KEY, (start << 12) | (end << 1) | enabled);
  if (result) {
    return result;
  }
  if (app_worker_is_running()) {
    AppWorkerMessage message = {0};
    app_worker_send_message(WORKER_SCHEDULE_CHANGED, &message);
    worker_release_idle();
    return APP_WORKER_RESULT_SUCCESS;
  }
  return worker_ensure_schedule();
}

int32_t worker_start(void) {
  if (worker_active_interval()) {
    return APP_WORKER_RESULT_SUCCESS;
  }
  // Clear reservations from the earlier Wakeup trial.
  wakeup_cancel_all();
  if (app_worker_is_running()) {
    AppWorkerMessage message = {0};
    app_worker_send_message(WORKER_START_REQUESTED, &message);
    return APP_WORKER_RESULT_SUCCESS;
  }
  // The worker may not subscribe to messages until after the launch returns.
  const int32_t result = write_setting(WORKER_START_REQUEST_KEY, time(NULL));
  if (result) {
    return result;
  }
  const AppWorkerResult launched = app_worker_launch();
  if (launched == APP_WORKER_RESULT_ALREADY_RUNNING) {
    persist_delete(WORKER_START_REQUEST_KEY);
    AppWorkerMessage message = {0};
    app_worker_send_message(WORKER_START_REQUESTED, &message);
    return APP_WORKER_RESULT_SUCCESS;
  }
  if (launched != APP_WORKER_RESULT_SUCCESS && launched != APP_WORKER_RESULT_ASKING_CONFIRMATION) {
    persist_delete(WORKER_START_REQUEST_KEY);
  }
  return launched;
}

int32_t worker_acknowledge_activity(void) {
  if (!worker_active_interval()) {
    return APP_WORKER_RESULT_NOT_RUNNING;
  }
  s_acknowledged_at = time(NULL);
  s_acknowledgment_session = worker_current_session();
  s_acknowledgment_received = false;
  AppWorkerMessage message = {
    .data0 = (uint16_t)s_acknowledged_at,
    .data1 = s_acknowledged_at >> 16,
    .data2 = s_acknowledgment_session,
  };
  app_worker_send_message(WORKER_ACTIVITY_ACKNOWLEDGED, &message);
  return APP_WORKER_RESULT_SUCCESS;
}

int32_t worker_acknowledgment_received(void) {
  return s_acknowledgment_received && worker_current_session() == s_acknowledgment_session;
}

int32_t worker_stop(void) {
  if (!app_worker_is_running()) {
    return APP_WORKER_RESULT_NOT_RUNNING;
  }
  const uint32_t now = time(NULL);
  AppWorkerMessage message = {
    .data0 = (uint16_t)now, .data1 = now >> 16, .data2 = worker_current_session(),
  };
  app_worker_send_message(WORKER_STOP_REQUESTED, &message);
  return APP_WORKER_RESULT_SUCCESS;
}

static int32_t notice_seconds_left(WorkerNoticeKind kind, WorkerNotice *notice) {
  if (persist_read_data(worker_notice_key(kind), notice, sizeof(*notice)) != sizeof(*notice) ||
      notice->session != worker_current_session()) {
    return 0;
  }
  const uint32_t now = time(NULL);
  if (notice->issued_at > now || now - notice->issued_at >= WORKER_REMINDER_LIFETIME_SECONDS) {
    return 0;
  }
  return WORKER_REMINDER_LIFETIME_SECONDS - (now - notice->issued_at);
}

static int32_t read_notice(WorkerNotice *notice) {
  if (worker_monitoring_enabled()) {
    return worker_active_interval() ? notice_seconds_left(NOTICE_STARTED, notice) : 0;
  }
  return notice_seconds_left(NOTICE_SUMMARY, notice) ? -1 : 0;
}

bool worker_pending_notice(void) {
  WorkerNotice notice;
  return read_notice(&notice) != 0;
}

// Positive values are the start notice's seconds remaining. A summary is -1.
int32_t worker_take_notice(void) {
  WorkerNotice notice;
  const int32_t kind = read_notice(&notice);
  if (!kind || persist_delete(worker_notice_key(kind < 0 ? NOTICE_SUMMARY : NOTICE_STARTED)) < 0) {
    return 0;
  }
  if (kind < 0) {
    s_stopped_session = notice.session;
    s_summary_available = notice.summary_available;
  }
  return kind;
}

int32_t worker_summary_value(int32_t field) {
  ActivitySummary summary;
  if (!s_summary_available || worker_current_session() != s_stopped_session ||
      !activity_summary_load(&summary, s_stopped_session)) {
    return -1;
  }
  if (field == 0) {
    return summary.count > INT32_MAX ? INT32_MAX : (int32_t)summary.count;
  }
  return field == 1 ? summary.incomplete : -1;
}

static bool read_pending_reminder(WorkerReminder *reminder) {
  if (!worker_active_interval() ||
      persist_read_data(WORKER_REMINDER_KEY, reminder, sizeof(*reminder)) != sizeof(*reminder)) {
    return false;
  }
  const uint32_t now = time(NULL);
  const ScheduleWindow bound = worker_read_window();
  if (bound.day) {
    const MonitoringSchedule schedule = worker_read_schedule();
    const ScheduleWindow current = worker_schedule_window(schedule, now);
    if (schedule_window_finished(schedule, current, bound)) {
      return false;
    }
  }
  return reminder->session == worker_current_session() &&
         reminder->detection_generation == worker_read_settings().detection_generation &&
         reminder->issued_at <= now &&
         now - reminder->issued_at < WORKER_REMINDER_LIFETIME_SECONDS;
}

bool worker_pending_reminder(void) {
  WorkerReminder reminder;
  return read_pending_reminder(&reminder);
}

uint32_t worker_take_reminder(void) {
  if (!s_reminder_available) {
    return UINT32_MAX;
  }
  s_reminder_available = false;
  WorkerReminder reminder;
  if (!read_pending_reminder(&reminder) || persist_delete(WORKER_REMINDER_KEY) < 0 ||
      !worker_active_interval() || reminder.session != worker_current_session()) {
    return UINT32_MAX;
  }
  const WorkerSettings settings = worker_read_settings();
  if (reminder.detection_generation != settings.detection_generation) {
    return UINT32_MAX;
  }
  vibrate_reminder(settings.vibration);
  APP_LOG(APP_LOG_LEVEL_INFO, "Reminder displayed issued_at=%lu last_activity=%lu vibration=%ld",
          (unsigned long)reminder.issued_at, (unsigned long)reminder.last_activity_at,
          (long)settings.vibration);
  return reminder.last_activity_at;
}

uint32_t worker_elapsed_activity_minutes(uint32_t timestamp) {
  const uint32_t now = time(NULL);
  return timestamp <= now ? (now - timestamp) / 60 : 0;
}

static void on_worker_message(uint16_t type, AppWorkerMessage *message) {
  if (type == WORKER_REMINDER_REQUESTED) {
    s_reminder_available = true;
  } else if (type == WORKER_ACTIVITY_ACKNOWLEDGED_RESULT) {
    const uint32_t acknowledged_at = ((uint32_t)message->data1 << 16) | message->data0;
    if (acknowledged_at == s_acknowledged_at && message->data2 == s_acknowledgment_session) {
      s_acknowledgment_received = true;
    }
  }
}

bool worker_controls_subscribe(void) {
  return app_worker_message_subscribe(on_worker_message);
}
