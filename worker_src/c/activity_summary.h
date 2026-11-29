#pragma once

#include "inactivity.h"

typedef struct {
  uint32_t version;
  uint32_t session;
  time_t start;
  time_t cursor;
  uint32_t count;
  int32_t window_minutes;
  int32_t step_threshold;
  bool active;
  bool incomplete;
} ActivitySummary;

static inline time_t activity_summary_first_minute(time_t start) {
  const time_t remainder = start % ACTIVITY_MINUTE_SECONDS;
  return remainder ? start + ACTIVITY_MINUTE_SECONDS - remainder : start;
}

static inline InactivityHistory activity_summary_begin(const ActivitySummary *summary, time_t now) {
  const time_t end = now - now % ACTIVITY_MINUTE_SECONDS;
  const time_t first = activity_summary_first_minute(summary->start);
  const time_t overlap = (summary->window_minutes - 1) * ACTIVITY_MINUTE_SECONDS;
  const time_t next = summary->cursor > overlap ? summary->cursor - overlap : 0;
  return (InactivityHistory){.next_minute = next > first ? next : first, .end = end};
}

static inline void activity_summary_add(ActivitySummary *summary, InactivityHistory *history, int steps) {
  const InactivitySettings settings = {
    .window_minutes = summary->window_minutes,
    .step_threshold = summary->step_threshold,
  };
  inactivity_history_add(history, &settings, steps);
  if (history->window_size < settings.window_minutes || history->next_minute <= summary->cursor) {
    return;
  }
  if (history->unknown_minutes) {
    summary->incomplete = true;
  } else if (history->window_steps >= settings.step_threshold) {
    if (!summary->active && summary->count < UINT32_MAX) {
      summary->count++;
    }
    summary->active = true;
  } else {
    summary->active = false;
  }
}
