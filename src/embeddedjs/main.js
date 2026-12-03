import Poco from "commodetto/Poco";
import Button from "pebble/button";
import Timer from "timer";

const settingsFields = [
  { label: "Interval", digits: 2, unit: "min" },
  { label: "Window", digits: 2, unit: "min" },
  { label: "Step threshold", digits: 5, unit: "steps" },
  { label: "Vibration" },
  { label: "Schedule" },
  { label: "Save" },
];
const scheduleLabels = ["Schedule", "Start time", "End time", "Save"];
const vibrationPatterns = ["Short", "Double", "Long"];
const settingsErrors = [
  "",
  "Interval must be 2–60 min",
  "Window must fit interval",
  "Steps must be 1–255 x window",
  "Choose a vibration pattern",
];

const noReminder = 0xffffffff;
const launchedByWorker = Boolean(Natives.launched_by_worker());
let view = "home";
let previousView = "home";
let selection = 0;
let draft;
let edit;
let settingsStatus = "";
let scheduleSelection = 0;
let scheduleDraft;
let scheduleStatus = "";
let status = "";
let operation;
let noticeTimer;
let elapsedActivityMinutes;
let activityCount;
let activityIncomplete;
let interval = Natives.worker_active_interval();
let paused = Boolean(Natives.worker_monitoring_paused());
let nextStart = readNextStart();

const render = new Poco(screen);
const heading = new render.Font("Gothic-Bold", 24);
const large = new render.Font("Gothic-Bold", 28);
const body = new render.Font("Gothic-Regular", 18);
const white = render.makeColor(255, 255, 255);
const black = render.makeColor(0, 0, 0);
const lavender = render.makeColor(170, 170, 255);
const pink = render.makeColor(255, 170, 170);
const plum = render.makeColor(85, 0, 85);
const berry = render.makeColor(170, 0, 85);
const darkGray = render.makeColor(85, 85, 85);

function drawButtonAction(button, label, y) {
  const keyX = 12;
  const keyWidth = 70;
  const textX = keyX + Math.floor((keyWidth - render.getTextWidth(button, heading)) / 2);
  const textY = y + 3;
  render.fillRectangle(pink, keyX, y + 2, keyWidth, 28);
  render.drawText(button, heading, plum, textX, textY);
  render.drawText(label, heading, black, keyX + keyWidth + 14, textY);
}

function drawHome() {
  render.drawText("Activity Reminder", large, plum, 8, 2);
  const active = interval > 0;
  const monitoring = paused ? "Monitoring paused" : active ? "Monitoring on" :
    nextStart >= 0 ? "Waiting for schedule" : "Monitoring off";
  render.drawText(monitoring, heading, black, 12, 52);
  if (active) {
    render.drawText(`${interval / 60} min`, body, darkGray, 12, 80);
  } else if (paused) {
    render.drawText("Health data unavailable", body, darkGray, 12, 80);
  } else if (nextStart >= 0) {
    render.drawText(`Next start ${formatTime(nextStart)}`, body, darkGray, 12, 80);
  }
  drawButtonAction("Select", active ? "Stop" : "Start", 116);
  drawButtonAction("Down", "Settings", 155);
  render.drawText(status, body, black, 12, 197);
}

function drawRow(label, value, index, selected, rowHeight, disabled = false) {
  const y = 36 + index * rowHeight;
  const color = selected ? white : disabled ? darkGray : black;
  if (selected) {
    render.fillRectangle(berry, 0, y, render.width, rowHeight);
  }
  render.drawText(label, heading, color, 8, y + 2);
  if (value) {
    const x = render.width - 8 - render.getTextWidth(value, heading);
    render.drawText(value, heading, color, x, y + 2);
  }
}

function drawSettings() {
  render.drawText("Settings", large, plum, 8, 2);
  const values = [
    `${draft[0]} min`, `${draft[1]} min`, String(draft[2]), vibrationPatterns[draft[3]],
  ];
  settingsFields.forEach(({ label }, index) => {
    drawRow(label, values[index], index, index === selection, 26);
  });
  if (settingsStatus) {
    render.drawText(settingsStatus, body, darkGray, 8, 198);
  }
}

