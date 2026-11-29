#pragma once

#include "worker_storage.h"
#include "../../worker_src/c/activity_summary.h"

enum { ACTIVITY_SUMMARY_VERSION = 1, SUMMARY_BATCH_MINUTES = 16 };

static inline bool activity_summary_load(ActivitySummary *summary, uint16_t session) {
  return persist_read_data(WORKER_ACTIVITY_SUMMARY_KEY, summary, sizeof(*summary)) == sizeof(*summary) &&
         summary->version == ACTIVITY_SUMMARY_VERSION && summary->session == session &&
         summary->window_minutes >= 1 && summary->window_minutes <= ACTIVITY_MAX_WINDOW &&
         summary->step_threshold >= 1 && summary->step_threshold <= summary->window_minutes * UINT8_MAX;
}

static inline bool activity_summary_save(const ActivitySummary *summary) {
  return persist_write_data(WORKER_ACTIVITY_SUMMARY_KEY, summary, sizeof(*summary)) == sizeof(*summary);
}

static inline void activity_summary_collect(ActivitySummary *summary, time_t now) {
  const time_t end = now - now % ACTIVITY_MINUTE_SECONDS;
  if (end < summary->cursor || (int64_t)end - summary->cursor > 2 * 60 * 60) {
    if (end < summary->cursor && now >= summary->start &&
        summary->cursor == activity_summary_first_minute(summary->start)) {
      return;
    }
    summary->incomplete = true;
    summary->start = now;
    summary->cursor = activity_summary_first_minute(now);
    summary->active = false;
    return;
  }
  InactivityHistory history = activity_summary_begin(summary, now);
  HealthMinuteData records[SUMMARY_BATCH_MINUTES];
  while (history.next_minute < history.end) {
    const time_t requested_start = history.next_minute;
    time_t requested_end = requested_start + SUMMARY_BATCH_MINUTES * ACTIVITY_MINUTE_SECONDS;
    if (requested_end > history.end) {
      requested_end = history.end;
    }
    time_t start = requested_start;
    time_t read_end = requested_end;
    const uint32_t capacity = (requested_end - requested_start) / ACTIVITY_MINUTE_SECONDS;
    const uint32_t count = health_service_get_minute_history(records, capacity, &start, &read_end);
    if (!count || count > capacity || start < requested_start || read_end > requested_end ||
        start % ACTIVITY_MINUTE_SECONDS ||
        read_end != start + (time_t)count * ACTIVITY_MINUTE_SECONDS) {
      while (history.next_minute < requested_end) {
        activity_summary_add(summary, &history, ACTIVITY_UNKNOWN_STEPS);
      }
      continue;
    }
    while (history.next_minute < start) {
      activity_summary_add(summary, &history, ACTIVITY_UNKNOWN_STEPS);
    }
    for (uint32_t i = 0; i < count; i++) {
      activity_summary_add(summary, &history,
                           records[i].is_invalid ? ACTIVITY_UNKNOWN_STEPS : records[i].steps);
    }
  }
  if (end > summary->cursor) {
    summary->cursor = end;
  }
}
