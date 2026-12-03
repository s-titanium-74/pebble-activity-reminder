#include <pebble_worker.h>
#include <inttypes.h>

#include "../../src/c/worker_storage.h"
#include "../../src/c/activity_summary_storage.h"

enum { HEALTH_BATCH_MINUTES = 16 };

static AppTimer *s_timer;
static bool s_waiting_to_retry;
static InactivitySettings s_settings;
static InactivitySession s_session;
static uint16_t s_session_id;
static uint32_t s_detection_generation;
static time_t s_due_at;
static ScheduleWindow s_window;
static ScheduleWindow s_skipped_window;
static bool s_tick_subscribed;

static void schedule_check(time_t due_at, bool allow_retry);
static void cancel_check(void);
static bool reload_configuration(time_t now);
static void update_tick_subscription(void);
static void reconcile_schedule(time_t now);

static bool session_is_current(void) {
  return worker_monitoring_enabled() && !persist_read_bool(WORKER_MONITORING_PAUSED_KEY) &&
         s_session_id == worker_current_session();
}

static bool detection_is_current(void) {
  return s_detection_generation == worker_read_settings().detection_generation;
}

static bool write_state(int key, int32_t value) {
  if (persist_write_int(key, value) == sizeof(value)) {
    return true;
  }
  APP_LOG(APP_LOG_LEVEL_ERROR, "Could not save worker state for key %d", key);
  return false;
}

static void set_skipped_window(ScheduleWindow window) {
  if (!schedule_same_window(window, s_skipped_window)) {
    s_skipped_window = (ScheduleWindow){.day = window.day, .times = window.times};
    if (persist_write_data(WORKER_SKIPPED_WINDOW_KEY, &s_skipped_window, sizeof(s_skipped_window)) !=
        sizeof(s_skipped_window)) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Could not save skipped window");
    }
  }
}

static void bind_window(ScheduleWindow window, bool automatic) {
  window.automatic = automatic;
  if (schedule_same_window(window, s_window) &&
      window.end_at == s_window.end_at && window.automatic == s_window.automatic) {
    return;
  }
  if (!worker_write_window(&window)) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not save schedule window");
  }
  s_window = window;
}

static void publish_notice(WorkerNoticeKind kind, time_t now, bool launch, bool summary_available) {
  const WorkerNotice notice = {
    .issued_at = now, .session = worker_current_session(), .summary_available = summary_available,
  };
  if (persist_write_data(worker_notice_key(kind), &notice, sizeof(notice)) != sizeof(notice)) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not save monitoring notice");
  } else if (launch) {
    worker_launch_app();
  }
}

static void start_session(time_t now, ScheduleWindow window, bool automatic) {
  if (worker_monitoring_enabled() && !persist_read_bool(WORKER_MONITORING_PAUSED_KEY)) {
    return;
  }
  const WorkerSettings settings = worker_read_settings();
  const ActivitySummary summary = {
    .version = ACTIVITY_SUMMARY_VERSION,
    .session = (uint16_t)(worker_current_session() + 1),
    .start = now,
    .cursor = activity_summary_first_minute(now),
    .window_minutes = settings.window_minutes,
    .step_threshold = settings.step_threshold,
  };
  if (!activity_summary_save(&summary) || !write_state(WORKER_SESSION_KEY, summary.session) ||
      persist_write_bool(WORKER_MONITORING_PAUSED_KEY, false) < 0) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not initialize monitoring session");
    return;
  }
  bind_window(window, automatic);
  if (!write_state(WORKER_MONITORING_KEY, WORKER_MONITORING_ENABLED)) {
    return;
  }
  reload_configuration(now);
  if (automatic) {
    APP_LOG(APP_LOG_LEVEL_INFO, "Scheduled monitoring started");
    publish_notice(NOTICE_STARTED, now, true, false);
  }
}

static void stop_session(time_t end_at, time_t now, bool automatic) {
  // Invalidate any queued reminder before collecting the final Health minutes.
  if (!worker_monitoring_enabled() || !write_state(WORKER_MONITORING_KEY, 0)) {
    return;
  }
  cancel_check();
  s_session = (InactivitySession){0};
  persist_delete(WORKER_REMINDER_KEY);
  const uint16_t session = worker_current_session();
  ActivitySummary summary;
  bool summary_available = false;
  if (activity_summary_load(&summary, session)) {
    activity_summary_collect(&summary, end_at);
    const WorkerSettings settings = worker_read_settings();
    if (summary.window_minutes != settings.window_minutes || summary.step_threshold != settings.step_threshold) {
      summary.incomplete = true;
    }
    summary_available = activity_summary_save(&summary);
    if (!summary_available) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Could not save final activity summary");
    }
  }
  bind_window((ScheduleWindow){0}, false);
  APP_LOG(APP_LOG_LEVEL_INFO, "Monitoring stopped at=%lu scheduled=%d",
          (unsigned long)end_at, automatic);
  publish_notice(NOTICE_SUMMARY, now, automatic, summary_available);
}

