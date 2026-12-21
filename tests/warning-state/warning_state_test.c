#include "warning_state.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                       \
        }                                                                   \
    } while (0)

#define OUTPUT(state, expected_type, expected_count, expected_color)       \
    do {                                                                   \
        struct lf_warning_output output = lf_warning_get_output(&(state)); \
        CHECK(output.type == (expected_type));                             \
        CHECK(output.led_count == (expected_count));                       \
        CHECK(output.color == (expected_color));                           \
    } while (0)

static struct lf_warning_config config(bool connection, uint8_t threshold) {
    return (struct lf_warning_config){
        .peripheral_count = 2,
        .required_count = -1,
        .device_numbers = {1, 2},
        .connection_enabled = connection,
        .battery_threshold = threshold,
        .battery_blinks = 2,
        .blink_interval_ms = 500,
        .strip_length = 4,
    };
}

static int invalid_config(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(true, 20);
    CHECK(lf_warning_init(&state, &cfg, 0));
    CHECK(!lf_warning_init(&state, NULL, 0));
    cfg.device_numbers[1] = 1;
    CHECK(!lf_warning_init(&state, &cfg, 0));
    cfg = config(true, 20);
    cfg.required_count = 3;
    CHECK(!lf_warning_init(&state, &cfg, 0));
    cfg = config(true, 20);
    cfg.battery_threshold = 1;
    CHECK(!lf_warning_init(&state, &cfg, 0));
    cfg = config(true, 20);
    cfg.battery_blinks = 0;
    CHECK(!lf_warning_init(&state, &cfg, 0));
    cfg = config(true, 20);
    cfg.blink_interval_ms = 99;
    CHECK(!lf_warning_init(&state, &cfg, 0));
    cfg = config(true, 20);
    cfg.strip_length = 0;
    CHECK(!lf_warning_init(&state, &cfg, 0));
    return 0;
}

static int continuous_connections(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(true, 0);
    cfg.device_numbers[0] = 2;
    cfg.device_numbers[1] = 1;
    cfg.required_count = 1;
    CHECK(lf_warning_init(&state, &cfg, 0));
    CHECK(lf_warning_render_connection_phase(&state, 0));
    OUTPUT(state, LF_WARNING_OUTPUT_CONNECTION, 1, 0xFF0000);
    lf_warning_advance(&state, 500);
    OUTPUT(state, LF_WARNING_OUTPUT_CONNECTION, 0, 0);
    CHECK(lf_warning_is_active(&state));
    lf_warning_connection_event(&state, 600, 1, true);
    OUTPUT(state, LF_WARNING_OUTPUT_NONE, 0, 0);
    lf_warning_connection_event(&state, 30000, 0, false);
    CHECK(!lf_warning_is_active(&state));
    lf_warning_connection_event(&state, 60000, 1, false);
    CHECK(lf_warning_render_connection_phase(&state, 60000));
    OUTPUT(state, LF_WARNING_OUTPUT_CONNECTION, 1, 0xFF0000);
    return 0;
}

static int short_strip_warning(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(true, 20);
    cfg.peripheral_count = 3;
    cfg.device_numbers[2] = 3;
    cfg.strip_length = 1;
    CHECK(lf_warning_init(&state, &cfg, 0));
    lf_warning_connection_event(&state, 0, 0, true);
    lf_warning_connection_event(&state, 0, 1, true);
    CHECK(lf_warning_render_connection_phase(&state, 0));
    OUTPUT(state, LF_WARNING_OUTPUT_CONNECTION, 1, 0xFF0000);
    lf_warning_connection_event(&state, 100, 2, true);
    lf_warning_battery_event(&state, 100, 2, 10);
    lf_warning_advance(&state, 1100);
    OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 1, 0xFF0000);
    return 0;
}

