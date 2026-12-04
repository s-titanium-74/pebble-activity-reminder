# Activity Reminder for Pebble

Get a nudge to move when you've been still for a while. Activity Reminder checks your Pebble Health step history in the background and postpones reminders when you've walked enough to meet your chosen step threshold.

![Time to move. Movement reminders for Pebble Time 2.](activity-reminder-banner-720x320.png)

## Install

[**Pebble Appstore**](https://apps.repebble.com/activity-reminer_6b0c0302c55c4f000acc897c) · [**Rebble Appstore**](https://apps.rebble.io/en_US/application/6b0c0302c55c4f000acc897c)

The source build supports **Pebble Time 2**, **Pebble Round 2**, and **Pebble 2 Duo**. Enable **Pebble Health** on your watch. See [Build and install](VERIFICATION.md#build-and-install) to install the current build locally.

## Start monitoring

1. Open **Activity Reminder** from the watch launcher. Allow access to Pebble Health if prompted.
2. Press **Select** to start with the saved settings, or **Down** to change them first.
3. Press **Back** to leave the app and keep monitoring. To end the session, open the app again and press **Select** when the home screen shows **Monitoring on**.

The default settings allow 30 minutes of inactivity. A total of 20 steps within two consecutive minutes counts as activity, and each qualifying window starts a fresh countdown.

## When a reminder appears

The watch vibrates and opens **Time to move**. The screen shows whole minutes since the last qualifying activity or **I moved** acknowledgment. **No activity recorded** means the session has neither yet.

| Button | Action |
| --- | --- |
| **Select** | **I moved** starts a fresh countdown from now. |
| **Down** | **Stop** ends monitoring and shows the activity summary. |
| **Back** | Dismisses the reminder and keeps monitoring on the same schedule. |

The screen also closes on its own after 30 seconds. If you stay inactive, the watch checks again after the same interval.

## Screenshots

These screenshots show the original Pebble Time 2 layout.

<img src="screenshots/emery_02_monitoring.png" alt="Home screen with monitoring on and a 30-minute interval" width="200">
<img src="screenshots/emery_01_reminder.png" alt="Time to move reminder with I moved and Stop actions" width="200">
<img src="screenshots/emery_03_settings.png" alt="Settings showing the interval, window, step threshold, and vibration" width="200">

## Settings

Press **Down** from the home screen to open Settings. Use **Up** and **Down** to choose a field or change its value. Press **Select** to edit a field, advance to the next digit, or accept the value. Choose **Save** to apply your changes.

| Setting | Default | Options |
| --- | --- | --- |
| **Interval** | 30 minutes | 2–60 minutes of inactivity before a reminder. |
| **Window** | 2 minutes | 1 minute up to the selected interval. |
| **Step threshold** | 20 steps | Minimum total steps in the window, from 1 to 255 × the window length in minutes. |
| **Vibration** | Short | Short for one brief pulse, Double for two brief pulses, or Long for one extended pulse. |

Settings are saved on the watch. You can change them during a session.

## Daily schedule

Open **Settings → Schedule** to turn the schedule on or off and set its start and end times. In either time editor, use **Up** and **Down** to change the hour, press **Select** to move to minutes, and press **Select** again to accept the time. Choose **Save** on the Schedule screen to apply the changes.

The schedule starts Off and keeps its saved times when turned off. Select **On** to edit the time rows. The initial times are **09:00–17:00**. Times use the watch's local clock, and an end time earlier than the start time ends the session the next morning.

Outside the window, home shows **Waiting for schedule** and the next start time. At the daily start, monitoring begins and **Monitoring started** appears for up to 30 seconds. At the daily end, the watch shows the activity summary. Both screens can interrupt the watch app you're using.

Use **Start** or **Stop** from home whenever plans change. Stopping during the window skips the rest of that window. Start again to resume sooner. If a manual session is already running at the daily start, it continues to the scheduled end and produces one summary. Turning the schedule off ends a session started by the schedule. An explicitly started session can continue until you stop it.

## Activity summary

When you stop monitoring, the watch shows how many activity periods it detected during the session. Consecutive qualifying windows count as one period. **I moved** changes the reminder timing. The summary count comes from Pebble Health. If the count is incomplete, the watch shows **Health data incomplete**.

## Good to know

- A due reminder can interrupt the watch app you're using.
- PebbleOS can run one background worker at a time. The watch may ask you to replace another app's worker when you start.
- The app waits and retries when Pebble Health history is unavailable. If it still can't determine inactivity after an hour of retries, monitoring pauses. Open Activity Reminder and press **Select** to start a new session when Health data is available again.

## Build and verification

See [Build and install](VERIFICATION.md#build-and-install) for Pebble SDK instructions and [Verification](VERIFICATION.md) for test procedures and results.