static void reconcile_schedule(time_t now) {
  const MonitoringSchedule schedule = worker_read_schedule();
  const ScheduleWindow window = worker_schedule_window(schedule, now);
  const bool same_times = schedule_times(schedule) == s_window.times;
  if (worker_monitoring_enabled() && s_window.day) {
    if (schedule_window_finished(schedule, window, s_window)) {
      const time_t end_at = s_window.end_at;
      if (schedule.enabled && same_times) {
        set_skipped_window(s_window);
      }
      stop_session(schedule.enabled && same_times && end_at < now ? end_at : now, now, true);
      // Give the completed session's notice time to be consumed after a clock jump.
      return;
    }
    if (!schedule.enabled || !window.day) {
      bind_window((ScheduleWindow){0}, false);
    }
  }
  if (!window.day || schedule_same_window(window, s_skipped_window)) {
    return;
  }
  if (!worker_monitoring_enabled() ||
      (!s_window.day && persist_read_bool(WORKER_MONITORING_PAUSED_KEY))) {
    start_session(now, window, true);
  } else {
    // A running manual session keeps its original start and summary.
    bind_window(window, s_window.automatic);
  }
}

static void update_summary(time_t now, const InactivitySettings *settings, uint16_t session) {
  ActivitySummary summary;
  if (!activity_summary_load(&summary, session)) {
    return;
  }
  activity_summary_collect(&summary, now);
  if (summary.window_minutes != settings->window_minutes ||
      summary.step_threshold != settings->step_threshold) {
    summary.window_minutes = settings->window_minutes;
    summary.step_threshold = settings->step_threshold;
    summary.start = now;
    summary.cursor = activity_summary_first_minute(now);
    summary.active = false;
  }
  if (session_is_current() && !activity_summary_save(&summary)) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not save activity summary");
  }
}

static void read_history(InactivityHistory *history) {
  HealthMinuteData records[HEALTH_BATCH_MINUTES];
  while (history->next_minute < history->end) {
    const time_t requested_start = history->next_minute;
    time_t requested_end = requested_start + HEALTH_BATCH_MINUTES * ACTIVITY_MINUTE_SECONDS;
    if (requested_end > history->end) {
      requested_end = history->end;
    }
    time_t start = requested_start;
    time_t end = requested_end;
    const uint32_t capacity = (requested_end - requested_start) / ACTIVITY_MINUTE_SECONDS;
    const uint32_t count = health_service_get_minute_history(records, capacity, &start, &end);
    if (!count || count > capacity || start < requested_start || end > requested_end ||
        start % ACTIVITY_MINUTE_SECONDS || end != start + (time_t)count * ACTIVITY_MINUTE_SECONDS) {
      while (history->next_minute < requested_end) {
        inactivity_history_add(history, &s_settings, ACTIVITY_UNKNOWN_STEPS);
      }
      continue;
    }

    while (history->next_minute < start) {
      inactivity_history_add(history, &s_settings, ACTIVITY_UNKNOWN_STEPS);
    }
    for (uint32_t i = 0; i < count; i++) {
      inactivity_history_add(history, &s_settings,
                             records[i].is_invalid ? ACTIVITY_UNKNOWN_STEPS : records[i].steps);
    }
    // A short read can stop at a gap. Query the remaining range on the next iteration.
  }
}

static void present_reminder(time_t issued_at, time_t last_activity_at) {
  reconcile_schedule(issued_at);
  if (!session_is_current() || !detection_is_current()) {
    return;
  }
  const WorkerReminder reminder = {
    .issued_at = issued_at,
    .detection_generation = s_detection_generation,
    .last_activity_at = last_activity_at,
    .session = s_session_id,
  };
  const int result = persist_write_data(WORKER_REMINDER_KEY, &reminder, sizeof(reminder));
  if (result != sizeof(reminder)) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Could not save reminder (%d)", result);
    return;
  }
  if (session_is_current() && detection_is_current()) {
    APP_LOG(APP_LOG_LEVEL_INFO, "Reminder requested at=%lu last_activity=%lu",
            (unsigned long)issued_at, (unsigned long)last_activity_at);
    AppWorkerMessage message = {0};
    app_worker_send_message(WORKER_REMINDER_REQUESTED, &message);
    worker_launch_app();
  }
}

