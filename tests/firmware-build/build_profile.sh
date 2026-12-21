#!/bin/sh
set -eu

: "${ZMK_WORKSPACE:?Set ZMK_WORKSPACE to the West workspace}"
: "${MODULE_SOURCE_DIR:?Set MODULE_SOURCE_DIR to the module source}"
: "${ZMK_CONFIG_DIR:?Set ZMK_CONFIG_DIR to the firmware fixture configuration}"
: "${VALIDATION_BUILD_ROOT:?Set VALIDATION_BUILD_ROOT to a fresh output directory}"

profile=${1:?Provide a firmware profile}
shield=lf_test_dongle
connection=n
battery=n
threshold=unset
required=-1
layer=y
sleep=1
slots=2
strip=4
order=''
hook_binding=GLOBAL
extra_modules="$MODULE_SOURCE_DIR;$MODULE_SOURCE_DIR/tests/firmware-build/hooks"

case "$profile" in
    warnings-off)
        hook_binding=WEAK
        extra_modules=$MODULE_SOURCE_DIR
        set -- ;;
    connection-only)
        connection=y
        set -- -DCONFIG_ZMK_LED_FEEDBACK_CONNECTION=y ;;
    battery-monitoring-only)
        battery=y
        threshold=0
        set -- -DCONFIG_ZMK_LED_FEEDBACK_BATTERY=y -DCONFIG_ZMK_LED_FEEDBACK_BATTERY_WARNING_LEVEL=0 ;;
    battery-only)
        battery=y
        threshold=15
        required=1
        set -- -DCONFIG_ZMK_LED_FEEDBACK_BATTERY=y -DCONFIG_ZMK_LED_FEEDBACK_BATTERY_WARNING_LEVEL=15 \
            -DCONFIG_ZMK_LED_FEEDBACK_REQUIRED_PERIPHERALS=1 ;;
    both-warnings)
        connection=y
        battery=y
        threshold=15
        set -- -DCONFIG_ZMK_LED_FEEDBACK_CONNECTION=y -DCONFIG_ZMK_LED_FEEDBACK_BATTERY=y \
            -DCONFIG_ZMK_LED_FEEDBACK_BATTERY_WARNING_LEVEL=15 ;;
    battery-only-layer-disabled)
        layer=n
        battery=y
        threshold=15
        set -- -DCONFIG_ZMK_LED_FEEDBACK_LAYER=n -DCONFIG_ZMK_LED_FEEDBACK_BATTERY=y \
            -DCONFIG_ZMK_LED_FEEDBACK_BATTERY_WARNING_LEVEL=15 ;;
    short-strip-three-slots)
        shield=lf_test_dongle_short_strip
        connection=y
        slots=3
        strip=1
        set -- -DCONFIG_ZMK_LED_FEEDBACK_CONNECTION=y ;;
    sleep-disabled)
        sleep=0
        set -- -DCONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES=0 ;;
    mapped-optional)
        connection=y
        battery=y
        threshold=15
        required=1
        order=2,1
        set -- -DCONFIG_ZMK_LED_FEEDBACK_CONNECTION=y -DCONFIG_ZMK_LED_FEEDBACK_BATTERY=y \
            -DCONFIG_ZMK_LED_FEEDBACK_BATTERY_WARNING_LEVEL=15 \
            -DCONFIG_ZMK_LED_FEEDBACK_REQUIRED_PERIPHERALS=1 \
            '-DCONFIG_ZMK_LED_FEEDBACK_SLOT_ORDER="2,1"' ;;
    *) printf 'Unknown firmware profile: %s\n' "$profile" >&2; exit 1 ;;
esac

build="$VALIDATION_BUILD_ROOT/$profile"
log="$VALIDATION_BUILD_ROOT/$profile.log"
if [ -e "$build" ] || [ -e "$log" ]; then
    printf '%s: output already exists; choose a fresh directory\n' "$profile" >&2
    exit 1
fi
mkdir -p "$VALIDATION_BUILD_ROOT"
cd "$ZMK_WORKSPACE"
if ! west build -s "$ZMK_WORKSPACE/zmk/app" -d "$build" -b nice_nano_v2 -- \
    -DZephyr_DIR="$ZMK_WORKSPACE/zephyr/share/zephyr-package/cmake" \
    -DZMK_CONFIG="$ZMK_CONFIG_DIR" \
    "-DZMK_EXTRA_MODULES=$extra_modules" \
    "-DSHIELD=$shield" -DCONFIG_ZMK_DISPLAY=n "$@" >"$log" 2>&1; then
    printf '%s: firmware build failed\n' "$profile" >&2
    tail -n 50 "$log" >&2
    exit 1
fi

config="$build/zephyr/.config"
dts="$build/zephyr/zephyr.dts"
expect_line() {
    if ! grep -Fxq -- "$1" "$2"; then
        printf '%s: expected "%s" in %s\n' "$profile" "$1" "$2" >&2
        exit 1
    fi
}
for setting in "CONNECTION:$connection" "BATTERY:$battery" "LAYER:$layer"; do
    name=${setting%:*}
    value=${setting#*:}
    if [ "$value" = y ]; then
        expect_line "CONFIG_ZMK_LED_FEEDBACK_${name}=y" "$config"
    else
        expect_line "# CONFIG_ZMK_LED_FEEDBACK_${name} is not set" "$config"
    fi
done
if [ "$battery" = y ]; then
    expect_line "CONFIG_ZMK_LED_FEEDBACK_BATTERY_WARNING_LEVEL=$threshold" "$config"
fi
expect_line "CONFIG_ZMK_LED_FEEDBACK_REQUIRED_PERIPHERALS=$required" "$config"
expect_line "CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES=$sleep" "$config"
expect_line "CONFIG_ZMK_SPLIT_BLE_CENTRAL_PERIPHERALS=$slots" "$config"
expect_line "CONFIG_ZMK_LED_FEEDBACK_SLOT_ORDER=\"$order\"" "$config"
if ! grep -Eq "chain-length = <[[:space:]]*(0x0*$strip|$strip)[[:space:]]*>;" "$dts" ||
   ! grep -Fq 'zmk,led-feedback =' "$dts" ||
   ! grep -Fq 'compatible = "zmk,behavior-led-feedback";' "$dts" ||
   ! grep -Fq 'compatible = "zmk,behavior-led-feedback-battery";' "$dts"; then
    printf '%s: expected LED strip or behavior devicetree configuration missing\n' "$profile" >&2
    exit 1
fi
if [ ! -s "$build/zephyr/zmk.uf2" ]; then
    printf '%s: firmware UF2 missing or empty\n' "$profile" >&2
    exit 1
fi

if [ "$layer" = y ]; then
    readelf -sW "$build/zephyr/zmk.elf" >"$build/zephyr/led-feedback-symbols.txt"
    for symbol in zmk_led_feedback_layer_led_count zmk_led_feedback_layer_color; do
        if ! awk -v symbol="$symbol" -v binding="$hook_binding" \
            '$4 == "FUNC" && $5 == binding && $8 == symbol { found = 1 } END { exit !found }' \
            "$build/zephyr/led-feedback-symbols.txt"; then
            printf '%s: expected %s hook %s not linked\n' "$profile" "$hook_binding" "$symbol" >&2
            exit 1
        fi
    done
fi
if [ "$layer" = y ]; then
    printf '%s: firmware, configuration, devicetree, and %s hooks verified\n' "$profile" "$hook_binding"
else
    printf '%s: firmware, configuration, and devicetree verified (layer hooks disabled)\n' "$profile"
fi
