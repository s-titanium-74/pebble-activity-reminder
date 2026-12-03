#include <assert.h>
#include <stdio.h>

#include "../worker_src/c/monitoring_schedule.h"

static ScheduleWindow at(MonitoringSchedule schedule, int year, int day, int hour, int minute,
                         int second, time_t now) {
  const struct tm local = {
    .tm_year = year - 1900, .tm_yday = day, .tm_hour = hour, .tm_min = minute, .tm_sec = second,
  };
  return schedule_window(schedule, &local, now);
}

int main(void) {
  const MonitoringSchedule daily = {.enabled = true, .start_minute = 9 * 60, .end_minute = 17 * 60};
  const MonitoringSchedule overnight = {.enabled = true, .start_minute = 22 * 60, .end_minute = 6 * 60};
  assert(!schedule_valid(-1, 60));
  assert(!schedule_valid(60, 1440));
  assert(!schedule_valid(60, 60));
  assert(schedule_valid(overnight.start_minute, overnight.end_minute));
  assert(!at(daily, 2026, 10, 8, 59, 59, 100000).day);
  assert(at(daily, 2026, 10, 9, 0, 0, 100001).day);
  assert(at(daily, 2026, 10, 16, 59, 59, 100000).end_at == 100001);
  assert(!at(daily, 2026, 10, 17, 0, 0, 100001).day);
  assert(!at((MonitoringSchedule){0}, 2026, 10, 10, 0, 0, 100000).day);

  const ScheduleWindow before_midnight = at(overnight, 2024, 365, 23, 59, 59, 100000);
  const ScheduleWindow after_midnight = at(overnight, 2025, 0, 0, 0, 0, 100001);
  assert(before_midnight.day == after_midnight.day);
  assert(before_midnight.end_at == after_midnight.end_at);
  assert(!at(overnight, 2025, 0, 6, 0, 0, 121601).day);
  assert(at(overnight, 2025, 0, 22, 0, 0, 179201).day != after_midnight.day);

  ScheduleWindow bound = at(daily, 2026, 10, 9, 0, 0, 100000);
  const ScheduleWindow outside = {0};
  assert(!schedule_window_finished(daily, bound, bound));
  assert(schedule_window_finished(daily, outside, bound));
  MonitoringSchedule changed = daily;
  changed.end_minute--;
  assert(!schedule_window_finished(changed, outside, bound));
  changed.enabled = false;
  assert(!schedule_window_finished(changed, outside, bound));
  bound.automatic = true;
  assert(schedule_window_finished(changed, outside, bound));
  puts("Monitoring schedule tests passed");
}
