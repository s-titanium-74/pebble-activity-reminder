#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

typedef struct {
  uint8_t steps;
  bool is_invalid;
} HealthMinuteData;

static int samples[32];
static unsigned health_calls;
static uint32_t health_service_get_minute_history(HealthMinuteData *records, uint32_t capacity,
                                                  time_t *start, time_t *end) {
  health_calls++;
  for (uint32_t i = 0; i < capacity; i++) {
    const int steps = samples[*start / 60 + i];
    records[i].steps = steps < 0 ? 0 : steps;
    records[i].is_invalid = steps < 0;
  }
  *end = *start + capacity * 60;
  return capacity;
}

static int persist_get_size(int key) { (void)key; return 0; }
static int persist_read_data(int key, void *data, size_t size) {
  (void)key; (void)data; (void)size; return 0;
}
static int persist_write_data(int key, const void *data, size_t size) {
  (void)key; (void)data; return (int)size;
}
static int persist_read_int(int key) { (void)key; return 0; }

#include "../src/c/activity_summary_storage.h"

int main(void) {
  ActivitySummary summary = {
    .start = 30, .cursor = 60, .window_minutes = 2, .step_threshold = 20,
  };
  activity_summary_collect(&summary, 35);
  assert(!summary.incomplete && summary.cursor == 60);
  samples[1] = 10;
  samples[2] = 10;
  activity_summary_collect(&summary, 180);
  assert(summary.count == 1 && summary.active && summary.cursor == 180);
  activity_summary_collect(&summary, 180);
  assert(summary.count == 1);
  samples[3] = -1;
  activity_summary_collect(&summary, 240);
  assert(summary.count == 1 && summary.incomplete);

  const unsigned previous_calls = health_calls;
  activity_summary_collect(&summary, 1262304000);
  assert(health_calls == previous_calls && summary.incomplete);
  assert(summary.cursor == 1262304000);
  activity_summary_collect(&summary, 120);
  assert(health_calls == previous_calls && summary.cursor == 120);
  return 0;
}