function drawSettingEditor() {
  const field = settingsFields[selection];
  render.drawText(field.label, heading, plum, 8, 5);
  if (field.digits) {
    const digits = String(edit.value).padStart(field.digits, "0");
    for (let index = 0; index < field.digits; index++) {
      const x = 12 + index * 23;
      const active = index === edit.digit;
      if (active) {
        render.fillRectangle(berry, x - 2, 57, 21, 34);
      }
      render.drawText(digits[index], large, active ? white : black, x, 60);
    }
    render.drawText(field.unit, body, darkGray, 12, 104);
    render.drawText("Up / Down  Change digit", body, black, 12, 142);
    const action = edit.digit + 1 < field.digits ? "Next digit" : "Done";
    render.drawText(`Select  ${action}`, body, black, 12, 167);
  } else {
    vibrationPatterns.forEach((label, index) => {
      const y = 45 + index * 32;
      const active = index === edit.value;
      if (active) {
        render.fillRectangle(berry, 0, y, render.width, 32);
      }
      render.drawText(label, heading, active ? white : black, 12, y + 3);
    });
    render.drawText("Select  Done", body, black, 12, 167);
  }
}

function readNextStart() {
  return Natives.worker_schedule_value(0) ? Natives.worker_schedule_value(1) : -1;
}

function formatTime(minute) {
  const hours = String(Math.floor(minute / 60)).padStart(2, "0");
  const minutes = String(minute % 60).padStart(2, "0");
  return `${hours}:${minutes}`;
}

function drawSchedule() {
  render.drawText("Schedule", large, plum, 8, 2);
  const values = [
    scheduleDraft[0] ? "On" : "Off", formatTime(scheduleDraft[1]), formatTime(scheduleDraft[2]),
  ];
  scheduleLabels.forEach((label, index) => {
    drawRow(label, values[index], index, index === scheduleSelection, 32, scheduleTimeDisabled(index));
  });
  render.drawText(scheduleStatus, body, darkGray, 8, 181);
}

function drawTimeEditor() {
  render.drawText(scheduleLabels[scheduleSelection], heading, plum, 8, 5);
  const [hours, minutes] = formatTime(edit.value).split(":");
  render.fillRectangle(berry, edit.digit ? 55 : 10, 57, 40, 34);
  render.drawText(hours, large, edit.digit ? black : white, 15, 60);
  render.drawText(":", large, black, 48, 60);
  render.drawText(minutes, large, edit.digit ? white : black, 60, 60);
  render.drawText(edit.digit ? "Up / Down  Change minutes" : "Up / Down  Change hours", body, black, 12, 142);
  render.drawText(edit.digit ? "Select  Done" : "Select  Minutes", body, black, 12, 167);
}

function openSettings() {
  draft = Array.from({ length: 4 }, (_, index) => Natives.worker_settings_value(index));
  selection = 0;
  settingsStatus = "";
  view = "settings";
}

function handleSettingsButton(button) {
  if (button !== "select") {
    const direction = button === "up" ? -1 : 1;
    selection = (selection + direction + settingsFields.length) % settingsFields.length;
    return;
  }
  if (selection < draft.length) {
    edit = { value: draft[selection], digit: 0 };
    view = "settingEditor";
    return;
  }
  if (settingsFields[selection].label === "Schedule") {
    scheduleDraft = Array.from({ length: 3 }, (_, index) => Natives.worker_schedule_value(index));
    scheduleSelection = 0;
    scheduleStatus = "";
    view = "schedule";
    return;
  }

  const result = Natives.worker_save_settings(...draft);
  if (result === 0) {
    view = "home";
    status = "Settings saved";
  } else {
    settingsStatus = settingsErrors[result] || "Could not save settings";
  }
}

function scheduleTimeDisabled(index) {
  return !scheduleDraft[0] && index > 0 && index < scheduleDraft.length;
}

function handleScheduleButton(button) {
  if (button !== "select") {
    const direction = button === "up" ? -1 : 1;
    do {
      scheduleSelection = (scheduleSelection + direction + scheduleLabels.length) % scheduleLabels.length;
    } while (scheduleTimeDisabled(scheduleSelection));
    return;
  }
  scheduleStatus = "";
  if (scheduleSelection === 0) {
    scheduleDraft[0] = 1 - scheduleDraft[0];
  } else if (scheduleSelection < scheduleDraft.length) {
    edit = { value: scheduleDraft[scheduleSelection], digit: 0 };
    view = "timeEditor";
  } else if (scheduleDraft[1] === scheduleDraft[2]) {
    scheduleStatus = "Choose different times";
  } else {
    const result = Natives.worker_save_schedule(...scheduleDraft);
    if (result < 0) {
      scheduleStatus = "Could not save schedule";
      return;
    }
    nextStart = readNextStart();
    view = "home";
    confirmScheduleWorker(result, "Schedule saved");
  }
}

