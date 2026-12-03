const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");

const source = fs.readFileSync("src/embeddedjs/main.js", "utf8").replace(/^import .*;\n/gm, "");

function launch(Natives) {
  let timeout;
  let button;
  let refresh;
  let exited = false;
  let lines = [];
  const colors = new Map();
  const timer = {
    set: (callback, delay) => { timeout = { callback, delay }; return 1; },
    clear: () => { timeout = undefined; },
    repeat: callback => { refresh = callback; },
  };
  class Poco {
    constructor() { this.width = 200; this.height = 228; this.Font = class {}; }
    makeColor(...channels) { return channels.join(","); }
    getTextWidth() { return 0; }
    begin() { lines = []; colors.clear(); }
    fillRectangle() {}
    drawText(text, font, color) { lines.push(text); colors.set(text, color); }
    end() {}
  }
  class Button {
    constructor(options) { button = options.onPush; }
  }
  vm.runInNewContext(source, {
    Poco, Button, Timer: timer, Natives, screen: {}, console,
    watch: { exit: () => { exited = true; } },
  });
  return {
    press: (...keys) => keys.forEach(key => button(true, key)),
    refresh,
    get exited() { return exited; },
    get lines() { return lines; },
    colorOf: text => colors.get(text),
    get timeout() { return timeout; },
  };
}

function run({ reminder, count, incomplete, dismiss = "back" }) {
  let running = true;
  let enabled = true;
  let firstReminder = reminder;
  let notice = 0;
  const Natives = {
    launched_by_worker: () => Number(reminder),
    worker_active_interval: () => running && enabled ? 1800 : 0,
    worker_monitoring_paused: () => 0,
    worker_schedule_value: () => 0,
    worker_is_running: () => Number(running),
    worker_stop: () => { enabled = false; return 0; },
    worker_take_notice: () => { const result = notice; notice = 0; return result; },
    worker_release_idle: () => { running = false; },
    worker_summary_value: field => {
      assert.equal(enabled, false);
      return field === 0 ? count : incomplete;
    },
    worker_take_reminder: () => {
      if (firstReminder) { firstReminder = false; return 42; }
      return 0xffffffff;
    },
    worker_elapsed_activity_minutes: () => 5,
  };
  const app = launch(Natives);
  app.press(reminder ? "down" : "select");
  app.refresh();
  assert(!app.lines.includes("Activity summary"));
  notice = -1;
  app.refresh();
  assert(app.lines.includes("Activity summary"));
  assert(app.lines.includes(count < 0 ? "Count unavailable" : String(count)));
  assert.equal(app.lines.includes("Health data incomplete"), count >= 0 && Boolean(incomplete));
  assert.equal(app.exited, false);
  app.press(dismiss);
  assert.equal(app.exited, reminder);
  if (!reminder) assert(app.lines.includes("Monitoring off"));
}

run({ reminder: false, count: 2, incomplete: 0 });
run({ reminder: true, count: 1, incomplete: 1 });
run({ reminder: false, count: -1, incomplete: 0 });
run({ reminder: false, count: 0, incomplete: 0, dismiss: "select" });
run({ reminder: true, count: 2, incomplete: 0, dismiss: "select" });

function testSchedule() {
  let saved = [0, 540, 1020];
  let active = false;
  let notice = 0;
  let launchedByWorker = false;
  const Natives = {
    launched_by_worker: () => Number(launchedByWorker),
    worker_active_interval: () => active ? 1800 : 0,
    worker_monitoring_paused: () => 0,
    worker_schedule_value: field => saved[field],
    worker_settings_value: field => [30, 2, 20, 0][field],
    worker_save_schedule: (...values) => { saved = values; return 0; },
    worker_is_running: () => 1,
    worker_take_notice: () => { const result = notice; notice = 0; return result; },
    worker_release_idle: () => {},
    worker_summary_value: () => 0,
    worker_take_reminder: () => 0xffffffff,
  };
  const app = launch(Natives);
  const openSchedule = () => app.press("down", "up", "up", "select");
  openSchedule();
  assert(app.lines.includes("Off"));
  for (const text of ["Start time", "End time", "09:00", "17:00"]) {
    assert.equal(app.colorOf(text), "85,85,85");
  }
  app.press("down");
  assert.equal(app.colorOf("Save"), "255,255,255");
  app.press("up", "select");
  assert.equal(app.colorOf("Start time"), "0,0,0");
  assert.equal(app.colorOf("End time"), "0,0,0");
  app.press("down", "select", "up", "select", "down", "select");
  assert(app.lines.includes("10:59"));
  assert.deepEqual(saved, [0, 540, 1020]);
  app.press("up", "up", "select");
  assert.deepEqual(saved, [1, 659, 1020]);
  assert(app.lines.includes("Waiting for schedule"));
  assert(app.lines.includes("Next start 10:59"));

  active = true;
  notice = 18;
  app.refresh();
  assert(app.lines.includes("Monitoring started"));
  assert.equal(app.timeout.delay, 18000);
  app.timeout.callback();
  assert(app.lines.includes("Monitoring on"));
  assert(app.lines.includes("Stop"));
  active = false;
  notice = -1;
  app.refresh();
  assert(app.lines.includes("Activity summary"));
  app.press("select");
  assert(app.lines.includes("Waiting for schedule"));
  assert(app.lines.includes("Start"));

  openSchedule();
  app.press("select", "up", "select");
  assert.deepEqual(saved, [0, 659, 1020]);
  assert(launch(Natives).lines.includes("Monitoring off"));

  saved = [0, 540, 600];
  openSchedule();
  app.press("select", "down", "down", "select", "down", "select", "select", "down", "select");
  assert(app.lines.includes("Choose different times"));
  assert.deepEqual(saved, [0, 540, 600]);

  launchedByWorker = true;
  active = true;
  notice = 30;
  const launched = launch(Natives);
  assert(launched.lines.includes("Monitoring started"));
  launched.timeout.callback();
  assert(launched.exited);
}

testSchedule();
console.log("Summary and schedule UI tests passed");
