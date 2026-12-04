#include <pebble.h>
#include <stdio.h>
#include <string.h>

#include "worker_controls.h"
#include "worker_settings.h"

typedef enum {
  VIEW_HOME,
  VIEW_SETTINGS,
  VIEW_SETTING_EDITOR,
  VIEW_SCHEDULE,
  VIEW_TIME_EDITOR,
  VIEW_REMINDER,
  VIEW_STARTED,
  VIEW_SUMMARY,
} View;

typedef enum {
  OP_NONE,
  OP_START,
  OP_STOP,
  OP_SCHEDULE,
  OP_ACKNOWLEDGE,
} Operation;

enum {
  SETTING_VIBRATION = 3,
  SETTING_SCHEDULE,
  SETTING_SAVE,
  SETTING_COUNT,
  SCHEDULE_ENABLED = 0,
  SCHEDULE_START,
  SCHEDULE_END,
  SCHEDULE_SAVE,
  SCHEDULE_COUNT,
  REFRESH_MS = 250,
  WORKER_REPLY_MS = 3000,
};

static const struct {
  const char *label;
  const char *unit;
  int digits;
} s_fields[] = {
  {"Interval", "min", 2},
  {"Window", "min", 2},
  {"Step threshold", "steps", 5},
  {"Vibration", "", 0},
  {"Schedule", "", 0},
  {"Save", "", 0},
};

static const char *const s_schedule_labels[] = {"Schedule", "Start time", "End time", "Save"};
static const char *const s_vibrations[] = {"Short", "Double", "Long"};
static const char *const s_setting_errors[] = {
  [SETTINGS_INVALID_INTERVAL] = "Interval must be 2–60 min",
  [SETTINGS_INVALID_WINDOW] = "Window must fit interval",
  [SETTINGS_INVALID_STEPS] = "Steps must be 1–255 × window",
  [SETTINGS_INVALID_VIBRATION] = "Choose a vibration pattern",
};

static Window *s_window;
static Layer *s_canvas;
static AppTimer *s_refresh_timer;
static AppTimer *s_notice_timer;

static View s_view;
static View s_previous_view;
static bool s_launched_by_worker;
static bool s_exiting;
static int s_interval;
static bool s_paused;
static int s_next_start;
static const char *s_status = "";
static const char *s_settings_error = "";
static const char *s_schedule_error = "";
static int32_t s_settings[SETTING_SCHEDULE];
static int32_t s_schedule[SCHEDULE_SAVE];
static int s_setting_row;
static int s_schedule_row;
static int s_edit_value;
static int s_edit_digit;
static uint32_t s_elapsed_minutes;
static bool s_has_activity;
static int32_t s_activity_count;
static bool s_activity_incomplete;
static Operation s_operation;
static uint64_t s_operation_deadline;
static const char *s_operation_success;

static void format_time(char buffer[6], int minute) {
  snprintf(buffer, 6, "%02u:%02u", (unsigned)(minute / 60) % 24, (unsigned)(minute % 60));
}

static bool schedule_time_disabled(int row) {
  return !s_schedule[SCHEDULE_ENABLED] && (row == SCHEDULE_START || row == SCHEDULE_END);
}

typedef struct {
  GContext *ctx;
  GRect area;
  bool time2;
  GFont title;
  GFont body;
  GFont small;
  GColor accent;
  GColor highlight;
  GColor muted;
  int header_height;
  int line_height;
} Layout;

static void draw_text(Layout *layout, const char *text, GFont font, GColor color,
                      GRect box, GTextAlignment alignment) {
  if (layout->time2) {
    // Match the original glyph positions with the C SDK's font metrics.
    box.origin.y -= font == layout->title ? 5 : font == layout->body ? 4 : 2;
  }
  graphics_context_set_text_color(layout->ctx, color);
  graphics_draw_text(layout->ctx, text, font, box, GTextOverflowModeWordWrap, alignment, NULL);
}

static void draw_centered(Layout *layout, const char *text, GFont font, GColor color,
                          int y, int height) {
  const GRect area = layout->area;
  draw_text(layout, text, font, color, GRect(area.origin.x + 3, area.origin.y + y,
            area.size.w - 6, height), GTextAlignmentCenter);
}

static void draw_at(Layout *layout, const char *text, GFont font, GColor color, int x, int y) {
  draw_text(layout, text, font, color, GRect(x, y, layout->area.size.w - x, 30), GTextAlignmentLeft);
}