function handleTimeEditorButton(button) {
  if (button === "select") {
    if (!edit.digit) {
      edit.digit = 1;
    } else {
      scheduleDraft[scheduleSelection] = edit.value;
      view = "schedule";
    }
    return;
  }
  const direction = button === "up" ? 1 : -1;
  const hours = Math.floor(edit.value / 60);
  const minutes = edit.value % 60;
  edit.value = edit.digit ? hours * 60 + (minutes + direction + 60) % 60 :
    ((hours + direction + 24) % 24) * 60 + minutes;
}

function handleEditorButton(button) {
  const { digits } = settingsFields[selection];
  if (button === "select") {
    if (digits && edit.digit + 1 < digits) {
      edit.digit++;
    } else {
      draft[selection] = edit.value;
      settingsStatus = "";
      view = "settings";
    }
    return;
  }

  const direction = button === "up" ? 1 : -1;
  if (digits) {
    const place = 10 ** (digits - edit.digit - 1);
    const digit = Math.floor(edit.value / place) % 10;
    const nextDigit = (digit + direction + 10) % 10;
    edit.value += (nextDigit - digit) * place;
  } else {
    edit.value = (edit.value - direction + vibrationPatterns.length) % vibrationPatterns.length;
  }
}

function drawReminder() {
  render.drawText("Time to move", heading, plum, 8, 5);
  if (elapsedActivityMinutes !== undefined) {
    render.drawText(`${elapsedActivityMinutes} min`, large, black, 12, 39);
    render.drawText("since last activity", heading, black, 12, 72);
  } else {
    render.drawText("No activity recorded", heading, black, 12, 52);
  }
  drawButtonAction("Select", "I moved", 116);
  drawButtonAction("Down", "Stop", 155);
  render.drawText(status, body, black, 12, 197);
}

function drawSummary() {
  render.drawText("Activity summary", large, plum, 8, 2);
  render.drawText("Monitoring stopped", heading, black, 12, 52);
  if (activityCount < 0) {
    render.drawText("Count unavailable", heading, black, 12, 90);
  } else {
    render.drawText(String(activityCount), large, black, 12, 82);
    render.drawText(activityCount === 1 ? "activity period" : "activity periods", heading, black, 12, 114);
    if (activityIncomplete) {
      render.drawText("Health data incomplete", body, darkGray, 12, 146);
    }
  }
  render.drawText("Back / Select  Done", body, black, 12, 185);
}

function draw() {
  render.begin();
  render.fillRectangle(white, 0, 0, render.width, render.height);
  render.fillRectangle(lavender, 0, 0, render.width, 36);
  if (view === "reminder") {
    drawReminder();
  } else if (view === "summary") {
    drawSummary();
  } else if (view === "settings") {
    drawSettings();
  } else if (view === "settingEditor") {
    drawSettingEditor();
  } else if (view === "schedule") {
    drawSchedule();
  } else if (view === "timeEditor") {
    drawTimeEditor();
  } else if (view === "started") {
    render.drawText("Monitoring started", heading, plum, 8, 5);
    render.drawText("Back / Select  Done", body, black, 12, 185);
  } else {
    drawHome();
  }
  render.end();
}

function openNotice(nextView, duration) {
  if (view !== "reminder" && view !== "started") {
    previousView = view;
  }
  view = nextView;
  status = "";
  Timer.clear(noticeTimer);
  noticeTimer = duration ? Timer.set(dismissNotice, duration) : undefined;
  draw();
}

function showReminder(activity) {
  elapsedActivityMinutes = activity ? Natives.worker_elapsed_activity_minutes(activity) : undefined;
  openNotice("reminder", 30000);
}

function showWorkerNotice() {
  const notice = Natives.worker_take_notice();
  if (notice > 0) {
    openNotice("started", notice * 1000);
  } else if (notice < 0) {
    operation = undefined;
    activityCount = Natives.worker_summary_value(0);
    activityIncomplete = Natives.worker_summary_value(1) > 0;
    Natives.worker_release_idle();
    openNotice("summary");
  }
  return notice !== 0;
}

function dismissNotice() {
  Timer.clear(noticeTimer);
  noticeTimer = undefined;
  if (launchedByWorker) {
    watch.exit();
    return;
  }
  view = previousView;
  status = "";
  draw();
}

function confirmScheduleWorker(result, success) {
  if (result === 5 || (result === 0 && nextStart >= 0 && !Natives.worker_is_running())) {
    status = result === 5 ? "Confirm replacement" : "Starting worker...";
    operation = { kind: "schedule", deadline: Date.now() + 20000, success };
  } else {
    status = result === 0 || result === 4 ? success : "Schedule worker unavailable";
  }
}

