#include <assert.h>
#include <time.h>

// Keep the SDK's clock declarations separate from the host C library's.
#define tm PebbleTm
#define strftime pebble_strftime
#define localtime pebble_localtime
#define gmtime pebble_gmtime
#define mktime pebble_mktime
#define main watch_main
#include "../src/c/main.c"
#undef main
#undef mktime
#undef gmtime
#undef localtime
#undef strftime
#undef tm

static int s_mock_interval;
static int s_mock_notice;
static uint32_t s_mock_reminder;
static int s_mock_summary[2];
static int32_t s_saved_schedule[SCHEDULE_SAVE];
static bool s_mock_running;
static bool s_mock_acknowledged;
static uint32_t s_mock_notice_duration;

int32_t worker_active_interval(void) { return s_mock_interval; }
int32_t worker_monitoring_paused(void) { return false; }
int32_t worker_is_running(void) { return s_mock_running; }
int32_t worker_start(void) { return APP_WORKER_RESULT_SUCCESS; }
int32_t worker_stop(void) {
  s_mock_interval = 0;
  return APP_WORKER_RESULT_SUCCESS;
}
int32_t worker_acknowledge_activity(void) { return APP_WORKER_RESULT_SUCCESS; }
int32_t worker_acknowledgment_received(void) { return s_mock_acknowledged; }
int32_t worker_take_notice(void) {
  const int notice = s_mock_notice;
  s_mock_notice = 0;
  return notice;
}
int32_t worker_release_idle(void) {
  s_mock_running = s_saved_schedule[SCHEDULE_ENABLED];
  return APP_WORKER_RESULT_SUCCESS;
}
int32_t worker_summary_value(int32_t field) {
  assert(!s_mock_interval);
  return s_mock_summary[field];
}
uint32_t worker_take_reminder(void) {
  const uint32_t reminder = s_mock_reminder;
  s_mock_reminder = UINT32_MAX;
  return reminder;
}
uint32_t worker_elapsed_activity_minutes(uint32_t timestamp) {
  assert(timestamp == 42);
  return 5;
}
int32_t worker_settings_value(int32_t field) {
  const int32_t settings[] = {30, 2, 20, REMINDER_VIBRATION_SHORT};
  return settings[field];
}
int32_t worker_save_settings(int32_t interval, int32_t window, int32_t steps, int32_t vibration) {
  const WorkerSettings settings = {.interval_minutes = interval, .window_minutes = window,
                                   .step_threshold = steps, .vibration = vibration};
  return worker_validate_settings(&settings);
}
int32_t worker_schedule_value(int32_t field) { return s_saved_schedule[field]; }
int32_t worker_save_schedule(int32_t enabled, int32_t start, int32_t end) {
  s_saved_schedule[SCHEDULE_ENABLED] = enabled;
  s_saved_schedule[SCHEDULE_START] = start;
  s_saved_schedule[SCHEDULE_END] = end;
  return APP_WORKER_RESULT_SUCCESS;
}

ButtonId click_recognizer_get_button_id(ClickRecognizerRef recognizer) {
  return *(const ButtonId *)recognizer;
}
void layer_mark_dirty(Layer *layer) { (void)layer; }
bool window_stack_remove(Window *window, bool animated) {
  (void)window;
  (void)animated;
  return true;
}
uint16_t time_ms(time_t *seconds, uint16_t *milliseconds) {
  *seconds = 10;
  *milliseconds = 0;
  return 0;
}
void app_log(uint8_t level, const char *file, int line, const char *format, ...) {
  (void)level;
  (void)file;
  (void)line;
  (void)format;
}
AppTimer *app_timer_register(uint32_t duration, AppTimerCallback callback, void *context) {
  (void)context;
  if (callback == notice_expired) {
    s_mock_notice_duration = duration;
    return (AppTimer *)&s_mock_notice_duration;
  }
  assert(callback == refresh && duration == REFRESH_MS);
  return (AppTimer *)&s_refresh_timer;
}
void app_timer_cancel(AppTimer *timer) {
  assert(timer == (AppTimer *)&s_mock_notice_duration);
  s_mock_notice_duration = 0;
}

static void press(ButtonId button) {
  click((ClickRecognizerRef)&button, NULL);
}

static void reset(bool launched_by_worker, bool monitoring) {
  s_view = VIEW_HOME;
  s_previous_view = VIEW_HOME;
  s_exiting = false;
  s_status = "";
  s_operation = OP_NONE;
  s_launched_by_worker = launched_by_worker;
  s_interval = s_mock_interval = monitoring ? 1800 : 0;
  s_mock_running = true;
  s_mock_acknowledged = false;
  s_mock_notice = 0;
  s_mock_reminder = UINT32_MAX;
  cancel_notice_timer();
  s_saved_schedule[SCHEDULE_ENABLED] = 0;
  s_saved_schedule[SCHEDULE_START] = 540;
  s_saved_schedule[SCHEDULE_END] = 1020;
  s_next_start = read_next_start();
}