static void draw_title(Layout *layout, const char *title) {
  if (layout->time2) {
    const bool small = s_view == VIEW_REMINDER || s_view == VIEW_STARTED ||
                       s_view == VIEW_SETTING_EDITOR || s_view == VIEW_TIME_EDITOR;
    draw_at(layout, title, small ? layout->body : layout->title, layout->accent, 8, small ? 5 : 2);
    return;
  }
  draw_centered(layout, title, layout->title, layout->accent, 0, layout->header_height);
}

static void draw_status(Layout *layout, const char *status) {
  if (status[0]) {
    if (layout->time2) {
      if (s_view == VIEW_SETTINGS || s_view == VIEW_SCHEDULE) {
        draw_at(layout, status, layout->small, layout->muted, 8, s_view == VIEW_SETTINGS ? 198 : 181);
      } else {
        draw_at(layout, status, layout->small, GColorBlack, 12, 197);
      }
      return;
    }
    const int height = layout->area.size.h > 180 ? 34 : 30;
    draw_centered(layout, status, layout->small, layout->muted,
                  layout->area.size.h - height, height);
  }
}

static void draw_action(Layout *layout, const char *button, const char *action, int y) {
  char text[32];
  snprintf(text, sizeof(text), "%s  %s", button, action);
  draw_centered(layout, text, layout->body, GColorBlack, y, 24);
}

static void draw_home_actions(Layout *layout, const char *select, const char *down) {
  if (layout->time2) {
    const char *const buttons[] = {"Select", "Down"};
    const char *const actions[] = {select, down};
    for (int i = 0; i < 2; i++) {
      const int y = 118 + i * 39;
      graphics_context_set_fill_color(layout->ctx, GColorFromRGB(255, 170, 170));
      graphics_fill_rect(layout->ctx, GRect(12, y, 70, 28), 0, GCornerNone);
      draw_text(layout, buttons[i], layout->body, layout->accent, GRect(12, y + 1, 70, 28),
                GTextAlignmentCenter);
      draw_at(layout, actions[i], layout->body, GColorBlack, 96, y + 1);
    }
  } else {
    const int y = layout->area.size.h - 78;
    draw_action(layout, "Select", select, y);
    draw_action(layout, "Down", down, y + 24);
  }
}

static void draw_done(Layout *layout) {
  if (layout->time2) {
    draw_at(layout, "Back / Select  Done", layout->small, GColorBlack, 12, 185);
  } else {
    draw_action(layout, "Back / Select", "Done", layout->area.size.h - 25);
  }
}

static void draw_home(Layout *layout) {
  const char *monitoring = "Monitoring off";
  char detail[32] = "";
  if (s_paused) {
    monitoring = "Monitoring paused";
    snprintf(detail, sizeof(detail), "Health data unavailable");
  } else if (s_interval) {
    monitoring = "Monitoring on";
    snprintf(detail, sizeof(detail), "%d min", s_interval / 60);
  } else if (s_next_start >= 0) {
    char start[6];
    format_time(start, s_next_start);
    monitoring = "Waiting for schedule";
    snprintf(detail, sizeof(detail), "Next start %s", start);
  }
  const int y = layout->header_height + 5;
  draw_title(layout, "Activity Reminder");
  if (layout->time2) {
    draw_at(layout, monitoring, layout->body, GColorBlack, 12, 52);
    draw_at(layout, detail, layout->small, layout->muted, 12, 80);
  } else {
    draw_centered(layout, monitoring, layout->body, GColorBlack, y, 23);
    draw_centered(layout, detail, layout->small, layout->muted, y + 23, 20);
  }
  draw_home_actions(layout, s_interval ? "Stop" : "Start", "Settings");
  draw_status(layout, s_status);
}

static void draw_reminder(Layout *layout) {
  const int y = layout->header_height + 2;
  draw_title(layout, "Time to move");
  if (s_has_activity) {
    char minutes[20];
    snprintf(minutes, sizeof(minutes), "%lu min", (unsigned long)s_elapsed_minutes);
    if (layout->time2) {
      draw_at(layout, minutes, layout->title, GColorBlack, 12, 39);
      draw_at(layout, "since last activity", layout->body, GColorBlack, 12, 72);
    } else {
      draw_centered(layout, minutes, layout->title, GColorBlack, y, 27);
      draw_centered(layout, "since last activity", layout->small, layout->muted, y + 27, 20);
    }
  } else if (layout->time2) {
    draw_at(layout, "No activity recorded", layout->body, GColorBlack, 12, 52);
  } else {
    draw_centered(layout, "No activity recorded", layout->body, GColorBlack, y + 10, 26);
  }
  draw_home_actions(layout, "I moved", "Stop");
  draw_status(layout, s_status);
}

