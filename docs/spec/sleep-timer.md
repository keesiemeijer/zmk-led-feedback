# Sleep-timer rewrite specification

## Status and scope

The approved rewrite has been incorporated into the authoritative [main specification](spec.md).
This document is retained as a historical record of the rewrite and its numbered acceptance
scenarios.

The goal was to simplify feedback scheduling by removing the 20-second boot warning period and stopping all LED feedback after inactivity. Existing user-facing features are retained unless changed here. Backward compatibility is not required for this rewrite, including for configuration names.

“After boot” means after the dongle is powered on; it does not refer to a time-limited boot period.

## Warnings

- Remove the boot warning period and its deadline. Connection warnings can appear immediately after boot and later whenever a required peripheral is missing.
- Connection warnings continue while the condition exists, subject to display-off, sleep, and higher-priority feedback. When visible, keep the existing blinking appearance and required-peripheral mapping.
- Check the latest available battery readings once at the first opportunity after connection warnings have been resolved continuously for one second and feedback can be displayed. If a required peripheral is low, show one full aggregate battery warning. Otherwise do not show a battery warning until the next power-on, even if a low report arrives later or a peripheral has not reported yet. Retain the existing threshold, required-peripheral filter, appearance, and configured number of blinks.
- If a connection warning recurs during the one-second interval, the interval starts over when it resolves again. If feedback sleeps or the display is turned off before the battery check, cancel the wait. Once feedback wakes or the display is turned on, start a fresh one-second interval when the connection-warning condition is clear.
- The interval measures the absence of an enabled connection-warning condition, not whether an LED happens to be dark. If connection warnings are disabled or there are no required peripherals, the condition is clear from initialization.
- The connection-clear interval continues during a transient layer-change indication. If the interval ends while that indication is visible, wait until the indication finishes before checking the battery; do not restart the interval unless the connection-warning condition recurs.
- Once the battery warning starts, a new connection warning must not interrupt it. Show the full battery warning, then show any still-applicable connection warning if feedback can still be displayed.
- Transient feedback for any layer change takes priority over warnings, including changes caused by keypresses, releases, delayed behaviors, or programmatic actions. The active layer still changes normally. If it interrupts a battery warning, pause the sequence while the transient layer indication is visible, then resume the interrupted phase for its full duration and complete the remaining sequence.
- After a layer indication interrupts a connection warning, check the current connection state. If a required peripheral is still missing, restart the warning with a red phase; otherwise do not resume it. A higher-priority active battery warning still finishes first.
- For display arbitration, an enabled connection-warning condition and a started battery warning remain active while hidden by a higher-priority layer indication. The layer indication retains priority, but on-demand displays and brightness previews remain suppressed.
- Layer changes do not themselves reset the inactivity timer or wake sleeping feedback. A keypress that causes a layer change still resets the timer and wakes feedback.
- Turning the display off cancels an already-started battery warning without replay. If the inactivity timer expires during a battery warning, defer sleep until the full warning has been shown.
- Warning types remain independently configurable and disabled by default. Keep the existing treatment of unavailable or zero battery readings and the shared required-peripheral filter.

## Other feedback and controls

- Keep layer feedback, on-demand battery display, brightness controls, and display on/off controls.
- Preserve existing behavior where it does not conflict with this rewrite. In particular, display off keeps the strip dark, and brightness controls adjust the setting and turn the display on.
- During a warning, brightness keys update the brightness and turn the display on, but do not replace the warning with a brightness preview. Render the warning at the new brightness without restarting its sequence. If a higher-priority layer indication is visible, retain it and use the new brightness for the warning when it resumes.
- Ignore on-demand battery display requests during a warning without queuing them. If a warning begins during an on-demand battery display, cancel it without resuming it later. The request's keypress still resets the inactivity timer.
- During a warning, discard `LF_LAYER` display requests without queuing them. `LF_LAYER_TOG` still changes the continuous-layer setting, which applies when warnings finish.
- If a warning begins during an explicit `LF_LAYER` display or brightness preview, cancel that display or preview without replaying it. A brightness setting already changed remains in effect.
- Suppress continuous layer indication while warnings are active, including their dark phases; do not change its enabled setting. Once warnings finish, resume the current layer's continuous indication if enabled and feedback can be displayed. Transient layer-change feedback still takes priority over warnings.
- Connection and battery state continue to be tracked while another display is visible, the display is off, or feedback is asleep, so that current state can be considered when output resumes.

## Inactivity sleep timer

