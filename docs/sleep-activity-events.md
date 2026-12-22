# Sleep activity, combos, and hold-taps

This note explains how the inactivity timer detects key activity when ZMK combos and hold-tap
behaviors are involved. It describes the implementation tested with ZMK v0.3; see
[display controls](display.md#inactivity-sleep) for the user-facing sleep settings.

## The problem

The sleep timer needs to reset on a key press, even if that press eventually activates a layer,
produces only a modifier, or becomes part of a combo. It must not depend solely on the final
keycode: a layer key may not produce an ordinary keycode, and a hold-tap or combo can delay
deciding which behavior to invoke.

ZMK dispatches position events to subscribers in order. A subscriber can capture or handle an
event, stopping its delivery to later subscribers. Combos capture candidate key presses while
they decide whether a combo matches; an undecided hold-tap can also capture position events.
If the LED feedback listener runs after a capturing subscriber, it may not see the original
press when it happens. The result could be a missed or delayed wake, or an inactivity deadline
that does not reflect the key press.

Captured events may later be released to other subscribers or re-raised. Some re-raised events
can reach the activity listener again with their original timestamps. Each delivered key-down
resets the timer, so a replay can extend the timeout or wake feedback again after it has slept.

## How activity is handled

When `CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES` is nonzero, the module subscribes to
`zmk_position_state_changed`, independently of whether layer or warning feedback is enabled.
In the tested builds, the LED feedback subscriber is ordered before the combo and hold-tap
subscribers, so it can observe a press before they capture it. The listener returns
`ZMK_EV_EVENT_BUBBLE`: it observes the event without consuming it, leaving the combo, hold-tap,
and keymap behaviors to work normally.

The implementation in [`led_feedback.c`](../src/led_feedback.c):

1. Considers position events whose state is down; release events do not reset or wake the timer.
2. Wakes sleeping feedback and schedules a fresh inactivity deadline from the current processing
   time for every delivered key-down, including replays with the same or an older timestamp.
3. Keeps the user's manual display-on/off setting unchanged. A wake does not turn a manually
   off display on, although the waking key's own behavior may do so.

For example, if a key-down with timestamp 1,000 ms is accepted at 1,000 ms, the default
one-minute deadline becomes 61,000 ms. If that event is re-raised at 2,000 ms with the same
timestamp, the deadline moves to 62,000 ms. This example uses a one-second delay to make the
effect clear; actual delays depend on the keymap and event processing. A replay arriving after
the deadline can wake sleeping feedback or cancel pending sleep during a battery warning. It
does not restart a completed one-time battery warning.

## Layer changes are separate

The activity listener tracks key-downs; the separate layer listener reacts to
`zmk_layer_state_changed`. A press that changes layers can therefore both reset the sleep timer
and trigger a transient layer indication. A layer change caused by a release, a delayed
hold-tap decision, or a programmatic action can still show a layer indication while feedback is
awake, but the layer event itself does not reset the timer or wake sleeping feedback.

A transient layer indication can interrupt a connection or battery warning. Afterward, a
still-applicable connection warning restarts in red; a paused battery warning resumes its
interrupted phase for the full phase duration. If sleep becomes due during a started battery
warning, including while it is paused, sleep waits for the warning to finish unless a new
keypress resets the deadline.

## Validation and limits

- [`tests/native-sleep`](../tests/native-sleep/) runs a ZMK v0.3 native simulation using the
  real event manager, combo and hold-tap behaviors, the activity listener, and a test LED
  strip. Its checks exercise captured combo and hold-tap events, normal resulting keycodes,
  sleep and wake, a momentary layer key, and a modifier-only key. Warnings are disabled in
  this fixture. The firmware CI workflow runs this simulation.
- The real-ZMK [`validate_config.sh`](../tests/firmware-build/validate_config.sh) builds a
  fixture with layer feedback disabled and checks the linked subscriber addresses: the
  activity listener must precede both combo and hold-tap subscribers. This verifies the order
  for that build; the module does not explicitly set a subscriber priority that guarantees
  the same order for every ZMK version or build. If a capturing listener precedes it, a key-down
  can be delayed or not reach it: feedback may wake late, fail to wake, or sleep sooner than
  expected. Other modules that capture position events can also affect delivery.
- The host runtime tests `warning_runtime_sleep_replayed_key` and
  `warning_runtime_sleep_deferred_replayed_key` check replayed key-downs, including wake,
  manual display off, and sleep deferral during a battery warning. They call the listener
  directly with fake events, so they do not establish ZMK subscriber delivery order.
- [Hardware observations](spec/hardware-tests.md#rewrite-hardware-results) cover layer
  indication priority and several sleep interactions. They do not prove every combo or hold-tap
  configuration, exact event ordering, or all remaining timing checks.

The native fixture's [`validate.sh`](../tests/native-sleep/validate.sh) requires a ZMK v0.3
workspace and the `ZMK_WORKSPACE`, `MODULE_SOURCE_DIR`, and fresh `VALIDATION_BUILD_ROOT`
environment variables. Subscriber ordering and behavior should be rechecked when upgrading ZMK
or changing the build and event subscriptions.