static void draw_summary(Layout *layout) {
  const int y = layout->header_height;
  draw_title(layout, "Activity summary");
  if (layout->time2) {
    draw_at(layout, "Monitoring stopped", layout->body, GColorBlack, 12, 52);
  } else {
    draw_centered(layout, "Monitoring stopped", layout->body, GColorBlack, y + 4, 23);
  }
  if (s_activity_count < 0) {
    if (layout->time2) {
      draw_at(layout, "Count unavailable", layout->body, GColorBlack, 12, 90);
    } else {
      draw_centered(layout, "Count unavailable", layout->body, GColorBlack, y + 37, 24);
    }
  } else {
    char count[12];
    snprintf(count, sizeof(count), "%ld", (long)s_activity_count);
    const char *periods = s_activity_count == 1 ? "activity period" : "activity periods";
    if (layout->time2) {
      draw_at(layout, count, layout->title, GColorBlack, 12, 82);
      draw_at(layout, periods, layout->body, GColorBlack, 12, 114);
      if (s_activity_incomplete) {
        draw_at(layout, "Health data incomplete", layout->small, layout->muted, 12, 146);
      }
    } else {
      draw_centered(layout, count, layout->title, GColorBlack, y + 32, 28);
      draw_centered(layout, periods, layout->body, GColorBlack, y + 60, 22);
      if (s_activity_incomplete) {
        draw_centered(layout, "Health data incomplete", layout->small, layout->muted, y + 82, 25);
      }
    }
  }
  draw_done(layout);
}

static void draw_row(Layout *layout, const char *label, const char *value,
                     int y, int height, bool selected, bool disabled) {
  const GRect area = layout->area;
  const GRect row = GRect(area.origin.x, area.origin.y + y, area.size.w, height);
  if (selected) {
    graphics_context_set_fill_color(layout->ctx, layout->highlight);
    graphics_fill_rect(layout->ctx, row, layout->time2 ? 0 : 3, GCornersAll);
  }
  GColor color = selected ? GColorWhite : disabled ? layout->muted : GColorBlack;
  const int top = layout->time2 ? 2 : height > layout->line_height ? (height - layout->line_height) / 2 : 0;
  const int inset = layout->time2 ? 8 : 4;
  GRect text = grect_inset(row, GEdgeInsets(top, inset, 0, inset));
  if (layout->time2) {
    text.size.h = 28;
  }
  const GFont font = !layout->time2 && (disabled || height <= layout->line_height) ?
                     layout->small : layout->body;
  draw_text(layout, label, font, color, text, GTextAlignmentLeft);
  if (value) {
    draw_text(layout, value, font, color, text, GTextAlignmentRight);
  }
}

static void draw_settings(Layout *layout) {
  draw_title(layout, "Settings");
  const int height = layout->time2 ? 26 : (layout->area.size.h - layout->header_height - 30) / SETTING_COUNT;
  for (int row = 0; row < SETTING_COUNT; row++) {
    char value[20] = "";
    if (row < SETTING_VIBRATION) {
      snprintf(value, sizeof(value), "%ld%s", (long)s_settings[row],
               row < 2 ? " min" : "");
    } else if (row == SETTING_VIBRATION) {
      snprintf(value, sizeof(value), "%s", s_vibrations[s_settings[row]]);
    }
    draw_row(layout, s_fields[row].label, value, layout->header_height + row * height,
             height, s_setting_row == row, false);
  }
  draw_status(layout, s_settings_error);
}

static void draw_schedule(Layout *layout) {
  draw_title(layout, "Schedule");
  const int height = layout->time2 ? 32 : (layout->area.size.h - layout->header_height - 32) / SCHEDULE_COUNT;
  for (int row = 0; row < SCHEDULE_COUNT; row++) {
    char time[6];
    const char *value = "";
    if (row == SCHEDULE_ENABLED) {
      value = s_schedule[row] ? "On" : "Off";
    } else if (row != SCHEDULE_SAVE) {
      format_time(time, s_schedule[row]);
      value = time;
    }
    draw_row(layout, s_schedule_labels[row], value, layout->header_height + row * height,
             height, s_schedule_row == row, schedule_time_disabled(row));
  }
  draw_status(layout, s_schedule_error);
}

