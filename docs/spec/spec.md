# LED feedback specification

## Status and scope

This is the authoritative specification for LED feedback, including the approved
[sleep-timer rewrite](sleep-timer.md). Backward compatibility with removed configuration
names, keycodes, hooks, or internal code is not required.

Retain layer feedback, on-demand battery feedback, brightness controls, and display on/off
controls. Connection and low-battery warnings are independently optional. There is no
time-limited boot warning period. The required-peripherals filter applies to warnings, not to
an explicitly requested battery display.

## Configuration

- Connection warnings default off. Battery warnings are enabled independently when battery
  monitoring is enabled and the warning threshold is nonzero. A threshold of `0` (default)
  disables them; `2-100` enables them, and `1`, negative values, and values above `100` must
  fail the build. A nonzero reported level strictly below the threshold is low. On-demand
  battery display remains available when the warning threshold is zero.
- A disabled warning type never occupies the display or blocks the other type. There is no
  master warning switch.
- Use one shared required-peripherals setting for connection and battery warnings, even when
  connection warnings are disabled. `-1` means all configured peripheral slots; otherwise allow
  a count from zero up to the number of configured slots. Reject other values at build time.
- Required device numbers are `1..N` after applying the slot-to-device mapping. An empty
  mapping uses identity order. A nonempty mapping must contain exactly one comma-separated
  device number per slot, with every number from `1` through the slot count appearing once.
  Reject malformed, duplicate, missing, extra, or out-of-range entries at build time. Optional
  devices never trigger or block either warning, including when a required device has no
  battery reading; they remain available for on-demand battery display.
- Use a shared warning blink interval of 100-1,000 ms, default 500 ms. Each red or yellow
  phase and each connection-warning dark phase lasts one interval. A battery warning has
  1-10 red/yellow blinks, default 5, with a fixed one-second dark pause between blinks and no
  trailing pause. A full default sequence lasts nine seconds; the maximum lasts 29 seconds.
  Reject out-of-range values at build time.
- Provide one module-wide sleep timeout in whole minutes: default `1`, with `0` disabling it
  and valid values from `0` through `60`. Reject values outside that range. The removed
  layer-only timeout has no compatibility alias.
- Validate the formats and allowed values of applicable configuration options at build time.
  Identify the invalid option and expected format or range; do not silently repair invalid
  input or substitute a fallback.
- Require minimum, initial, and maximum brightness in `1-255`, with minimum less than or equal
  to initial and initial less than or equal to maximum. Reject invalid settings rather than
  clamping the configured initial brightness. Runtime brightness controls stop at their limits.
- Allow a per-layer LED count of `-1` for all LEDs, `0` for the existing cycling behavior, or
  a positive count no greater than the strip length. Reject other values. Continue to clamp
  counts returned by runtime layer hooks to the strip length.
- Remove the start-display-off and display-off override options, battery-warning repeat
  configuration, and obsolete boot-window settings without compatibility aliases.

## Warning lifecycle

- Track connections from initialization so an early connection is not lost or overwritten by
  stale initial state. A required peripheral is missing until known to be connected.
- An enabled connection warning can appear as soon as a required peripheral is missing, at
  startup or later. It continues while the condition exists, subject to display off, sleep,
  and higher-priority feedback. Stop it when all missing required peripherals reconnect.
- Check the latest available required-peripheral battery readings once per power-on, at the
  first opportunity after the enabled connection-warning condition has been continuously clear
  for one second and feedback can be displayed. If a required peripheral has a low reading,
  show one complete aggregate warning. Otherwise do not warn on later reports during that
  power-on, including if a peripheral had not yet reported.
- A renewed connection-warning condition resets the one-second interval. The interval measures
  the absence of the condition, not whether an LED happens to be dark. If connection warnings
  are disabled or there are no required peripherals, the condition is clear from initialization.
- If feedback sleeps or the display turns off before the battery check, cancel the wait. Start
  a fresh one-second interval after wake or display on once the connection condition is clear.
  A transient layer indication does not reset the interval; if it is still visible when the
  interval ends, wait for it to finish before checking.
