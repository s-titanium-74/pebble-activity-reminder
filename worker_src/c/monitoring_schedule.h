#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

enum { SCHEDULE_DAY_MINUTES = 24 * 60 };

typedef struct {
  uint16_t start_minute;
  uint16_t end_minute;
  bool enabled;
} MonitoringSchedule;

typedef struct {
  int32_t day;
  uint32_t end_at;
  uint32_t times;
  bool automatic;
} ScheduleWindow;

static inline bool schedule_valid(int start, int end) {
  return start >= 0 && start < SCHEDULE_DAY_MINUTES && end >= 0 && end < SCHEDULE_DAY_MINUTES && start != end;
}

static inline uint32_t schedule_times(MonitoringSchedule schedule) {
  return (uint32_t)schedule.start_minute * SCHEDULE_DAY_MINUTES + schedule.end_minute;
}

static inline ScheduleWindow schedule_window(MonitoringSchedule schedule, const struct tm *local,
                                             time_t now) {
  const int minute = local->tm_hour * 60 + local->tm_min;
  const bool overnight = schedule.start_minute > schedule.end_minute;
  const bool after_start = minute >= schedule.start_minute;
  const bool before_end = minute < schedule.end_minute;
  if (!schedule.enabled || !(overnight ? after_start || before_end : after_start && before_end)) {
    return (ScheduleWindow){0};
  }
  // Use the local date of the start, including for the part after midnight.
  int year = local->tm_year + 1900;
  int day = local->tm_yday;
  if (!after_start && --day < 0) {
    year--;
    const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    day = leap ? 365 : 364;
  }
  const int minutes_left = (schedule.end_minute - minute + SCHEDULE_DAY_MINUTES) % SCHEDULE_DAY_MINUTES;
  return (ScheduleWindow){
    .day = year * 366 + day + 1,
    .end_at = now + minutes_left * 60 - local->tm_sec,
    .times = schedule_times(schedule),
  };
}

static inline bool schedule_window_finished(MonitoringSchedule schedule, ScheduleWindow current,
                                            ScheduleWindow bound) {
  if (!bound.day) {
    return false;
  }
  if (!schedule.enabled) {
    return bound.automatic;
  }
  return current.day != bound.day && (schedule_times(schedule) == bound.times || bound.automatic);
}

static inline bool schedule_same_window(ScheduleWindow a, ScheduleWindow b) {
  return a.day == b.day && a.times == b.times;
}