static void draw_digits(Layout *layout, const char *digits, int first, int last) {
  const int width = 22;
  const int length = strlen(digits);
  const int x = layout->area.origin.x + (layout->area.size.w - width * length) / 2;
  const int y = layout->area.origin.y + layout->header_height + 17;
  for (int i = 0; i < length; i++) {
    const bool selected = i >= first && i <= last;
    const GRect box = GRect(x + i * width, y, width, 29);
    const char glyph[] = {digits[i], '\0'};
    if (selected) {
      graphics_context_set_fill_color(layout->ctx, layout->highlight);
      graphics_fill_rect(layout->ctx, box, 3, GCornersAll);
    }
    draw_text(layout, glyph, layout->title, selected ? GColorWhite : GColorBlack, box,
              GTextAlignmentCenter);
  }
}

static void draw_time2_editor(Layout *layout) {
  graphics_context_set_fill_color(layout->ctx, layout->highlight);
  if (s_view == VIEW_TIME_EDITOR) {
    char time[6];
    format_time(time, s_edit_value);
    const char *minutes = time + 3;
    time[2] = '\0';
    draw_title(layout, s_schedule_labels[s_schedule_row]);
    graphics_fill_rect(layout->ctx, GRect(s_edit_digit ? 55 : 10, 57, 40, 34), 0, GCornerNone);
    draw_at(layout, time, layout->title, s_edit_digit ? GColorBlack : GColorWhite, 15, 60);
    draw_at(layout, ":", layout->title, GColorBlack, 48, 60);
    draw_at(layout, minutes, layout->title, s_edit_digit ? GColorWhite : GColorBlack, 60, 60);
    draw_at(layout, s_edit_digit ? "Up / Down  Change minutes" : "Up / Down  Change hours",
            layout->small, GColorBlack, 12, 142);
    draw_at(layout, s_edit_digit ? "Select  Done" : "Select  Minutes", layout->small,
            GColorBlack, 12, 167);
    return;
  }

  draw_title(layout, s_fields[s_setting_row].label);
  const int digits = s_fields[s_setting_row].digits;
  if (digits) {
    char text[12];
    snprintf(text, sizeof(text), "%0*u", digits, (unsigned)s_edit_value);
    graphics_fill_rect(layout->ctx, GRect(10 + s_edit_digit * 23, 57, 21, 34), 0, GCornerNone);
    for (int i = 0; i < digits; i++) {
      const char glyph[] = {text[i], '\0'};
      draw_at(layout, glyph, layout->title, i == s_edit_digit ? GColorWhite : GColorBlack,
              12 + i * 23, 60);
    }
    draw_at(layout, s_fields[s_setting_row].unit, layout->small, layout->muted, 12, 104);
    draw_at(layout, "Up / Down  Change digit", layout->small, GColorBlack, 12, 142);
  } else {
    for (int row = 0; row < 3; row++) {
      const int y = 45 + row * 32;
      const bool selected = row == s_edit_value;
      if (selected) {
        graphics_fill_rect(layout->ctx, GRect(0, y, layout->area.size.w, 32), 0, GCornerNone);
      }
      draw_at(layout, s_vibrations[row], layout->body, selected ? GColorWhite : GColorBlack, 12, y + 3);
    }
  }
  draw_at(layout, s_edit_digit + 1 < digits ? "Select  Next digit" : "Select  Done",
          layout->small, GColorBlack, 12, 167);
}

static void draw_editor(Layout *layout) {
  if (layout->time2) {
    draw_time2_editor(layout);
    return;
  }
  const int height = layout->area.size.h;
  if (s_view == VIEW_TIME_EDITOR) {
    char time[6];
    format_time(time, s_edit_value);
    draw_title(layout, s_schedule_labels[s_schedule_row]);
    draw_digits(layout, time, s_edit_digit ? 3 : 0, s_edit_digit ? 4 : 1);
    draw_centered(layout, s_edit_digit ? "Up / Down  Change minutes" : "Up / Down  Change hours",
                  layout->small, GColorBlack, height - 54, 25);
    draw_action(layout, "Select", s_edit_digit ? "Done" : "Minutes", height - 28);
  } else {
    draw_title(layout, s_fields[s_setting_row].label);
    const int digits = s_fields[s_setting_row].digits;
    if (digits) {
      char text[12];
      snprintf(text, sizeof(text), "%0*u", digits, (unsigned)s_edit_value);
      draw_digits(layout, text, s_edit_digit, s_edit_digit);
      draw_centered(layout, s_fields[s_setting_row].unit, layout->small, layout->muted,
                    layout->header_height + 48, 22);
      draw_centered(layout, "Up / Down  Change digit", layout->small, GColorBlack, height - 54, 25);
    } else {
      const int row_height = (height - layout->header_height - 28) / 3;
      for (int row = 0; row < 3; row++) {
        draw_row(layout, s_vibrations[row], NULL, layout->header_height + row * row_height,
                 row_height, s_edit_value == row, false);
      }
    }
    draw_action(layout, "Select", s_edit_digit + 1 < digits ? "Next digit" : "Done", height - 27);
  }
}

