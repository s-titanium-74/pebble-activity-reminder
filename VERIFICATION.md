# Verification

Build and test procedures for Activity Reminder, with earlier observations from the Pebble Time 2 and Emery emulator. See the [README](README.md) for watch controls and settings.

## Build and install

Install the host dependencies from the [Pebble SDK setup guide](https://developer.repebble.com/sdk/), then run these commands from the repository root. The reference toolchain is Pebble CLI 5.3.0 with SDK 4.44. The Emery emulator reports firmware 4.44.3.

```sh
uv tool install 'pebble-tool==5.3.0'
export PATH="$(uv tool dir --bin):$PATH"
pebble --version
pebble sdk install 4.44
pebble sdk activate 4.44
pebble build
pebble install --emulator emery --logs
```

`pebble --version` should report `Pebble Tool v5.3.0`. An `ACME server` message means the shell picked up the unrelated ACME test server. Check `type -a pebble` and use the executable installed by `uv`.

The build produces `build/pebble-activity-reminder.pbw` with app and worker binaries for Pebble Time 2 (`emery`), Pebble Round 2 (`gabbro`), and Pebble 2 Duo (`flint`). Pass the matching platform to `pebble install --emulator`. On a paired watch, enable Developer Connection in the Pebble mobile app, sign in with the same Pebble account on the computer, and run `pebble install --cloudpebble --logs` after `pebble login`. For a LAN connection, use `pebble install --phone <server-ip> --logs`. Keep the log stream open during each trial. [Developer Connection guide](https://developer.repebble.com/guides/tools-and-resources/developer-connection/)

## Automated tests

Run these tests from the repository root with a host C compiler. Run `pebble build` first to generate the headers used by the UI test.

```sh
cc -std=c11 -Wall -Wextra -Werror tests/inactivity_test.c worker_src/c/inactivity.c -o /tmp/pebble-inactivity-test
/tmp/pebble-inactivity-test
cc -std=c11 -Wall -Wextra -Werror tests/activity_summary_storage_test.c worker_src/c/inactivity.c -o /tmp/pebble-summary-test
/tmp/pebble-summary-test
cc -std=c11 -Wall -Wextra -Werror tests/monitoring_schedule_test.c -o /tmp/pebble-schedule-test
/tmp/pebble-schedule-test
sdk_include="${XDG_DATA_HOME:-$HOME/.local/share}/pebble-sdk/SDKs/current/sdk-core/pebble/emery/include"
cc -std=gnu11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Wl,--gc-sections \
  -isystem "$sdk_include" -I build/include -I build/emery -DPBL_COLOR -DPBL_RECT \
  tests/summary_ui_test.c -o /tmp/pebble-summary-ui-test
/tmp/pebble-summary-ui-test
```

## Native C build smoke test

The SDK 4.44 build includes the app and background worker for all three platforms. With emulator firmware 4.44.3, Emery displayed the settings, started monitoring, and showed the activity summary after Stop. Gabbro opened a reminder from the background after a two-minute interval and a Health history retry. Select acknowledged activity and scheduled the next check. Flint displayed the settings and schedule on the monochrome screen, delivered a reminder after a Health history retry, and showed the activity summary after Down stopped monitoring.

## Reminders

### Physical-watch procedure

1. In **Settings**, save a 30-minute interval and **Short**. Start monitoring from home and confirm **Monitoring on** and a `Worker scheduled` line for 1,800 seconds. Walk long enough to qualify during the session and verify a check uses the detected activity time to defer the reminder.
2. With the watch worn and still, wait for a reminder. Verify one short vibration and compare the displayed whole minutes with the elapsed time since `last_activity` in the logs. Press Select and verify the next `Worker scheduled` time is 1,800 seconds after `Activity acknowledged`.
3. Dismiss a subsequent reminder with Back, then let another time out. In each case check that the same last activity time and the reserved recheck survive dismissal.
4. At a later reminder, press Down and verify the worker stops and no further reminders arrive. Reopen the app and confirm **Monitoring off**. Test notification entry from the watchface and from another app with a recognizable state, and record the screen and app state after dismissal.

### Observations

On the Emery emulator (firmware 4.44.3), a reminder interrupted a separate counter app. After 30 seconds the reminder closed to the app launcher, and reopening the counter app showed that it had reset. A reminder shown over the monitoring home screen restored that screen when dismissed.

On a physical Pebble Time 2 (firmware 4.47.2), the first 30-minute check ran on time and used a qualifying activity time of 06:38 to defer the reminder until 07:08. The watch showed 06:38 and gave one short vibration. Select acknowledged activity at 07:08:09 and scheduled the next check for 07:38:09. That check found newer activity at 07:19. The resulting 07:49 reminder interrupted the Weather app, and Back returned to the app launcher.

A separate physical-watch run used a four-minute test interval and live Pebble Health data. The first reminder closed after 30 seconds and the next arrived on schedule with the same activity state. Down stopped the worker, and the next scheduled check passed without a reminder. The watch was then restored to the 30-minute build.

## Settings

### Physical-watch procedure

1. With monitoring off, change the interval and pattern, save, then close and reopen the app. Check that the saved values reappear and monitoring stays off. Try saving a window longer than the interval and confirm the old values survive.
2. Start monitoring with the saved values. Change the interval during monitoring and verify the new deadline in the worker log. Check that a vibration-only save leaves the pending deadline in place.
3. With the watch worn, set a short interval and use a high threshold for the trial so small movements do not qualify. Let a normal reminder fire for each of **Short**, **Double**, and **Long**. Record the firmware and the physical pulses, including one reminder after an app exit. Restore the desired interval and threshold after the trial.

### Observations

On the Emery emulator (firmware 4.44.3), settings survived closing and reopening the app and restarting the emulator. The settings screen rejected a zero-minute interval, changing only vibration left the pending check in place, and shortening the interval triggered an immediate history check. A separate emulator run with synthetic Health history verified an immediate reminder after shortening the interval, the selected pattern on a scheduled app launch, and saving new settings while monitoring was paused.

On a Pebble Time 2 running firmware 4.47.2, a reminder arrived with the interval set to 20 minutes. Changing the interval to two minutes during monitoring replaced the pending check. The next reminder appeared two minutes after the previous one, and **I moved** scheduled the next check two minutes after the acknowledgment. The reminder logs recorded the **Double** and **Short** selections in this run. The log confirms which patterns the app selected.

## Activity summary

On the Emery emulator (firmware 4.44.3), the normal build showed zero periods after an immediate stop and indicated incomplete Health data after a four-minute clock advance. An isolated test build supplying synthetic minute history showed two separate periods and reset to zero for a new session. The emulator's daily step injection did not provide qualifying minute history in this test, so nonzero counting with actual Health records still requires physical-watch verification.

## Daily schedule

### Physical-watch procedure

1. Open **Settings → Schedule** on a Pebble Time 2. With the schedule Off, confirm the time rows are gray and Up and Down skip them. Toggle On, change both times, then back out without saving. Reopen the menu and verify the previous settings. Toggle On again, set the start a few minutes ahead, and save. Reopen the app and check **Waiting for schedule** and the saved time. Confirm the worker is registered in the watch's **Background App** settings.
2. Keep the watch on its watchface or in a separate app when the start passes. Record the firmware, which screen was visible immediately before the notice, and where Back or the 30-second timeout returns. Verify the worker's first check is due one inactivity interval after **Scheduled monitoring started**.
3. Watch for **Activity summary** at the scheduled end. Compare the count with completed Health minutes through the logged stop time and record foreground behavior. After dismissing the summary, verify the worker stays registered and that no **Worker check** or **Reminder requested** appears while waiting. Start near a pending reminder on another run and stop before it arrives to check for stale screens and vibrations.
4. Exercise Start and Stop with the schedule Off, outside the window, and inside the window. During the window, stop and verify it stays skipped across an app relaunch. Start again and verify monitoring resumes. On a separate run, confirm the next daily start clears the skip.
5. Start a manual session before the daily start and check it continues without a second start notice and produces one summary at the daily end. Save Off during a scheduled session and verify it ends with a summary. Save Off during an explicitly started session and verify it keeps running. Confirm the stored times survive Off and an app relaunch.

### Observations

On the Emery emulator (firmware 4.44.3), saving On outside the window displayed **Waiting for schedule** and **Next start 09:00**. At 09:00 the worker scheduled its first inactivity check and opened **Monitoring started**. At 17:00 the worker stopped monitoring and opened the summary. Advancing the emulator clock from near the start to near the end left a gap in Health history, which the summary reported as incomplete.

A separate emulator run started and stopped a manual session while waiting. A second manual session started before 09:00 stayed active through the daily start without opening a second notice. It produced one summary at 17:00.

With Activity Reminder already in the foreground, the scheduled start notice timed out and returned to **Monitoring on**. Stopping during the window opened the summary. Reopening the app in the same window showed **Waiting for schedule**. The worker log showed no inactivity check or reminder while the clock advanced past the canceled check. Manual Start resumed monitoring in that window. After another stop, the next day's scheduled start ran automatically. Saving Off during that scheduled session opened the summary and released the worker.

A manual session started while the schedule was Off kept running when the schedule was turned On and then Off again. It showed its summary after a manual stop. The edited start time remained saved with the schedule Off after reopening the app. Turning the schedule On while idle inside the new window started monitoring immediately.

The updated build was installed on a physical Pebble Time 2 through Developer Connection. The user reported no apparent issues during use. The report did not specify individual test cases, firmware, or worker logs.

## Extended use

The user reported approximately three days of real-device use without long-running problems. Monitoring after watch restarts and app exits worked, stopping worked, and no duplicate notifications, retry problems, or problems with missing or delayed history were observed. The user also reported no problems with [clock recovery](#scheduling-and-recovery).

Battery life was acceptable, with no perceptible increase in drain during ordinary use. A controlled enabled-versus-disabled comparison is still pending. The firmware, settings, reminder count, and battery readings for this run are unknown. Recovery from deliberately induced scheduling failures and missing history still needs controlled testing.

## Scheduling and recovery

The native Background Worker runs routine checks and Alloy handles foreground controls. The worker keeps one timer pending and calculates the next deadline from the configured interval and the relevant activity, session start, or reminder time. It uses only Health minutes that started at or after the session start. If no qualifying activity has been recorded, the log shows `last_activity=0`.

If the watch clock moves behind the current monitoring state or a check is more than an hour past its recorded deadline, the worker starts a fresh session at the current watch time. The next check is one configured interval later. This covers the clock correction that can happen when the watch reconnects to the phone after a restart.

At every check, the worker rereads the minutes since the previous check and at least the most recent inactivity interval, with overlap for rolling windows. Once a reminder is due, a missing, invalid, or delayed record in any relevant window leaves inactivity unknown. The worker logs `history_pending` and retries after 1, 2, 4, and 8 minutes, then at most every 15 minutes. Normal scheduling resumes once the missing data arrives or falls outside the relevant windows. A valid zero-step record counts as evidence. The current, unfinished minute is outside the evaluation.

If inactivity still cannot be determined one hour after the first pending check, monitoring pauses and all pending timers are canceled. The home screen shows **Monitoring paused** and **Health data unavailable**. Choose **Start** to begin a new session.

The worker logs `Reminder requested` and reserves the next check before requesting the screen. The app logs `Reminder displayed` when it consumes the request. A timer registration failure is logged and retried once at the next minute tick. Restart monitoring to recover from a second failure.

An interval change keeps the last detected activity in the current session. A window or threshold change clears activity detected under the old rule and rereads the new interval plus the overlap for rolling windows, limited to the current session. It also starts a new summary period boundary and excludes windows crossing the settings change. The summary uses completed minutes through the stop request. A gap longer than two hours marks the summary incomplete, and records that arrive after their windows were counted do not change the count retroactively.

## Background execution trials

The [Wakeup spike](https://github.com/s-titanium-74/pebble-activity-reminder/issues/1) reproduced foreground interruption. The physical-watch Background Worker trial preserved the active app, so Background Worker is the selected approach for [inactivity detection and recheck scheduling](https://github.com/s-titanium-74/pebble-activity-reminder/issues/3).

### Background Worker trial

The earlier 10-second trial polled on a fixed interval. Current builds use rolling Pebble Health history for monitoring. PebbleOS permits one background worker at a time and may prompt to replace another app's worker. [Background Worker guide](https://developer.repebble.com/guides/events-and-services/background-worker/)

On the Emery emulator (firmware 4.44.3), 10-second checks fired on time and read a minute of Health data. The watchface remained visible, and a separate counter app kept its value and accepted button input after two checks. Selecting 30 minutes replaced the pending 10-second timer with a 1,800-second timer. On the physical Pebble Time 2, the user observed no foreground interruption during the Background Worker trial. A later physical-watch trial verified a 30-minute check. [Reminder observations](#observations)

### Wakeup comparison

The earlier trial used Alloy to reserve an initial Wakeup and persist a marker. A scheduled C entry point read the marker and reserved a second Wakeup without creating a window. The initial Alloy-only attempt with no window exited before JavaScript ran in the Emery emulator. [PebbleOS Alloy startup](https://github.com/coredevices/PebbleOS/blob/main/pebble/applib/moddable/moddable.c) · [Wakeup API](https://developer.repebble.com/docs/c/Foundation/Wakeup/)

On a physical Pebble Time 2 with firmware 4.47.2, one 10-second trial covered the watchface for the first Wakeup and Timer Core for the second. The first fired 11 seconds after arming, one second past its requested time. The watchface visibly shifted for a moment. The logs show that Multifunctional 7 Segment Reborn exited and initialized again. The second fired 30 seconds after the first, 20 seconds past its requested time. Timer Core closed when that Wakeup fired. Both checks read the same stored marker and exited through the no-window path. The screen shown after Timer Core closed and its state after reopening remain unrecorded.

With the 10-second interval on Emery firmware 4.44.3, the first Wakeup fired on time. The second reservation succeeded but fired 20 seconds past its requested time, yielding a 30-second gap between launches. [PebbleOS Wakeup service](https://github.com/coredevices/PebbleOS/blob/main/pebble/services/wakeup/service.c)

On the Emery emulator (firmware 4.44.3), both Wakeups in each trial with the original 120-second interval fired at their requested times to the second, read the same stored marker, and exited through the no-window path. The watchface was visible after each exit. Screen samples during a repeat Wakeup showed only the watchface's normal rotation of help text. In the foreground-app trial, both Wakeups terminated the separate counter app and returned to the launcher. Reopening the app after the first Wakeup reset the counter from three to zero. No reservation errors were observed in these trials.

Wakeup failed both acceptance conditions on the physical watch. It caused a visible change on the watchface and interrupted another app.

## Activity history trial

[Issue #2](https://github.com/s-titanium-74/pebble-activity-reminder/issues/2) compares recorded steps and VMC (Vector Magnitude Counts) for candidate detection rules. SDK 4.44 exposes both in `HealthMinuteData` through `health_service_get_minute_history()`. The app declares the `health` capability. Enable Pebble Health and allow the app's Health access if the watch requests it. The worker logs the firmware version at start. [Pebble Health API guide](https://developer.repebble.com/guides/events-and-services/health/)

The trial polled the four latest completed minutes every 10 seconds to observe late or revised records. It sampled sitting, walking, light exercise, and the watch sitting unworn.

Each `Health minute` line identifies the minute's start and observation time as Unix timestamps in seconds. `status=valid` includes `steps` and `vmc`, `status=invalid` means the API flagged the record, and `status=missing` means no record was returned for that exact minute. Estimate availability delay by subtracting the minute's end (`minute + 60`) from the first `observed` time with a valid record. Report this as an observed delay at 10-second polling resolution and track any later value changes. A valid zero is a measurement. Missing or invalid minutes leave activity unknown, and the history API does not expose whether the watch was worn for a minute.

Each `Activity window` line evaluates two consecutive completed minutes. The trial uses **20 total steps**. `qualifying` marks the end timestamp at which the inactivity timer would reset. `below_threshold` indicates that both minutes were valid but their total fell below 20. `unknown` means at least one minute was missing or invalid. Activity Spike logs these decisions and keeps its diagnostic check interval independent of them.

On the physical Pebble Time 2, a trial poll classified consecutive window totals of 12 and zero steps as `below_threshold` and 80 steps as `qualifying`. The qualifying window ended six seconds before the poll.

The Emery emulator (firmware 4.44.3) logged four minute positions per poll, including missing minutes and valid records with zero steps. One newly completed minute was visible on the first poll after its end, one second later.

In a physical-watch capture taken while seated, the latest three completed minute records each showed zero steps and VMC values of 1,290, 1,217, and 369. An earlier minute in the same lookback showed 26 steps and VMC 5,921. The newest minute was already valid at the first poll one second after it ended. This bounds the observed delay for that record only.

In a physical-watch capture taken during light stretching, four consecutive valid minutes showed 25, 42, 55, and 30 recorded steps, with VMC values of 319, 263, 0, and 0. Every adjacent two-minute step total exceeded all three trial thresholds, while the VMC values were lower than those in the recent zero-step seated records.

In a capture taken during light cooking, five distinct valid minutes showed step counts of 24, 0, 37, 0, and 17, with VMC values of 111, 0, 0, 577, and 121. The four adjacent two-minute totals were 24, 37, 37, and 17 steps. All four met the 5- and 10-step thresholds, and three met the 20-step threshold. The newest minute was already valid when first queried in the supplied capture, two seconds after it ended.

In a capture taken during light walking, four valid minutes showed step counts of 0, 12, 0, and 29, with VMC values of 242, 0, 219, and 1,462. The adjacent two-minute totals were 12, 12, and 29 steps. All three met the 5- and 10-step thresholds, and one met the 20-step threshold.

In a capture from a Ring Fit Adventure session, the 30 minutes that completed after logging began were all valid at their first observed poll, zero to ten seconds after minute end. Of the 29 adjacent two-minute windows, 27 met each trial step threshold. The two misses totaled four steps and zero steps, and qualifying window end times were never more than two minutes apart within the sample. Five individual minutes recorded zero steps with VMC from 849 to 1,720, overlapping the seated sample. One minute's VMC changed from 327 to 32 between polls while its step count stayed at 30. The log did not identify individual exercises or breaks, so this supports the step rule across the session and leaves exercise-specific detection open.

In the capture taken with the watch off the wrist, the worker continued checking on time. Two consecutive polls covered five distinct completed minutes, all of which returned `status=missing`. The removal time was unrecorded. This sample shows that missing history can coincide with the watch being off the wrist. The cause of a missing record remains unknown to the app.

The activity start and end times were unrecorded, so the sampled minutes could include other activity. Use captures with known phase times to evaluate threshold accuracy. A seated wrist-only sample is still pending.

The provisional rule is **20 steps in two consecutive valid minutes**. This makes missed movements easier to notice while testing. The earlier comparisons used 5, 10, and 20 total steps. A qualifying window contributes its end timestamp as the last activity time, at one-minute resolution. Compare VMC across the same scenarios before proposing a VMC threshold, especially seated wrist movement versus light exercise.

A rule that qualifies either 10 total steps or a two-minute VMC sum above 1,000 recovered both missed Ring Fit windows (29 of 29 instead of 27 of 29). It also qualified both recent zero-step seated windows. Using a VMC value above 1,000 in either minute gave the same counts for the supplied samples. Light walking, cooking, and stretching already met the 10-step rule in every sampled window. The observed trade-off is that the VMC threshold would reset the inactivity timer in the seated sample.

### Candidate rules

| Method | Candidate rule | Trade-off |
| --- | --- | --- |
| Steps | At least N steps within W minutes. | Easy to understand and may miss non-walking movement. |
| Movement amount (VMC) | Movement metric exceeds a threshold within W minutes. | Could cover non-walking activity. Wrist-only motion may cause false resets, and useful thresholds need validation. |
| Steps OR movement amount | Either condition qualifies. | Broader detection, potentially more false resets. |
| Steps AND movement amount | Both conditions qualify. | The benefit of a stricter rule needs validation. |
| Heart rate | A threshold sustained for a duration. | Measures exertion. The app currently uses the steps rule. |

Manual acknowledgment is a required supplementary input, independent of the automatic detection method.

Initial monitoring uses the steps rule selected in [Issue #2](https://github.com/s-titanium-74/pebble-activity-reminder/issues/2), with the end of the latest qualifying window as the detected activity time.

## Remaining validation

- Tune the inactivity interval, threshold, and window with controlled real-device captures, including seated wrist-only movement.
- Record watchface and foreground app state after reminders open and close on the physical watch.
- Confirm the physical pulses for all three vibration patterns.
- Confirm nonzero activity summary counts with actual Pebble Health minute history.
- Check worker timer delivery at the configured intervals and deliberately trigger scheduling failures and missing or delayed history to verify recovery.
- Record the daily schedule results and worker logs from a controlled Pebble Time 2 run.
- Measure battery drain under comparable conditions with monitoring enabled and disabled.
