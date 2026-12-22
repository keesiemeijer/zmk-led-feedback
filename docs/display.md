# Display on and off

The display starts enabled after every boot. Use the display keycodes to turn all LED feedback on
or off.

## Display controls

| Keycode      | Action                                       |
| ------------ | -------------------------------------------- |
| `LF_ON`      | Turn the display on.                         |
| `LF_OFF`     | Turn the display off.                        |
| `LF_TOG`     | Toggle the display on or off.                |
| `LF_BRI_INC` | Increase brightness and turn the display on. |
| `LF_BRI_DEC` | Decrease brightness and turn the display on. |

See the [keycodes documentation](keycodes.md) for all available bindings.

## Display off

When the display is turned off, layer feedback and battery status are suppressed. Consequently, `LF_LAYER`, `LF_LAYER_TOG`, `&led_bat N`, and standard ZMK [layer keycodes](https://zmk.dev/docs/keymaps/behaviors#layer-navigation-behaviors) do not update the display. See the [keycode documentation](keycodes.md) for details.
`LF_LAYER_TOG` still changes the continuous-layer setting while the display is off.

### Warnings while the display is off

Turning the display off hides [connection warnings](connection-feedback.md#connection-warnings)
and cancels a started [low-battery warning](battery-feedback.md#low-battery-warnings).

## Brightness keys

Brightness keys change the setting and turn the display on. Normally they show a preview. During a
warning they do not replace the warning with the brightness preview. They show the warning in the updated brightness.

## Inactivity sleep

The module's default sleep timer stops all LED feedback after one minute without a key press. [Connection warnings](connection-feedback.md#connection-warnings) that happen when the dongle sleeps does not wake it up again.

Set `CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES` to `0` to disable the sleep timer, or
`1-60` for the timeout in minutes. Use this option in the zmk-config [`.conf`](dongle-setup.md#dongle-configuration-file) file for the dongle.

Example setting the sleep timer to 5 minutes.

```ini
CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES=5
```

A key press normally resets the timer or wakes feedback. Waking does not turn a manually off
display on. If sleep is due during a battery warning, the warning finishes first.

In some configurations, [combos](https://zmk.dev/docs/keymaps/combos) and [hold-taps](https://zmk.dev/docs/config/behaviors#hold-tap) can cause a key press to be noticed late or not at all. Feedback may then wake late, not wake, or go to sleep sooner than expected. A normal keypress after it will rectify this (timing) issue.

For how the timer handles combos, hold-taps, and layer changes, see
[sleep activity events](sleep-activity-events.md).