static void evaluate_monitoring(time_t now) {
  InactivityHistory history = inactivity_history_begin(&s_settings, &s_session, now);
  read_history(&history);
  if (!session_is_current()) {
    return;
  }
  if (!detection_is_current()) {
    schedule_check(now, true);
    return;
  }
  update_summary(now, &s_settings, s_session_id);
  const InactivityDecision decision = inactivity_evaluate(&s_settings, &s_session, &history, now);
  s_session.detected_at = history.detected_at;
  s_session.history_end = history.end;
  s_session.history_retry = decision.history_retry;
  if (decision.stop_monitoring) {
    APP_LOG(APP_LOG_LEVEL_INFO, "Monitoring stopped: Health history unavailable for one hour");
    cancel_check();
    s_session = (InactivitySession){0};
    const status_t result = persist_write_bool(WORKER_MONITORING_PAUSED_KEY, true);
    if (result < 0) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Could not save paused monitoring state (%d)", (int)result);
    }
    return;
  }

  APP_LOG(APP_LOG_LEVEL_INFO, "Inactivity check last_activity=%lu next=%lu status=%s",
          (unsigned long)decision.last_activity_at, (unsigned long)decision.next_check_at,
          decision.history_retry.interval_seconds ? "history_pending" :
          decision.request_reminder ? "reminder" : "waiting");

  time_t next_check_at = decision.next_check_at;
  if (decision.request_reminder) {
    s_session.reminded_at = time(NULL);
    next_check_at += s_session.reminded_at - now;
    schedule_check(next_check_at, true);
    present_reminder(s_session.reminded_at, decision.last_activity_at);
    return;
  }
  schedule_check(next_check_at, true);
}

static void check_history(void *context) {
  s_timer = NULL;
  const time_t now = time(NULL);
  reconcile_schedule(now);
  if (!session_is_current()) {
    return;
  }
  APP_LOG(APP_LOG_LEVEL_INFO, "Worker check due=%lu actual=%lu delay=%ld s",
          (unsigned long)s_due_at, (unsigned long)now, (long)now - (long)s_due_at);
  if (!reload_configuration(now)) {
    evaluate_monitoring(now);
  }
}

static void on_minute_tick(struct tm *tick_time, TimeUnits units_changed) {
  const time_t now = time(NULL);
  reconcile_schedule(now);
  if (s_waiting_to_retry) {
    s_waiting_to_retry = false;
    if (!reload_configuration(now)) {
      schedule_check(s_due_at, false);
    }
  }
  update_tick_subscription();
}

static void update_tick_subscription(void) {
  const bool needed = worker_read_schedule().enabled || s_waiting_to_retry;
  if (needed && !s_tick_subscribed) {
    tick_timer_service_subscribe(MINUTE_UNIT, on_minute_tick);
  } else if (!needed && s_tick_subscribed) {
    tick_timer_service_unsubscribe();
  }
  s_tick_subscribed = needed;
}

static void schedule_check(time_t due_at, bool allow_retry) {
  if (!session_is_current()) {
    return;
  }
  s_due_at = due_at;
  const time_t now = time(NULL);
  const uint32_t delay_ms = due_at > now ? (uint32_t)(due_at - now) * 1000 : 1;
  s_timer = app_timer_register(delay_ms, check_history, NULL);
  if (s_timer) {
    APP_LOG(APP_LOG_LEVEL_INFO, "Worker scheduled interval=%" PRId32 " s due=%lu",
            s_settings.interval_seconds, (unsigned long)s_due_at);
  } else {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Worker timer registration failed");
    if (allow_retry) {
      s_waiting_to_retry = true;
      update_tick_subscription();
    }
  }
}

static void cancel_check(void) {
  if (s_timer) {
    app_timer_cancel(s_timer);
    s_timer = NULL;
  }
  s_waiting_to_retry = false;
  update_tick_subscription();
}

