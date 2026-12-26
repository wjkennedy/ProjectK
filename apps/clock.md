# Clock

Run `./k-clock` from wm/. The four tabs have shortcuts 1–4.

* **Clock** shows local time and date. Space toggles the analog face. The hour button changes only this window's format. Initially it follows the window manager's 24-hour preference.
* **Alarm** uses local 24-hour time. Adjust hours and minutes with the buttons, then turn **Alarm On**. It repeats daily while Clock is running.
* **Timer** starts at five minutes. Set minutes and seconds while stopped. The minimum is one second and the maximum is 999 minutes, 59 seconds. Reset restores the last preset.
* **Stopwatch** keeps counting while Split freezes the reading. Live resumes display. Pause and Reset clear a run.

In Alarm and Timer, Up/Down adjust the first field and Right/Left the second. Space or Return operates the main action. R controls Reset or Split. Escape dismisses an alert. Alerts change the window title, set X11 urgency and request a bell. Audible output depends on server and host settings. Clock must remain running for alarms or timers. Settings and runs are in memory.

## Evidence

From the workspace root, run:

```sh
ruby tools/views.rb 4dac80 4daa10 47f5f4 47f518 47ff94 47ff14 47fc8c 480344 480400
```

The local eMate ROM includes the clock artwork, an alarm view with 101×101 bounds, a Set menu listing Daily Alarm, Minute Timer, Time/Date and Options, a timer control ranging from 0 to 999, and 12 Hour and 24 Hour labels. The timer alert wording is UTF-16BE at 0x47ee9c. This is static evidence. The Xlib views, resizable dial, stopwatch, per-second adjustment and event handling are original desktop adaptations. No host clock changes are made.

A private Xvfb run exercised tab changes, the digital toggle, timer adjustment to one second, expiry, dismissal and the running stopwatch using XTEST clicks. The visible timer alert was verified. A physical bell and an overnight alarm were not tested.