static int battery_check_once(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(true, 20);
    CHECK(lf_warning_init(&state, &cfg, 0));
    lf_warning_battery_event(&state, 100, 0, 10);
    lf_warning_connection_event(&state, 200, 0, true);
    lf_warning_connection_event(&state, 300, 1, true);
    CHECK(lf_warning_next_deadline(&state) == 1300);
    lf_warning_connection_event(&state, 1000, 1, false);
    CHECK(lf_warning_next_deadline(&state) == LF_WARNING_NO_DEADLINE);
    lf_warning_connection_event(&state, 1200, 1, true);
    CHECK(lf_warning_next_deadline(&state) == 2200);
    lf_warning_battery_event(&state, 2000, 0, 80);
    lf_warning_battery_event(&state, 2100, 1, 10);
    lf_warning_advance(&state, 2199);
    OUTPUT(state, LF_WARNING_OUTPUT_NONE, 0, 0);
    lf_warning_advance(&state, 2200);
    OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 4, 0xFF0000);
    lf_warning_connection_event(&state, 2300, 0, false);
    OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 4, 0xFF0000);
    lf_warning_render_battery_phase(&state, 2300);
    CHECK(lf_warning_next_deadline(&state) == 2800);
    lf_warning_advance(&state, 2800);
    OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 4, 0xFFFF00);
    lf_warning_render_battery_phase(&state, 2800);
    lf_warning_advance(&state, 3300);
    OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 0, 0);
    lf_warning_render_battery_phase(&state, 3300);
    lf_warning_advance(&state, 4300);
    lf_warning_render_battery_phase(&state, 4300);
    lf_warning_advance(&state, 4800);
    lf_warning_render_battery_phase(&state, 4800);
    lf_warning_advance(&state, 5300);
    CHECK(state.battery_status == LF_WARNING_BATTERY_DONE);
    CHECK(lf_warning_render_connection_phase(&state, 5300));
    OUTPUT(state, LF_WARNING_OUTPUT_CONNECTION, 1, 0xFF0000);
    lf_warning_connection_event(&state, 5400, 0, true);
    lf_warning_battery_event(&state, 6000, 1, 5);
    lf_warning_advance(&state, 10000);
    OUTPUT(state, LF_WARNING_OUTPUT_NONE, 0, 0);
    return 0;
}

static int dark_connection_is_not_clear(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(true, 20);
    CHECK(lf_warning_init(&state, &cfg, 0));
    CHECK(lf_warning_render_connection_phase(&state, 0));
    lf_warning_advance(&state, 500);
    OUTPUT(state, LF_WARNING_OUTPUT_CONNECTION, 0, 0);
    lf_warning_connection_event(&state, 600, 0, true);
    lf_warning_advance(&state, 1500);
    CHECK(state.battery_status == LF_WARNING_BATTERY_PENDING);
    CHECK(state.clear_deadline_ms == LF_WARNING_NO_DEADLINE);
    lf_warning_connection_event(&state, 1600, 1, true);
    CHECK(state.clear_deadline_ms == 2600);
    return 0;
}

static int healthy_unavailable_and_optional(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(false, 20);
    const uint8_t readings[] = {0, 20, 80};
    for (size_t i = 0; i < sizeof(readings) / sizeof(readings[0]); i++) {
        CHECK(lf_warning_init(&state, &cfg, 0));
        lf_warning_battery_event(&state, 100, 0, readings[i]);
        lf_warning_advance(&state, 1000);
        CHECK(state.battery_status == LF_WARNING_BATTERY_DONE);
        lf_warning_battery_event(&state, 1001, 0, 5);
        OUTPUT(state, LF_WARNING_OUTPUT_NONE, 0, 0);
    }

    cfg.required_count = 1;
    cfg.device_numbers[0] = 2;
    cfg.device_numbers[1] = 1;
    CHECK(lf_warning_init(&state, &cfg, 0));
    lf_warning_battery_event(&state, 100, 0, 5);
    lf_warning_battery_event(&state, 200, 1, 0);
    lf_warning_advance(&state, 1000);
    CHECK(state.battery_status == LF_WARNING_BATTERY_DONE);
    lf_warning_battery_event(&state, 1001, 1, 5);
    OUTPUT(state, LF_WARNING_OUTPUT_NONE, 0, 0);

    cfg.required_count = 0;
    cfg.connection_enabled = true;
    CHECK(lf_warning_init(&state, &cfg, 0));
    CHECK(lf_warning_next_deadline(&state) == 1000);
    lf_warning_battery_event(&state, 200, 1, 5);
    lf_warning_advance(&state, 1000);
    CHECK(state.battery_status == LF_WARNING_BATTERY_DONE);
    OUTPUT(state, LF_WARNING_OUTPUT_NONE, 0, 0);
    return 0;
}