function startWorker() {
  const result = Natives.worker_start();
  if (result === 0 || result === 5) {
    status = result === 5 ? "Confirm replacement" : "Starting...";
    operation = { kind: "start", deadline: Date.now() + 20000 };
  } else {
    status = "Could not start";
  }
  console.log(`Worker start returned ${result}`);
}

function stopWorker() {
  const result = Natives.worker_stop();
  if (result === 0) {
    status = "Stopping...";
    operation = { kind: "stop", deadline: Date.now() + 3000 };
  } else {
    status = "Could not stop";
  }
  console.log(`Worker stop returned ${result}`);
}

function acknowledgeActivity() {
  const result = Natives.worker_acknowledge_activity();
  if (result === 0) {
    status = "Recording...";
    operation = { kind: "acknowledge", deadline: Date.now() + 3000 };
  } else {
    status = "Could not record";
    console.log(`Worker acknowledge returned ${result}`);
  }
}

function refresh() {
  const nextInterval = Natives.worker_active_interval();
  const nextPaused = Boolean(Natives.worker_monitoring_paused());
  const scheduledStart = readNextStart();
  let redraw = nextInterval !== interval || nextPaused !== paused || scheduledStart !== nextStart;
  interval = nextInterval;
  paused = nextPaused;
  nextStart = scheduledStart;

  if (showWorkerNotice()) return;

  if (operation) {
    const finished = operation.kind === "start" ? interval > 0 :
      operation.kind === "schedule" ? Natives.worker_is_running() :
      operation.kind === "acknowledge" && Natives.worker_acknowledgment_received();
    if (finished) {
      const completed = operation;
      operation = undefined;
      status = completed.success || "";
      if (completed.kind === "acknowledge" && view === "reminder") {
        dismissNotice();
        return;
      }
      redraw = true;
    } else if (Date.now() >= operation.deadline) {
      status = operation.kind === "start" ? "Start not confirmed" :
        operation.kind === "stop" ? "Stop not confirmed" :
        operation.kind === "schedule" ? "Schedule worker unavailable" : "Activity not confirmed";
      operation = undefined;
      redraw = true;
    }
  }

  if ((view === "reminder" || view === "started") && !operation && !interval && !status) {
    dismissNotice();
    return;
  }
  const activity = operation?.kind === "stop" ? noReminder : Natives.worker_take_reminder();
  if (activity !== noReminder) {
    showReminder(activity);
  } else if (redraw) {
    draw();
  }
}

const buttons = new Button({
  types: ["back", "up", "down", "select"],
  onPush(down, button) {
    // A launch from the watch menu can deliver the opening button's release here.
    if (!down) return;
    if (view === "summary" && (button === "back" || button === "select")) {
      if (launchedByWorker) {
        watch.exit();
      } else {
        view = "home";
        draw();
      }
      return;
    }
    if (view === "started" && (button === "back" || button === "select")) {
      dismissNotice();
      return;
    }
    if (button === "back") {
      if (view === "reminder") {
        dismissNotice();
      } else if (view === "timeEditor") {
        view = "schedule";
        draw();
      } else if (view === "schedule") {
        view = "settings";
        draw();
      } else if (view === "settingEditor") {
        view = "settings";
        draw();
      } else if (view === "settings") {
        view = "home";
        status = "";
        draw();
      } else {
        watch.exit();
      }
      return;
    }
    if (operation) return;

    if (view === "reminder") {
      if (button === "select") acknowledgeActivity();
      if (button === "down") stopWorker();
    } else if (view === "home") {
      if (button === "select") {
        if (interval) {
          stopWorker();
        } else {
          startWorker();
        }
      } else if (button === "down") {
        openSettings();
      }
    } else if (view === "settings") {
      handleSettingsButton(button);
    } else if (view === "settingEditor") {
      handleEditorButton(button);
    } else if (view === "schedule") {
      handleScheduleButton(button);
    } else if (view === "timeEditor") {
      handleTimeEditorButton(button);
    }
    draw();
  },
});

if (!showWorkerNotice()) {
  const initialActivity = Natives.worker_take_reminder();
  if (initialActivity !== noReminder) {
    showReminder(initialActivity);
  } else if (launchedByWorker) {
    watch.exit();
  } else {
    if (nextStart >= 0 && !Natives.worker_is_running()) {
      confirmScheduleWorker(Natives.worker_ensure_schedule(), "");
    }
    draw();
  }
}
Timer.repeat(refresh, 250);
