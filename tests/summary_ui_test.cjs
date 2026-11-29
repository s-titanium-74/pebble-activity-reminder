const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");

const source = fs.readFileSync("src/embeddedjs/main.js", "utf8").replace(/^import .*;\n/gm, "");

function run({ reminder, count, incomplete, dismiss = "back" }) {
  let running = true;
  let enabled = true;
  let firstReminder = reminder;
  let button;
  let refresh;
  let exited = false;
  let lines = [];
  const timer = { set: () => 1, clear: () => {}, repeat: callback => { refresh = callback; } };
  class Poco {
    constructor() { this.width = 200; this.height = 228; this.Font = class {}; }
    makeColor() { return 0; }
    getTextWidth() { return 0; }
    begin() { lines = []; }
    fillRectangle() {}
    drawText(text) { lines.push(text); }
    end() {}
  }
  class Button {
    constructor(options) { button = options.onPush; }
  }
  const Natives = {
    worker_launched_reminder: () => Number(reminder),
    worker_active_interval: () => running && enabled ? 1800 : 0,
    worker_monitoring_paused: () => 0,
    worker_is_running: () => Number(running),
    worker_stop: () => { enabled = false; return 0; },
    worker_summary_value: field => {
      assert.equal(running, false);
      return field === 0 ? count : incomplete;
    },
    worker_take_reminder: () => {
      if (firstReminder) { firstReminder = false; return 42; }
      return 0xffffffff;
    },
    worker_elapsed_activity_minutes: () => 5,
  };
  vm.runInNewContext(source, {
    Poco, Button, Timer: timer, Natives, screen: {}, console,
    watch: { exit: () => { exited = true; } },
  });
  button(true, reminder ? "down" : "select");
  refresh();
  assert(!lines.includes("Activity summary"));
  running = false;
  refresh();
  assert(lines.includes("Activity summary"));
  assert(lines.includes(count < 0 ? "Count unavailable" : String(count)));
  assert.equal(lines.includes("Health data incomplete"), count >= 0 && Boolean(incomplete));
  assert.equal(exited, false);
  button(true, dismiss);
  assert.equal(exited, reminder);
  if (!reminder) assert(lines.includes("Monitoring off"));
}

run({ reminder: false, count: 2, incomplete: 0 });
run({ reminder: true, count: 1, incomplete: 1 });
run({ reminder: false, count: -1, incomplete: 0 });
run({ reminder: false, count: 0, incomplete: 0, dismiss: "select" });
run({ reminder: true, count: 2, incomplete: 0, dismiss: "select" });
console.log("Summary UI tests passed");