// Returns true when it handled the check by stopping, starting, or rescheduling.
static bool reload_configuration(time_t now) {
  if (!worker_monitoring_enabled() || persist_read_bool(WORKER_MONITORING_PAUSED_KEY)) {
    cancel_check();
    s_session = (InactivitySession){0};
    return true;
  }

  const uint16_t session_id = worker_current_session();
  const WorkerSettings saved = worker_read_settings();
  const InactivitySettings next = {
    .interval_seconds = saved.interval_minutes * ACTIVITY_MINUTE_SECONDS,
    .window_minutes = saved.window_minutes,
    .step_threshold = saved.step_threshold,
  };
  const bool session_changed = !s_session.started_at || s_session_id != session_id;
  const bool clock_reset = !session_changed && inactivity_clock_needs_reset(&s_session, s_due_at, now);
  const bool new_session = session_changed || clock_reset;
  const bool rule_changed = s_settings.window_minutes != next.window_minutes ||
                            s_settings.step_threshold != next.step_threshold;
  if (!new_session && !rule_changed && s_settings.interval_seconds == next.interval_seconds &&
      s_detection_generation == saved.detection_generation) {
    return false;
  }

  cancel_check();
  s_session_id = session_id;
  s_detection_generation = saved.detection_generation;
  s_settings = next;
  update_summary(now, &next, session_id);
  if (new_session) {
    if (clock_reset) {
      APP_LOG(APP_LOG_LEVEL_INFO, "Watch clock changed: restarting monitoring at=%lu", (unsigned long)now);
    }
    s_session = (InactivitySession){.started_at = now};
    schedule_check(now + s_settings.interval_seconds, true);
  } else {
    if (rule_changed) {
      inactivity_forget_detection(&s_session, now);
    }
    s_session.history_retry = (HistoryRetry){0};
    evaluate_monitoring(now);
  }
  return true;
}

static void on_worker_message(uint16_t type, AppWorkerMessage *message) {
  const time_t now = time(NULL);
  if (type == WORKER_START_REQUESTED) {
    const ScheduleWindow window = worker_schedule_window(worker_read_schedule(), now);
    if (window.day) {
      set_skipped_window((ScheduleWindow){0});
    }
    start_session(now, window, false);
  } else if (type == WORKER_STOP_REQUESTED) {
    if (!worker_monitoring_enabled() || message->data2 != worker_current_session()) {
      return;
    }
    const ScheduleWindow window = worker_schedule_window(worker_read_schedule(), now);
    if (window.day) {
      set_skipped_window(window);
    }
    const time_t requested = (time_t)(((uint32_t)message->data1 << 16) | message->data0);
    stop_session(requested <= now && now - requested < WORKER_REMINDER_LIFETIME_SECONDS
                 ? requested : now, now, false);
  } else if (type == WORKER_SCHEDULE_CHANGED || type == WORKER_SETTINGS_CHANGED) {
    reconcile_schedule(now);
    reload_configuration(now);
    update_tick_subscription();
  } else if (type == WORKER_ACTIVITY_ACKNOWLEDGED && s_session.started_at &&
             message->data2 == s_session_id && session_is_current()) {
    const time_t acknowledged_at = ((uint32_t)message->data1 << 16) | message->data0;
    if (acknowledged_at < s_session.started_at || acknowledged_at > now ||
        acknowledged_at < s_session.acknowledged_at || acknowledged_at < s_session.reminded_at) {
      return;
    }
    if (acknowledged_at > s_session.acknowledged_at) {
      s_session.acknowledged_at = acknowledged_at;
      s_session.history_retry = (HistoryRetry){0};
      cancel_check();
      schedule_check(acknowledged_at + s_settings.interval_seconds, true);
      APP_LOG(APP_LOG_LEVEL_INFO, "Activity acknowledged at=%lu", (unsigned long)acknowledged_at);
    }
    app_worker_send_message(WORKER_ACTIVITY_ACKNOWLEDGED_RESULT, message);
  }
}

int main(void) {
  if (!app_worker_message_subscribe(on_worker_message)) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Worker could not subscribe to settings changes");
    return 0;
  }
  const WatchInfoVersion firmware = watch_info_get_firmware_version();
  APP_LOG(APP_LOG_LEVEL_INFO, "Activity Reminder worker started firmware=%u.%u.%u",
          (unsigned int)firmware.major, (unsigned int)firmware.minor, (unsigned int)firmware.patch);
  const time_t now = time(NULL);
  s_window = worker_read_window();
  if (persist_get_size(WORKER_SKIPPED_WINDOW_KEY) == sizeof(s_skipped_window)) {
    persist_read_data(WORKER_SKIPPED_WINDOW_KEY, &s_skipped_window, sizeof(s_skipped_window));
  }
  const time_t requested = persist_read_int(WORKER_START_REQUEST_KEY);
  if (requested) {
    persist_delete(WORKER_START_REQUEST_KEY);
  }
  if (requested && requested <= now && now - requested < WORKER_START_REQUEST_LIFETIME_SECONDS) {
    if (!worker_monitoring_enabled() || write_state(WORKER_MONITORING_KEY, 0)) {
      on_worker_message(WORKER_START_REQUESTED, NULL);
    }
  }
  reconcile_schedule(now);
  reload_configuration(now);
  update_tick_subscription();
  worker_event_loop();
  cancel_check();
  if (s_tick_subscribed) {
    tick_timer_service_unsubscribe();
  }
  app_worker_message_unsubscribe();
  APP_LOG(APP_LOG_LEVEL_INFO, "Activity Reminder worker stopped");
  return 0;
}