static void draw(Layer *layer, GContext *ctx) {
  GRect area = layer_get_bounds(layer);
  bool time2 = false;
#ifdef PBL_ROUND
  // Center the content in a square inside the circular display.
  const int side = (area.size.w < area.size.h ? area.size.w : area.size.h) * 7 / 10;
  area = grect_inset(area, GEdgeInsets((area.size.h - side) / 2, (area.size.w - side) / 2));
#elif defined(PBL_PLATFORM_EMERY)
  time2 = true;
#else
  area = grect_inset(area, GEdgeInsets(3, 6));
#endif
  const bool compact = area.size.h < 180;
  Layout layout = {
    .ctx = ctx,
    .area = area,
    .time2 = time2,
    .title = fonts_get_system_font(time2 ? FONT_KEY_GOTHIC_28_BOLD :
                                   compact ? FONT_KEY_GOTHIC_18_BOLD : FONT_KEY_GOTHIC_24_BOLD),
    .body = fonts_get_system_font(time2 ? FONT_KEY_GOTHIC_24_BOLD :
                                  compact ? FONT_KEY_GOTHIC_14_BOLD : FONT_KEY_GOTHIC_18_BOLD),
    .small = fonts_get_system_font(compact ? FONT_KEY_GOTHIC_14 : FONT_KEY_GOTHIC_18),
    .accent = time2 ? GColorFromRGB(85, 0, 85) : COLOR_FALLBACK(GColorPurple, GColorBlack),
    .highlight = time2 ? GColorFromRGB(170, 0, 85) : COLOR_FALLBACK(GColorJazzberryJam, GColorBlack),
    .muted = COLOR_FALLBACK(GColorDarkGray, GColorBlack),
    .header_height = time2 ? 36 : compact ? 23 : 30,
    .line_height = compact ? 18 : 22,
  };

  if (time2) {
    graphics_context_set_fill_color(ctx, GColorFromRGB(170, 170, 255));
    graphics_fill_rect(ctx, GRect(0, 0, area.size.w, layout.header_height), 0, GCornerNone);
  }

  switch (s_view) {
    case VIEW_HOME: draw_home(&layout); break;
    case VIEW_SETTINGS: draw_settings(&layout); break;
    case VIEW_SCHEDULE: draw_schedule(&layout); break;
    case VIEW_SETTING_EDITOR:
    case VIEW_TIME_EDITOR: draw_editor(&layout); break;
    case VIEW_REMINDER: draw_reminder(&layout); break;
    case VIEW_STARTED:
      draw_title(&layout, "Monitoring started");
      if (time2) {
        draw_done(&layout);
      } else {
        draw_action(&layout, "Back / Select", "Done", area.size.h - 26);
      }
      break;
    case VIEW_SUMMARY: draw_summary(&layout); break;
  }
}

static void redraw(void) {
  layer_mark_dirty(s_canvas);
}

static uint64_t now_ms(void) {
  time_t seconds;
  uint16_t milliseconds;
  time_ms(&seconds, &milliseconds);
  return (uint64_t)seconds * 1000 + milliseconds;
}

static void cancel_notice_timer(void) {
  if (s_notice_timer) {
    app_timer_cancel(s_notice_timer);
    s_notice_timer = NULL;
  }
}

static void exit_app(void) {
  s_exiting = true;
  window_stack_remove(s_window, false);
}

static void dismiss_notice(void) {
  cancel_notice_timer();
  if (s_launched_by_worker) {
    exit_app();
    return;
  }
  s_view = s_view == VIEW_SUMMARY ? VIEW_HOME : s_previous_view;
  s_status = "";
  redraw();
}

static void notice_expired(void *context) {
  (void)context;
  s_notice_timer = NULL;
  dismiss_notice();
}

static void open_notice(View view, uint32_t duration_ms) {
  if (s_view != VIEW_REMINDER && s_view != VIEW_STARTED && s_view != VIEW_SUMMARY) {
    s_previous_view = s_view;
  }
  s_view = view;
  s_status = "";
  cancel_notice_timer();
  if (duration_ms) {
    s_notice_timer = app_timer_register(duration_ms, notice_expired, NULL);
  }
  redraw();
}