static int layer_pause_and_resume(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(false, 20);
    CHECK(lf_warning_init(&state, &cfg, 0));
    lf_warning_battery_event(&state, 100, 0, 10);
    lf_warning_set_layer(&state, 500, true);
    lf_warning_advance(&state, 1000);
    CHECK(state.battery_status == LF_WARNING_BATTERY_PENDING);
    lf_warning_set_layer(&state, 1500, false);
    OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 4, 0xFF0000);
    lf_warning_render_battery_phase(&state, 1500);

    uint64_t phase_start = 1500;
    for (enum lf_warning_battery_phase phase = LF_WARNING_BATTERY_RED;
         phase <= LF_WARNING_BATTERY_PAUSE; phase++) {
        uint64_t interrupted = phase_start + 100;
        lf_warning_set_layer(&state, interrupted, true);
        CHECK(lf_warning_is_active(&state));
        OUTPUT(state, LF_WARNING_OUTPUT_NONE, 0, 0);
        CHECK(lf_warning_next_deadline(&state) == LF_WARNING_NO_DEADLINE);
        lf_warning_set_layer(&state, interrupted + 500, false);
        CHECK(state.battery_phase == phase);
        lf_warning_render_battery_phase(&state, interrupted + 500);
        uint64_t duration = phase == LF_WARNING_BATTERY_PAUSE ? 1000 : 500;
        CHECK(lf_warning_next_deadline(&state) == interrupted + 500 + duration);
        phase_start = interrupted + 500 + duration;
        lf_warning_advance(&state, phase_start);
        if (phase < 2) {
            lf_warning_render_battery_phase(&state, phase_start);
        }
    }
    OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 4, 0xFF0000);
    return 0;
}

static int interrupted_connection(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(true, 0);
    CHECK(lf_warning_init(&state, &cfg, 0));
    CHECK(lf_warning_render_connection_phase(&state, 0));
    lf_warning_advance(&state, 500);
    lf_warning_set_layer(&state, 600, true);
    CHECK(lf_warning_is_active(&state));
    lf_warning_set_layer(&state, 1600, false);
    CHECK(lf_warning_render_connection_phase(&state, 1600));
    OUTPUT(state, LF_WARNING_OUTPUT_CONNECTION, 2, 0xFF0000);
    lf_warning_set_layer(&state, 1700, true);
    lf_warning_connection_event(&state, 1800, 0, true);
    lf_warning_connection_event(&state, 1900, 1, true);
    lf_warning_set_layer(&state, 2700, false);
    CHECK(!lf_warning_render_connection_phase(&state, 2700));
    OUTPUT(state, LF_WARNING_OUTPUT_NONE, 0, 0);
    return 0;
}

static int display_and_sleep_boundary(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(false, 20);
    CHECK(lf_warning_init(&state, &cfg, 0));
    lf_warning_battery_event(&state, 100, 0, 10);
    lf_warning_set_sleep_deadline(&state, 1000);
    lf_warning_advance(&state, 1000);
    CHECK(state.battery_status == LF_WARNING_BATTERY_PENDING);
    lf_warning_set_display(&state, 1000, false);
    lf_warning_set_sleep_deadline(&state, 90000);
    lf_warning_set_display(&state, 2000, true);
    CHECK(lf_warning_next_deadline(&state) == 3000);
    lf_warning_advance(&state, 3000);
    OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 4, 0xFF0000);
    lf_warning_render_battery_phase(&state, 3000);
    lf_warning_set_layer(&state, 3100, true);
    lf_warning_set_display(&state, 3200, false);
    lf_warning_set_layer(&state, 3300, false);
    lf_warning_set_display(&state, 3400, true);
    CHECK(state.battery_status == LF_WARNING_BATTERY_DONE);
    OUTPUT(state, LF_WARNING_OUTPUT_NONE, 0, 0);
    return 0;
}

static int clear_interval_resets(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(true, 20);
    CHECK(lf_warning_init(&state, &cfg, 0));
    lf_warning_connection_event(&state, 100, 0, true);
    lf_warning_connection_event(&state, 200, 1, true);
    CHECK(lf_warning_next_deadline(&state) == 1200);
    lf_warning_set_display(&state, 700, false);
    CHECK(lf_warning_next_deadline(&state) == LF_WARNING_NO_DEADLINE);
    lf_warning_set_display(&state, 5000, true);
    CHECK(lf_warning_next_deadline(&state) == 6000);
    lf_warning_set_layer(&state, 5500, true);
    lf_warning_advance(&state, 6000);
    CHECK(state.clear_ready);
    CHECK(state.battery_status == LF_WARNING_BATTERY_PENDING);
    lf_warning_connection_event(&state, 6100, 0, false);
    CHECK(!state.clear_ready);
    lf_warning_connection_event(&state, 6200, 0, true);
    CHECK(lf_warning_next_deadline(&state) == 7200);
    lf_warning_battery_event(&state, 6300, 0, 10);
    lf_warning_advance(&state, 7200);
    CHECK(state.battery_status == LF_WARNING_BATTERY_PENDING);
    lf_warning_set_layer(&state, 8000, false);
    OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 4, 0xFF0000);
    return 0;
}

