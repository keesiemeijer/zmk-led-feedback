#!/bin/sh
set -eu

: "${ZMK_WORKSPACE:?Set ZMK_WORKSPACE to the West workspace}"
: "${MODULE_SOURCE_DIR:?Set MODULE_SOURCE_DIR to the module source}"
: "${VALIDATION_BUILD_ROOT:?Set VALIDATION_BUILD_ROOT to a fresh output directory}"

fixture="$MODULE_SOURCE_DIR/tests/native-sleep"
build="$VALIDATION_BUILD_ROOT/native-sleep"
log="$VALIDATION_BUILD_ROOT/native-sleep.log"
if [ -e "$build" ] || [ -e "$log" ]; then
    printf 'Native sleep test output already exists; choose a fresh directory\n' >&2
    exit 1
fi

mkdir -p "$VALIDATION_BUILD_ROOT"
cd "$ZMK_WORKSPACE"
west build -s "$ZMK_WORKSPACE/zmk/app" -d "$build" -b native_posix_64 -- \
    -DZephyr_DIR="$ZMK_WORKSPACE/zephyr/share/zephyr-package/cmake" \
    -DZMK_CONFIG="$fixture" "-DZMK_EXTRA_MODULES=$MODULE_SOURCE_DIR;$fixture"
"$build/zephyr/zmk.exe" --no-rt >"$log" 2>&1

grep -Fq 'combo: capturing position event 0' "$log"
grep -Fq 'combo: capturing position event 1' "$log"
grep -Fq 'hid_listener_keycode_pressed: usage_page 0x07 keycode 0x1C' "$log"
grep -Fq 'position_state_changed_listener: 0 capturing 2 down event' "$log"
grep -Fq 'hid_listener_keycode_pressed: usage_page 0x07 keycode 0xE0' "$log"
grep -Fq 'hid_listener_keycode_pressed: usage_page 0x07 keycode 0xE1' "$log"
grep -Fq 'hid_listener_keycode_pressed: usage_page 0x07 keycode 0x06' "$log"
awk '
    $1 == "PROBE_STRIP" {
        dark = $3 == 0 && $4 == 0 && $5 == 0
        green = $3 == 0 && $4 > 0 && $5 == 0
        if (phase == 0 && dark && $2 >= 60000 && $2 <= 60010) phase = 1
        else if (phase == 1 && green && $2 >= 90000 && $2 <= 90010) phase = 2
        else if (phase == 2 && dark && $2 >= 150014 && $2 <= 150024) phase = 3
        else if (phase == 3 && green && $2 >= 150049 && $2 <= 150059) phase = 4
        else if (phase == 4 && dark && $2 >= 210150 && $2 <= 210160) phase = 5
        else if (phase == 5 && green && $6 > 0) phase = 6
        else if (phase == 6 && green && $6 == 0) phase = 7
        else if (phase == 7 && dark && $2 >= 270000) phase = 8
        else if (phase == 8 && green && $2 >= 270000) phase = 9
    }
    END {
        if (phase != 9) {
            print "Native sleep timing or wake sequence did not match" > "/dev/stderr"
            exit 1
        }
    }
' "$log"
printf 'Native ZMK combo, hold-tap, layer, and modifier sleep validation passed\n'