static void test_summary(bool reminder, int count, bool incomplete, ButtonId dismiss) {
  reset(reminder, true);
  if (reminder) {
    s_mock_reminder = 42;
    assert(show_reminder());
    assert(s_view == VIEW_REMINDER && s_has_activity && s_elapsed_minutes == 5);
    assert(s_mock_notice_duration == 30000);
  }
  press(reminder ? BUTTON_ID_DOWN : BUTTON_ID_SELECT);
  refresh(NULL);
  assert(s_view != VIEW_SUMMARY && s_operation == OP_STOP);

  s_mock_summary[0] = count;
  s_mock_summary[1] = incomplete;
  s_mock_notice = -1;
  refresh(NULL);
  assert(s_view == VIEW_SUMMARY && !s_exiting && !s_operation);
  assert(s_activity_count == count && s_activity_incomplete == incomplete);
  assert(!s_mock_running && !s_mock_notice_duration);
  press(dismiss);
  assert(s_exiting == reminder);
  if (!reminder) {
    assert(s_view == VIEW_HOME && !s_interval);
  }
}

static void test_acknowledge(void) {
  reset(true, true);
  s_mock_reminder = 42;
  assert(show_reminder());
  press(BUTTON_ID_SELECT);
  refresh(NULL);
  assert(s_operation == OP_ACKNOWLEDGE && !s_exiting);
  s_mock_acknowledged = true;
  refresh(NULL);
  assert(s_exiting && s_operation == OP_NONE && s_mock_notice_duration == 0);
}

static void open_schedule(void) {
  press(BUTTON_ID_DOWN);
  press(BUTTON_ID_UP);
  press(BUTTON_ID_UP);
  press(BUTTON_ID_SELECT);
  assert(s_view == VIEW_SCHEDULE && s_schedule_row == SCHEDULE_ENABLED);
}

static void test_schedule(void) {
  reset(false, false);
  open_schedule();
  assert(schedule_time_disabled(SCHEDULE_START) && schedule_time_disabled(SCHEDULE_END));
  press(BUTTON_ID_DOWN);
  assert(s_schedule_row == SCHEDULE_SAVE);
  press(BUTTON_ID_UP);
  press(BUTTON_ID_SELECT);
  assert(!schedule_time_disabled(SCHEDULE_START) && !schedule_time_disabled(SCHEDULE_END));

  press(BUTTON_ID_DOWN);
  press(BUTTON_ID_SELECT);
  press(BUTTON_ID_UP);
  press(BUTTON_ID_SELECT);
  press(BUTTON_ID_DOWN);
  press(BUTTON_ID_SELECT);
  assert(s_view == VIEW_SCHEDULE && s_schedule[SCHEDULE_START] == 659);
  assert(s_saved_schedule[SCHEDULE_START] == 540);
  press(BUTTON_ID_UP);
  press(BUTTON_ID_UP);
  press(BUTTON_ID_SELECT);
  assert(s_view == VIEW_HOME && s_next_start == 659);
  assert(s_saved_schedule[SCHEDULE_ENABLED] && s_saved_schedule[SCHEDULE_START] == 659);
  assert(s_saved_schedule[SCHEDULE_END] == 1020);

  s_mock_interval = 1800;
  s_mock_notice = 18;
  refresh(NULL);
  assert(s_view == VIEW_STARTED && s_mock_notice_duration == 18000);
  notice_expired(NULL);
  assert(s_view == VIEW_HOME && s_interval == 1800);
  s_mock_interval = 0;
  s_mock_notice = -1;
  refresh(NULL);
  assert(s_view == VIEW_SUMMARY);
  press(BUTTON_ID_SELECT);
  assert(s_view == VIEW_HOME && !s_interval && s_next_start == 659);

  open_schedule();
  press(BUTTON_ID_SELECT);
  press(BUTTON_ID_UP);
  press(BUTTON_ID_SELECT);
  assert(!s_saved_schedule[SCHEDULE_ENABLED] && s_next_start == -1);
  assert(s_saved_schedule[SCHEDULE_START] == 659 && s_saved_schedule[SCHEDULE_END] == 1020);

  s_saved_schedule[SCHEDULE_START] = 540;
  s_saved_schedule[SCHEDULE_END] = 600;
  open_schedule();
  press(BUTTON_ID_SELECT);
  press(BUTTON_ID_DOWN);
  press(BUTTON_ID_DOWN);
  press(BUTTON_ID_SELECT);
  press(BUTTON_ID_DOWN);
  press(BUTTON_ID_SELECT);
  press(BUTTON_ID_SELECT);
  press(BUTTON_ID_DOWN);
  press(BUTTON_ID_SELECT);
  assert(s_view == VIEW_SCHEDULE && !strcmp(s_schedule_error, "Choose different times"));
  assert(!s_saved_schedule[SCHEDULE_ENABLED] && s_saved_schedule[SCHEDULE_END] == 600);

  reset(true, true);
  s_mock_notice = 30;
  assert(show_notice() && s_view == VIEW_STARTED);
  notice_expired(NULL);
  assert(s_exiting);
}

int main(void) {
  test_summary(false, 2, false, BUTTON_ID_BACK);
  test_summary(true, 1, true, BUTTON_ID_BACK);
  test_summary(false, -1, false, BUTTON_ID_BACK);
  test_summary(false, 0, false, BUTTON_ID_SELECT);
  test_summary(true, 2, false, BUTTON_ID_SELECT);
  test_acknowledge();
  test_schedule();
  puts("Summary and schedule UI tests passed");
}
