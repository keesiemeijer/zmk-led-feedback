# Connection feedback

A missing connection warning blinks red LEDs while a required peripheral is missing. Connection warnings are subject to sleep and display off. See
[warning behavior](../README.md#warning-behavior).

Connection warnings are disabled by default.

## Configuration

| Option                                         | Default | Description                                                                                |
| ---------------------------------------------- | ------- | ------------------------------------------------------------------------------------------ |
| `CONFIG_ZMK_LED_FEEDBACK_CONNECTION`           | `n`     | Enable connection warnings.                                                                |
| `CONFIG_ZMK_LED_FEEDBACK_REQUIRED_PERIPHERALS` | `-1`    | Shared warning filter: `-1` means all, `0` none, or `1..N` mapped device numbers required. |

Turning the display off hides a connection warning. See [display-off behavior](display.md#display-off).

New connection warnings do not wake sleeping feedback. A key press does wake it and shows the current
connection state if the display is on.

## Connection Warnings

The missing connection warning shows the number of the highest-numbered missing [required peripheral](#required-peripherals). It blinks red LEDs equal to its mapped [device number](peripheral-numbering.md#device-numbers-and-pairing-slots). For example, two blinking LEDs identify device 2.

If the strip has fewer LEDs than configured peripherals, it blinks all LEDs as a generic warning because it cannot reliably display each one. Only required peripherals are considered, optional peripherals are ignored.

### Required peripherals

Only required peripherals are used for connection (and battery) warnings. All paired peripherals are required by default. Use the shared [`CONFIG_ZMK_LED_FEEDBACK_REQUIRED_PERIPHERALS`](peripheral-numbering.md#required-peripherals) option to set the number of specific peripherals as required.