- Replace the existing inactivity timeout that affects only continuous layer indication with a timer that stops **all** LED feedback, including warnings, after the inactivity limit.
- Provide one module-wide sleep timeout in whole minutes: default `1`, with `0` disabling it and valid values from `0` to `60`. Replace the existing layer-only timeout option; no compatibility alias is required.
- Start the timer at module initialization.
- Only a keypress resets the timer. This includes layer-change keypresses and modifier-only keypresses; a key release, connection change, battery report, or scheduled LED work is not a keypress and must not reset it.
- The timer continues while the display is manually off, and keypresses still reset it. Expiration while off does not turn the display on.
- When the timer expires during a battery warning, let the warning finish before sleeping. If the warning is paused for a layer indication, let the layer indication finish and then complete the warning. If a keypress resets the timer before the warning finishes, sleep is no longer due until the new interval expires. Deferring sleep does not itself reset the timer.
- If the first battery-check opportunity occurs at or after the inactivity deadline, sleep takes priority when the battery warning has not started. Leave the check pending for a fresh one-second connection-clear interval after a keypress wakes feedback.
- Otherwise, when the timer expires, the strip goes dark, including during a connection warning. A subsequent keypress wakes feedback and resets the timer; it does not by itself change the user's display-on/off setting.
- Sleep cancels any temporary layer indication, brightness preview, or on-demand battery display without replaying it after waking. Feedback caused by the waking keypress may still be shown.
- While asleep, a new or continuing connection warning does not wake feedback. Only a keypress can wake it.
- Keep lightweight connection-state tracking active during sleep, but do not schedule warning checks or run warning animations or other LED display work until feedback wakes.
- ZMK v0.3 [caches the latest peripheral battery levels](https://github.com/zmkfirmware/zmk/blob/v0.3/app/src/split/central.c) and exposes a getter when battery fetching is enabled; readings can still be unavailable or not yet processed.
- Sleep is separate from manually turning the display off: waking from sleep must not override a display that the user turned off. Existing display controls retain their normal effects.

## Acceptance scenarios

These scenarios establish the requested behavior and are also included in the main specification.

1. A required peripheral missing at boot produces a connection warning without waiting for a boot window. A required peripheral disconnecting much later also produces a warning.
2. Before the battery check, connection warnings resolving for less than one second do not start it. A new disconnection resets the one-second wait. Once connections have remained resolved for one second and feedback can be displayed, check the latest available battery readings and show the full warning if any required peripheral is low.
3. If a required peripheral disconnects during the battery warning, the battery warning is not interrupted by the connection warning. When it finishes, show the connection warning if the peripheral is still missing and sleep is not due.
4. If the check finds no low reading, a later low report does not produce a warning, including when a battery had not reported at the time of the check. Additional low reports do not produce a second warning after the same power-on.
5. A layer change while either warning is visible takes priority. The layer state changes normally. If a battery warning is interrupted, its current phase resumes for its full duration after the layer indication, followed by the remaining phases. A keypress resets the inactivity timer; a release or programmatic change does not.
6. Brightness keys change the setting and turn the display on during a warning. The warning uses the new brightness without being replaced by a preview or restarted. Turning the display off keeps all LEDs dark.
7. With the timer enabled, no keypress for the configured interval turns off all feedback, including an otherwise continuing connection warning, except that an active battery warning finishes first. Connection and battery events alone do not keep the display awake.
8. A keypress after sleep wakes feedback and starts a fresh inactivity interval. A layer-change keypress and a modifier-only keypress both count; a key release does not. A manually off display stays off unless the key's own action turns it on.
9. A connection warning occurring or continuing during sleep does not wake feedback. After a keypress wakes it, a still-missing required peripheral can be warned about again; a resolved connection is not shown as missing.
10. With connection warnings disabled, battery feedback and its warning remain independently usable. Optional peripherals do not trigger either warning, but remain available for on-demand battery display.
11. With connection warnings disabled or no required peripherals, the connection-warning condition is clear from initialization. Otherwise, a missing required peripheral resets the one-second wait even during a dark blink phase.
12. Continuous layer indication does not replace a warning or fill its dark phases. When warnings finish, the current layer's continuous indication returns if enabled and feedback can be displayed.
13. An on-demand battery request during either warning does not interrupt it or play later. A warning starting during an on-demand battery display cancels that display. The request keypress resets the inactivity timer.
14. Turning the display off during an active battery warning cancels it, including while it is paused for a layer indication; turning the display back on does not replay it.
15. If the inactivity timer expires during a battery warning, the warning finishes in full before the strip goes dark. If a keypress resets the timer first, the display stays awake until the new interval expires.
16. The sleep timer starts at initialization, defaults to one minute, and is disabled by a timeout of zero. Accept whole-minute values from `0` through `60` and reject values outside that range.
17. While the display is manually off, the timer continues and keypresses reset it without turning the display on. If it expires, the display remains off; a display-on keypress wakes feedback and starts a fresh interval.
18. Layer changes caused by releases, delayed key behaviors, and programmatic actions interrupt active warnings while feedback can be displayed. A release or programmatic change does not reset the timer or wake sleeping feedback.
19. If sleep or display off interrupts the wait before the battery check, a fresh one-second connection-clear interval begins after feedback wakes or the display turns on. Time spent asleep or manually off does not count toward the interval.
20. Sleep cancels an active transient layer indication, brightness preview, or on-demand battery display. Waking does not replay the canceled display but may show feedback for the waking keypress.
21. During either warning, `LF_LAYER` does not interrupt the warning or play later. `LF_LAYER_TOG` changes the continuous-layer setting without replacing the warning; the new setting applies when warnings finish.
22. If the connection-clear interval ends during a layer-change indication, the battery check waits for that indication to finish without restarting the interval. A renewed connection-warning condition resets the wait.
23. A connection warning interrupted by a layer change restarts with a red phase if a required peripheral is still missing afterward. If the connection resolves during the indication, it does not resume.
24. A warning beginning during an explicit `LF_LAYER` display or brightness preview cancels it without replay. A brightness change already made remains in effect.
25. If the first battery-check opportunity coincides with the inactivity deadline and the battery warning has not started, sleep begins without the check. After a keypress wakes feedback, the check waits for a fresh one-second connection-clear interval.
26. While a connection warning is hidden by a layer indication or a battery warning is paused for one, on-demand battery and `LF_LAYER` requests and brightness previews remain suppressed. A brightness key changes the setting without replacing the layer indication; the warning uses the new brightness when it resumes.
27. If the timer expires while a battery warning is paused for a layer indication, let the indication finish and complete the warning before sleeping. A keypress in the meantime resets the timer and cancels the pending sleep.
28. Continuous layer indication does not prevent the one-time battery check or a resulting battery warning.

## Open questions

None currently identified.
