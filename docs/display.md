# Display on and off

The display starts enabled after every boot. Use the display keycodes to turn all LED feedback on
or off.

## Display controls

| Keycode      | Action                                                               |
| ------------ | -------------------------------------------------------------------- |
| `LF_ON`      | Turn the display on.                                                 |
| `LF_OFF`     | Turn the display off.                                                |
| `LF_TOG`     | Toggle the display on or off.                                        |
| `LF_BRI_INC` | Increase brightness and turn the display on. |
| `LF_BRI_DEC` | Decrease brightness and turn the display on. |

See the [keycodes documentation](keycodes.md) for all available bindings.

## Display off

When the display is off, layer feedback and battery status are suppressed. Consequently, `LF_LAYER`, `LF_LAYER_TOG`, `&led_bat N`, and standard ZMK [layer keycodes](https://zmk.dev/docs/keymaps/behaviors#layer-navigation-behaviors) do not update the display. See the [keycode documentation](keycodes.md) for details.
`LF_LAYER_TOG` still changes the continuous-layer setting while the display is off.

### Warnings while the display is off

Turning the display off hides [connection warnings](connection-feedback.md#connection-warnings)
and cancels a started [low-battery warning](battery-feedback.md#low-battery-warnings), even if
it is paused by a layer change. A canceled warning does not replay. If the battery check has not
happened yet, turning the display back on starts a fresh one-second connection-clear wait.

## Brightness keys

Brightness keys change the setting and turn the display on. Normally they show a preview; during a
warning they do not replace the warning or a higher-priority layer indication with a preview.
The warning uses the new brightness without restarting.

## Inactivity sleep

The separate module-wide sleep timer stops all LED feedback after one minute without a key press
by default. Set `CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES` to `0` to disable sleep, or
`1-60` for the timeout in minutes. The timer continues while the display is manually off.

Only a key press resets the timer or wakes feedback. Waking does not turn a manually off display
on, though the waking key's own action may do so. If sleep is due during a battery warning, the
warning finishes first, including any interrupted phase; a key press resets the deadline.