static int full_battery_sequence(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(false, 20);
    cfg.battery_blinks = 10;
    CHECK(lf_warning_init(&state, &cfg, 0));
    lf_warning_battery_event(&state, 100, 0, 10);
    lf_warning_advance(&state, 1000);
    uint64_t now = 1500;
    for (int blink = 0; blink < 10; blink++) {
        OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 4, 0xFF0000);
        lf_warning_render_battery_phase(&state, now);
        CHECK(lf_warning_next_deadline(&state) == now + 500);
        now += 500;
        lf_warning_advance(&state, now);
        OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 4, 0xFFFF00);
        lf_warning_render_battery_phase(&state, now);
        now += 500;
        lf_warning_advance(&state, now);
        if (blink < 9) {
            OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 0, 0);
            lf_warning_render_battery_phase(&state, now);
            now += 1000;
            lf_warning_advance(&state, now);
        }
    }
    CHECK(state.battery_status == LF_WARNING_BATTERY_DONE);
    OUTPUT(state, LF_WARNING_OUTPUT_NONE, 0, 0);
    CHECK(now == 20500);
    return 0;
}

static int delayed_and_repeated_interruptions(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(false, 20);
    CHECK(lf_warning_init(&state, &cfg, 0));
    lf_warning_battery_event(&state, 100, 0, 10);
    lf_warning_advance(&state, 1000);
    CHECK(lf_warning_next_deadline(&state) == LF_WARNING_NO_DEADLINE);
    lf_warning_render_battery_phase(&state, 2000);
    CHECK(lf_warning_next_deadline(&state) == 2500);
    lf_warning_set_layer(&state, 2100, true);
    lf_warning_set_layer(&state, 2200, false);
    lf_warning_render_battery_phase(&state, 2200);
    CHECK(lf_warning_next_deadline(&state) == 2700);
    lf_warning_set_layer(&state, 2300, true);
    lf_warning_set_layer(&state, 2400, false);
    lf_warning_render_battery_phase(&state, 2400);
    CHECK(lf_warning_next_deadline(&state) == 2900);
    lf_warning_advance(&state, 2899);
    OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 4, 0xFF0000);
    lf_warning_advance(&state, 2900);
    OUTPUT(state, LF_WARNING_OUTPUT_BATTERY, 4, 0xFFFF00);
    return 0;
}

static int disabled_warning_options(void) {
    struct lf_warning_state state;
    struct lf_warning_config cfg = config(false, 0);
    CHECK(lf_warning_init(&state, &cfg, 0));
    CHECK(lf_warning_next_deadline(&state) == LF_WARNING_NO_DEADLINE);
    lf_warning_connection_event(&state, 100, 0, false);
    lf_warning_battery_event(&state, 200, 0, 10);
    lf_warning_advance(&state, 60000);
    CHECK(state.battery_levels[0] == 10);
    CHECK(!lf_warning_is_active(&state));
    OUTPUT(state, LF_WARNING_OUTPUT_NONE, 0, 0);
    return 0;
}

struct test_case {
    const char *name;
    int (*run)(void);
};

int main(int argc, char **argv) {
    static const struct test_case cases[] = {
        {"invalid_config", invalid_config},
        {"continuous_connections", continuous_connections},
        {"short_strip_warning", short_strip_warning},
        {"battery_check_once", battery_check_once},
        {"dark_connection_is_not_clear", dark_connection_is_not_clear},
        {"healthy_unavailable_and_optional", healthy_unavailable_and_optional},
        {"layer_pause_and_resume", layer_pause_and_resume},
        {"interrupted_connection", interrupted_connection},
        {"display_and_sleep_boundary", display_and_sleep_boundary},
        {"clear_interval_resets", clear_interval_resets},
        {"full_battery_sequence", full_battery_sequence},
        {"delayed_and_repeated_interruptions", delayed_and_repeated_interruptions},
        {"disabled_warning_options", disabled_warning_options},
    };
    if (argc != 2) {
        fprintf(stderr, "Expected a test case name\n");
        return 2;
    }
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        if (strcmp(argv[1], cases[i].name) == 0) {
            return cases[i].run();
        }
    }
    fprintf(stderr, "Unknown test case: %s\n", argv[1]);
    return 2;
}