static bool show_notice(void) {
  const int32_t notice = worker_take_notice();
  if (notice > 0) {
    open_notice(VIEW_STARTED, notice * 1000);
  } else if (notice < 0) {
    s_operation = OP_NONE;
    s_activity_count = worker_summary_value(0);
    s_activity_incomplete = worker_summary_value(1) > 0;
    worker_release_idle();
    open_notice(VIEW_SUMMARY, 0);
  }
  return notice != 0;
}

static bool show_reminder(void) {
  if (s_operation == OP_STOP) {
    return false;
  }
  const uint32_t last_activity = worker_take_reminder();
  if (last_activity == UINT32_MAX) {
    return false;
  }
  s_has_activity = last_activity != 0;
  s_elapsed_minutes = s_has_activity ? worker_elapsed_activity_minutes(last_activity) : 0;
  open_notice(VIEW_REMINDER, WORKER_REMINDER_LIFETIME_SECONDS * 1000);
  return true;
}

static int read_next_start(void) {
  return worker_schedule_value(SCHEDULE_ENABLED) ? worker_schedule_value(SCHEDULE_START) : -1;
}

static const char *const s_failures[] = {
  [OP_START] = "Start not confirmed",
  [OP_STOP] = "Stop not confirmed",
  [OP_SCHEDULE] = "Schedule worker unavailable",
  [OP_ACKNOWLEDGE] = "Activity not confirmed",
};

static void begin_operation(Operation operation, int delay, const char *status, const char *success) {
  s_operation = operation;
  s_operation_deadline = now_ms() + delay;
  s_operation_success = success;
  s_status = status;
}

static void confirm_schedule_worker(int result, const char *success) {
  if (result == APP_WORKER_RESULT_ASKING_CONFIRMATION ||
      (result == APP_WORKER_RESULT_SUCCESS && s_next_start >= 0 && !worker_is_running())) {
    begin_operation(OP_SCHEDULE, WORKER_START_REQUEST_LIFETIME_SECONDS * 1000,
                    result == APP_WORKER_RESULT_ASKING_CONFIRMATION ?
                    "Confirm replacement" : "Starting worker...", success);
  } else {
    s_status = result == APP_WORKER_RESULT_SUCCESS || result == APP_WORKER_RESULT_ALREADY_RUNNING ?
               success : s_failures[OP_SCHEDULE];
  }
}

static void start_worker(void) {
  const int result = worker_start();
  APP_LOG(APP_LOG_LEVEL_INFO, "Worker start returned %d", result);
  if (result == APP_WORKER_RESULT_SUCCESS || result == APP_WORKER_RESULT_ASKING_CONFIRMATION) {
    begin_operation(OP_START, WORKER_START_REQUEST_LIFETIME_SECONDS * 1000,
                    result == APP_WORKER_RESULT_ASKING_CONFIRMATION ?
                    "Confirm replacement" : "Starting...", "");
  } else {
    s_status = "Could not start";
  }
}

static void stop_worker(void) {
  const int result = worker_stop();
  APP_LOG(APP_LOG_LEVEL_INFO, "Worker stop returned %d", result);
  if (result == APP_WORKER_RESULT_SUCCESS) {
    begin_operation(OP_STOP, WORKER_REPLY_MS, "Stopping...", "");
  } else {
    s_status = "Could not stop";
  }
}

static void acknowledge_activity(void) {
  const int result = worker_acknowledge_activity();
  if (result == APP_WORKER_RESULT_SUCCESS) {
    begin_operation(OP_ACKNOWLEDGE, WORKER_REPLY_MS, "Recording...", "");
  } else {
    s_status = "Could not record";
    APP_LOG(APP_LOG_LEVEL_INFO, "Worker acknowledge returned %d", result);
  }
}

static bool operation_finished(void) {
  switch (s_operation) {
    case OP_START: return s_interval > 0;
    case OP_SCHEDULE: return worker_is_running();
    case OP_ACKNOWLEDGE: return worker_acknowledgment_received();
    case OP_STOP: // A stop completes when the summary notice arrives.
    case OP_NONE: return false;
  }
  return false;
}

static void refresh(void *context) {
  (void)context;
  s_refresh_timer = NULL;
  if (s_exiting) {
    return;
  }
  s_refresh_timer = app_timer_register(REFRESH_MS, refresh, NULL);

  const int interval = worker_active_interval();
  const bool paused = worker_monitoring_paused();
  const int next_start = read_next_start();
  bool changed = interval != s_interval || paused != s_paused || next_start != s_next_start;
  s_interval = interval;
  s_paused = paused;
  s_next_start = next_start;

  if (show_notice()) {
    return;
  }

  if (operation_finished()) {
    const Operation completed = s_operation;
    s_operation = OP_NONE;
    s_status = s_operation_success;
    if (completed == OP_ACKNOWLEDGE && s_view == VIEW_REMINDER) {
      dismiss_notice();
      return;
    }
    changed = true;
  } else if (s_operation && now_ms() >= s_operation_deadline) {
    s_status = s_failures[s_operation];
    s_operation = OP_NONE;
    changed = true;
  }

  if ((s_view == VIEW_REMINDER || s_view == VIEW_STARTED) &&
      !s_operation && !s_interval && !s_status[0]) {
    dismiss_notice();
    return;
  }
  if (!show_reminder() && changed) {
    redraw();
  }
}