- Once a battery warning starts, finish it before showing any newly arising connection warning.
  If a layer indication interrupts it, pause the sequence and resume the interrupted phase for
  its full duration afterward. Turning the display off cancels an already-started battery
  warning without replay, including while it is paused.
- An interrupted connection warning restarts with a red phase after a layer indication if a
  required peripheral is still missing. Otherwise it does not resume. A higher-priority active
  battery warning finishes first.
- Missing and zero battery readings are unavailable and do not trigger a warning. A genuine
  0% reading cannot be distinguished and therefore will not trigger a warning. On request,
  show one LED in the configured no-reading color, blue by default. ZMK v0.3 forwards zero
  both for a real 0% report and on peripheral disconnect, without a validity flag; see its
  [Bluetooth central](https://github.com/zmkfirmware/zmk/blob/v0.3/app/src/split/bluetooth/central.c)
  and [battery event definition](https://github.com/zmkfirmware/zmk/blob/v0.3/app/include/zmk/events/battery_state_changed.h).
  ZMK also [caches the latest peripheral levels](https://github.com/zmkfirmware/zmk/blob/v0.3/app/src/split/central.c)
  when battery fetching is enabled; readings can still be unavailable or not yet processed.

## Display arbitration and controls

- Display off suppresses all output. The display starts enabled after boot and can be turned
  off or on using the display controls; there are no display-off overrides.
- When feedback can be displayed, transient feedback for any layer change takes priority over
  warnings. This includes changes caused by keypresses, releases, delayed behaviors, or
  programmatic actions. The active layer still changes normally.
- An enabled connection-warning condition and a started battery warning remain active for
  arbitration while hidden by a layer indication. An active battery warning takes priority over
  a newly arising connection warning.
- Suppress continuous layer indication while warnings are active, including their dark phases,
  without changing its enabled setting. When warnings finish, resume the current layer's
  continuous indication if enabled and feedback can be displayed.
- Ignore on-demand battery and `LF_LAYER` requests during a warning without queuing them.
  `LF_LAYER_TOG` still changes the continuous-layer setting applied after warnings. If a warning
  begins during an on-demand battery display, explicit `LF_LAYER` display, or brightness
  preview, cancel that display without replaying it.
- Brightness keys change the setting and turn the display on if it is off. During a warning,
  they do not replace the warning with a preview or restart its sequence. Subsequent warning
  phases use the new brightness. If a layer indication is visible, retain it and use the new
  brightness when the warning resumes. Otherwise show the normal brightness preview when no
  warning is active.
- Connection and battery state continue to be tracked while another display is visible, the
  display is off, or feedback is asleep, so current state can be considered when output resumes.

## Inactivity sleep timer

- Start the module-wide timer at initialization. Only delivered position key-down events reset
  it, including layer-change and modifier-only keypresses. Release events themselves, connection changes,
  battery reports, programmatic layer changes, and scheduled LED work do not reset it. Layer
  changes alone do not wake sleeping feedback.
- Subscribe to position events without consuming them. The listener must precede any subscriber
  that captures key-downs to observe them immediately, but the module cannot guarantee the
  linked subscriber order. A captured key-down may be delayed or never reach the listener,
  leading to a delayed or missed wake or an early sleep. Every delivered key-down resets the
  timer from its processing time, including a re-raised or replayed event with an equal or
  older timestamp. Such a replay can extend the timeout, wake sleeping feedback, or cancel
  pending sleep during a battery warning. It must not turn a manually off display on or cause
  a completed one-time battery warning to repeat.
- The timer continues while the display is manually off, and keypresses still reset it.
  Expiration while off does not turn the display on.
- If the timer expires during a started battery warning, let the warning finish before sleeping.
  If it is paused for a layer indication, let the indication finish and then complete the
  warning. A keypress before completion resets the timer and cancels pending sleep. Deferring
  sleep does not itself reset the timer.
- If the first battery-check opportunity occurs at or after the inactivity deadline and the
  warning has not started, sleep wins. Leave the check pending for a fresh one-second
  connection-clear interval after a keypress wakes feedback.
- Otherwise, when the timer expires, turn off all LED feedback, including connection warnings.
  A subsequent keypress wakes feedback and starts a fresh interval; it does not by itself
  change the user's display-on/off setting.
- Sleep cancels a temporary layer indication, brightness preview, or on-demand battery display
  without replay after wake. Feedback caused by the waking keypress may still be shown.
- A new or continuing connection warning, connection changes, and battery reports do not wake
  feedback. Keep lightweight connection-state tracking active while asleep, but do not schedule
  warning checks or run warning animations or other LED display work until a keypress wakes it.
- Sleep and manual display off are independent. Waking must not turn on a display the user
  turned off; display controls retain their normal effects.

## Expected warning appearance

- Connection warnings retain the existing red blinking convention, including the
  highest-numbered missing required device and the generic warning when the strip cannot
  identify all configured peripheral slots. Update the indication as missing devices change.
- A low-battery warning is a generic red/yellow sequence using at most four LEDs; it does not
  identify a particular peripheral. On-demand battery display can be used after the warning to
  inspect devices.
- A missing or zero battery reading is displayed on request as one LED in the configured
  no-reading color, blue by default.

## Acceptance tests

Use a controllable monotonic clock and simulated connection, battery, display, and layer events
for deterministic state-machine tests. Verify LED output and pending or scheduled work. The
[acceptance-scenario coverage](sleep-timer-implementation-strategy.md#acceptance-scenario-coverage)
maps the numbered scenarios to automated evidence. The
[hardware test plan](hardware-tests.md#rewrite-hardware-results) records physical observations
and limitations.

1. A required peripheral missing at boot produces a connection warning without waiting for a boot window. A required peripheral disconnecting much later also produces a warning.
2. Before the battery check, connection warnings resolving for less than one second do not start it. A new disconnection resets the one-second wait. Once connections have remained resolved for one second and feedback can be displayed, check the latest available battery readings and show the full warning if any required peripheral is low.
3. If a required peripheral disconnects during the battery warning, the battery warning is not interrupted by the connection warning. When it finishes, show the connection warning if the peripheral is still missing and sleep is not due.
4. If the check finds no low reading, a later low report does not produce a warning, including when a battery had not reported at the time of the check. Additional low reports do not produce a second warning after the same power-on.
5. A layer change while either warning is visible takes priority. The layer state changes normally. If a battery warning is interrupted, its current phase resumes for its full duration after the layer indication, followed by the remaining phases. A keypress resets the inactivity timer; a release or programmatic change does not.
6. Brightness keys change the setting and turn the display on during a warning. The warning uses the new brightness without being replaced by a preview or restarted. Turning the display off keeps all LEDs dark.
7. With the timer enabled, no delivered key-down for the configured interval turns off all feedback, including an otherwise continuing connection warning, except that an active battery warning finishes first. Connection and battery events alone do not keep the display awake.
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
18. Layer changes caused by releases, delayed key behaviors, and programmatic actions interrupt active warnings while feedback can be displayed. A release event or programmatic change itself does not reset the timer or wake sleeping feedback; a separately delivered replayed key-down may do so.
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
29. A re-raised or replayed key-down delivered to the activity listener resets the timer from its processing time, even if its timestamp is equal to or older than a previously delivered key-down. If feedback is asleep, it wakes without changing a manually off display. During a battery warning, it can cancel pending sleep; a completed one-time battery warning does not repeat. Key-up events still do not reset or wake the timer, and normal combo and hold-tap behavior remains available.

Also verify initialization with early connection events; unavailable and zero battery readings;
required counts and identity or non-identity mappings; independent warning configurations;
threshold, blink, and timeout bounds; invalid formats; brightness limits; configured LED counts;
and runtime layer-hook count clamping. Run real-ZMK configuration validation and representative
firmware builds. Physical observations and exact processed event times must not be inferred from
builds or visual timing alone.

## Follow-up

- **TODO:** Investigate a module-managed post-link check of the actual firmware ELF. It should
  report an error if the sleep activity subscriber follows an enabled combo or hold-tap
  subscriber, while handling builds where sleep or either behavior is disabled. Verify that
  the check works with ZMK v0.3 before relying on it; it is not implemented yet.

## Open questions

None currently identified.
