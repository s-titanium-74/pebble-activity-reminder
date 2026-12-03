#pragma once

#include "worker_settings.h"
#include "../../worker_src/c/monitoring_schedule.h"

typedef enum {
  NOTICE_STARTED = 1,
  NOTICE_SUMMARY = 2,
} WorkerNoticeKind;

typedef struct {
  uint32_t issued_at;
  uint16_t session;
  bool summary_available;
} WorkerNotice;

static inline int worker_notice_key(WorkerNoticeKind kind) {
  return kind == NOTICE_STARTED ? WORKER_START_NOTICE_KEY : WORKER_SUMMARY_NOTICE_KEY;
}

static inline MonitoringSchedule worker_read_schedule(void) {
  // Store times and enabled state in one atomic integer write.
  const uint32_t saved = persist_read_int(WORKER_SCHEDULE_KEY);
  const MonitoringSchedule schedule = {
    .start_minute = (saved >> 12) & 0x7ff,
    .end_minute = (saved >> 1) & 0x7ff,
    .enabled = saved & 1,
  };
  return schedule_valid(schedule.start_minute, schedule.end_minute) ? schedule :
      (MonitoringSchedule){.start_minute = 9 * 60, .end_minute = 17 * 60};
}

static inline ScheduleWindow worker_read_window(void) {
  ScheduleWindow window;
  if (persist_read_data(WORKER_SCHEDULE_WINDOW_KEY, &window, sizeof(window)) != sizeof(window)) {
    return (ScheduleWindow){0};
  }
  return window;
}

static inline bool worker_write_window(const ScheduleWindow *window) {
  return persist_write_data(WORKER_SCHEDULE_WINDOW_KEY, window, sizeof(*window)) == sizeof(*window);
}

static inline ScheduleWindow worker_schedule_window(MonitoringSchedule schedule, time_t now) {
  const struct tm *local = localtime(&now);
  return local ? schedule_window(schedule, local, now) : (ScheduleWindow){0};
}

static inline WorkerSettings worker_read_settings(void) {
  WorkerSettings settings;
  if (persist_get_size(WORKER_SETTINGS_KEY) == sizeof(settings) &&
      persist_read_data(WORKER_SETTINGS_KEY, &settings, sizeof(settings)) == sizeof(settings) &&
      settings.version == WORKER_SETTINGS_VERSION && worker_validate_settings(&settings) == SETTINGS_VALID) {
    return settings;
  }

  return (WorkerSettings){
    .version = WORKER_SETTINGS_VERSION,
    .interval_minutes = WORKER_DEFAULT_INTERVAL_MINUTES,
    .window_minutes = ACTIVITY_DEFAULT_WINDOW,
    .step_threshold = ACTIVITY_DEFAULT_STEPS,
    .vibration = REMINDER_VIBRATION_SHORT,
  };
}

static inline bool worker_monitoring_enabled(void) {
  const int32_t state = persist_read_int(WORKER_MONITORING_KEY);
  // Earlier builds stored the active interval here. Ten seconds was diagnostics.
  return state == WORKER_MONITORING_ENABLED ||
         (state >= WORKER_MIN_INTERVAL_SECONDS && state <= WORKER_MAX_INTERVAL_SECONDS);
}

static inline uint16_t worker_current_session(void) {
  return persist_read_int(WORKER_SESSION_KEY);
}