static int moved_row(int row, int direction, int count) {
  return (row + direction + count) % count;
}

static void handle_settings(ButtonId button) {
  if (button != BUTTON_ID_SELECT) {
    s_setting_row = moved_row(s_setting_row, button == BUTTON_ID_UP ? -1 : 1, SETTING_COUNT);
  } else if (s_setting_row < SETTING_SCHEDULE) {
    s_edit_value = s_settings[s_setting_row];
    s_edit_digit = 0;
    s_view = VIEW_SETTING_EDITOR;
  } else if (s_setting_row == SETTING_SCHEDULE) {
    for (int row = 0; row < SCHEDULE_SAVE; row++) {
      s_schedule[row] = worker_schedule_value(row);
    }
    s_schedule_row = SCHEDULE_ENABLED;
    s_schedule_error = "";
    s_view = VIEW_SCHEDULE;
  } else {
    const int result = worker_save_settings(s_settings[0], s_settings[1], s_settings[2],
                                            s_settings[SETTING_VIBRATION]);
    if (result == SETTINGS_VALID) {
      s_view = VIEW_HOME;
      s_status = "Settings saved";
    } else if (result > SETTINGS_VALID && result <= SETTINGS_INVALID_VIBRATION) {
      s_settings_error = s_setting_errors[result];
    } else {
      s_settings_error = "Could not save settings";
    }
  }
}

static void handle_schedule(ButtonId button) {
  if (button != BUTTON_ID_SELECT) {
    const int direction = button == BUTTON_ID_UP ? -1 : 1;
    do {
      s_schedule_row = moved_row(s_schedule_row, direction, SCHEDULE_COUNT);
    } while (schedule_time_disabled(s_schedule_row));
    return;
  }

  s_schedule_error = "";
  if (s_schedule_row == SCHEDULE_ENABLED) {
    s_schedule[SCHEDULE_ENABLED] = !s_schedule[SCHEDULE_ENABLED];
  } else if (s_schedule_row < SCHEDULE_SAVE) {
    s_edit_value = s_schedule[s_schedule_row];
    s_edit_digit = 0;
    s_view = VIEW_TIME_EDITOR;
  } else if (s_schedule[SCHEDULE_START] == s_schedule[SCHEDULE_END]) {
    s_schedule_error = "Choose different times";
  } else {
    const int result = worker_save_schedule(s_schedule[SCHEDULE_ENABLED],
                                            s_schedule[SCHEDULE_START], s_schedule[SCHEDULE_END]);
    if (result < 0) {
      s_schedule_error = "Could not save schedule";
    } else {
      s_next_start = read_next_start();
      s_view = VIEW_HOME;
      confirm_schedule_worker(result, "Schedule saved");
    }
  }
}

static void handle_editor(ButtonId button) {
  const int direction = button == BUTTON_ID_UP ? 1 : -1;
  if (s_view == VIEW_TIME_EDITOR) {
    if (button == BUTTON_ID_SELECT) {
      if (!s_edit_digit) {
        s_edit_digit = 1;
      } else {
        s_schedule[s_schedule_row] = s_edit_value;
        s_view = VIEW_SCHEDULE;
      }
    } else {
      const int hours = s_edit_value / 60;
      const int minutes = s_edit_value % 60;
      s_edit_value = s_edit_digit ? hours * 60 + moved_row(minutes, direction, 60) :
                     moved_row(hours, direction, 24) * 60 + minutes;
    }
    return;
  }

  const int digits = s_fields[s_setting_row].digits;
  if (button == BUTTON_ID_SELECT) {
    if (s_edit_digit + 1 < digits) {
      s_edit_digit++;
    } else {
      s_settings[s_setting_row] = s_edit_value;
      s_settings_error = "";
      s_view = VIEW_SETTINGS;
    }
  } else if (digits) {
    const int places[] = {1, 10, 100, 1000, 10000};
    const int place = places[digits - s_edit_digit - 1];
    const int digit = s_edit_value / place % 10;
    s_edit_value += (moved_row(digit, direction, 10) - digit) * place;
  } else {
    s_edit_value = moved_row(s_edit_value, -direction, 3);
  }
}

static void click(ClickRecognizerRef recognizer, void *context) {
  (void)context;
  const ButtonId button = click_recognizer_get_button_id(recognizer);
  if (s_view == VIEW_SUMMARY || s_view == VIEW_STARTED) {
    if (button == BUTTON_ID_BACK || button == BUTTON_ID_SELECT) {
      dismiss_notice();
    }
    return;
  }

  if (button == BUTTON_ID_BACK) {
    switch (s_view) {
      case VIEW_REMINDER: dismiss_notice(); return;
      case VIEW_TIME_EDITOR: s_view = VIEW_SCHEDULE; break;
      case VIEW_SETTING_EDITOR:
      case VIEW_SCHEDULE: s_view = VIEW_SETTINGS; break;
      case VIEW_SETTINGS:
        s_view = VIEW_HOME;
        s_status = "";
        break;
      default: exit_app(); return;
    }
    redraw();
    return;
  }
  if (s_operation) {
    return;
  }

  switch (s_view) {
    case VIEW_HOME:
      if (button == BUTTON_ID_SELECT) {
        if (s_interval) {
          stop_worker();
        } else {
          start_worker();
        }
      } else if (button == BUTTON_ID_DOWN) {
        for (int row = 0; row < SETTING_SCHEDULE; row++) {
          s_settings[row] = worker_settings_value(row);
        }
        s_setting_row = 0;
        s_settings_error = "";
        s_view = VIEW_SETTINGS;
      }
      break;
    case VIEW_REMINDER:
      if (button == BUTTON_ID_SELECT) {
        acknowledge_activity();
      } else if (button == BUTTON_ID_DOWN) {
        stop_worker();
      }
      break;
    case VIEW_SETTINGS: handle_settings(button); break;
    case VIEW_SCHEDULE: handle_schedule(button); break;
    case VIEW_SETTING_EDITOR:
    case VIEW_TIME_EDITOR: handle_editor(button); break;
    default: return;
  }
  redraw();
}

static void subscribe_clicks(void *context) {
  (void)context;
  window_single_click_subscribe(BUTTON_ID_BACK, click);
  window_single_click_subscribe(BUTTON_ID_UP, click);
  window_single_click_subscribe(BUTTON_ID_SELECT, click);
  window_single_click_subscribe(BUTTON_ID_DOWN, click);
}

int main(void) {
  const AppLaunchReason reason = launch_reason();
  if (reason == APP_LAUNCH_WAKEUP) {
    // Clear reservations left by earlier builds of the Wakeup comparison.
    wakeup_cancel_all();
    return 0;
  }
  s_launched_by_worker = reason == APP_LAUNCH_WORKER;
  if (s_launched_by_worker) {
    if (!worker_pending_notice() && !worker_pending_reminder()) {
      return 0;
    }
  } else if (reason != APP_LAUNCH_USER && reason != APP_LAUNCH_QUICK_LAUNCH) {
    return 0;
  }

  s_window = window_create();
  if (!s_window) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Activity Reminder could not open its window");
    return 0;
  }
  Layer *root = window_get_root_layer(s_window);
  s_canvas = layer_create(layer_get_bounds(root));
  if (!s_canvas) {
    window_destroy(s_window);
    return 0;
  }
  window_set_background_color(s_window, GColorWhite);
  layer_set_update_proc(s_canvas, draw);
  layer_add_child(root, s_canvas);
  window_set_click_config_provider(s_window, subscribe_clicks);

  const bool subscribed = worker_controls_subscribe();
  if (!subscribed) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Activity Reminder could not subscribe to its worker");
  }
  s_interval = worker_active_interval();
  s_paused = worker_monitoring_paused();
  s_next_start = read_next_start();
  if (show_notice() || show_reminder() || !s_launched_by_worker) {
    if (s_view == VIEW_HOME && s_next_start >= 0 && !worker_is_running()) {
      confirm_schedule_worker(worker_ensure_schedule(), "");
    }
    window_stack_push(s_window, false);
    s_refresh_timer = app_timer_register(REFRESH_MS, refresh, NULL);
    app_event_loop();
  }

  if (s_refresh_timer) {
    app_timer_cancel(s_refresh_timer);
  }
  cancel_notice_timer();
  if (subscribed) {
    app_worker_message_unsubscribe();
  }
  layer_destroy(s_canvas);
  window_destroy(s_window);
  return 0;
}
