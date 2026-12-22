#include <stdio.h>
#include <string.h>

#ifdef LF_FAKE_THREADS
#include <time.h>
#endif

#include "fake_zephyr.h"

uint64_t fake_now_ms;
struct device fake_device = {.ready = true};
struct led_rgb fake_pixels[4];
int fake_layer;
int fake_strip_updates;
int fake_connection_red_updates;

#include "../../src/led_feedback.c"

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            return 1;                                                       \
        }                                                                   \
    } while (0)

static int run_until(uint64_t limit_ms) {
    CHECK(limit_ms >= fake_now_ms);
    struct k_work_delayable *works[] = {
        &warning_work,
#if CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES > 0
        &sleep_work,
#endif
        &layer_show_work,
        &layer_clear_work,
        &battery_work,
    };
    for (int steps = 0; steps < 1000; steps++) {
        struct k_work_delayable *next = NULL;
        for (size_t index = 0; index < sizeof(works) / sizeof(works[0]); index++) {
            if (works[index]->pending && works[index]->deadline <= limit_ms &&
                (!next || works[index]->deadline < next->deadline)) {
                next = works[index];
            }
        }
        if (!next) {
            fake_now_ms = limit_ms;
            return 0;
        }
        if (next->deadline > fake_now_ms) {
            fake_now_ms = next->deadline;
        }
        next->pending = false;
        next->work.handler(&next->work);
    }
    CHECK(false);
    return 1;
}

static int pixels_match(uint8_t red, uint8_t green, uint8_t blue, size_t count) {
    for (size_t index = 0; index < 4; index++) {
        struct led_rgb expected = index < count ? (struct led_rgb){red, green, blue}
                                                : (struct led_rgb){0};
        if (memcmp(&fake_pixels[index], &expected, sizeof(expected)) != 0) {
            return false;
        }
    }
    return true;
}

static void connect_slot(uint8_t slot) {
    struct bt_conn conn = {.slot = slot};
    led_feedback_connected(&conn, 0);
}

static void disconnect_slot(uint8_t slot) {
    struct bt_conn conn = {.slot = slot};
    led_feedback_disconnected(&conn, 0);
}

static void report_battery(uint8_t slot, uint8_t level) {
    zmk_event_t event = {.source = slot, .state_of_charge = level};
    battery_listener(&event);
}

#if CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES > 0
static void report_key_state(bool pressed) {
    struct zmk_position_state_changed event = {.state = pressed, .timestamp = fake_now_ms};
    position_listener((const zmk_event_t *)&event);
}
#endif

static int initialize_continuous_layer(void) {
    layer_always_on = true;
    connect_slot(0);
    connect_slot(1);
    CHECK(led_feedback_init() == 0);
    CHECK(layer_init() == 0);
#if CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES > 0
    CHECK(sleep_init() == 0);
#endif
    CHECK(run_until(0) == 0);
    return 0;
}

static int test_priority_and_restore(void) {
    CHECK(led_feedback_init() == 0);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(64, 0, 0, 2));
    connect_slot(0);
    report_battery(0, 10);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(64, 0, 0, 2));
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_PENDING);
    fake_layer = 1;
    layer_listener(NULL);
    zmk_led_feedback_show_battery(1);
    zmk_led_feedback_show_layer();
    zmk_led_feedback_change_brightness(1);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(0, 80, 0, 2));
    CHECK(!battery_work.pending);
    zmk_led_feedback_set_layer_always_on(1);
    connect_slot(1);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(0, 80, 0, 2));
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(80, 0, 0, 4));
    CHECK(run_until(10000) == 0);
    CHECK(pixels_match(0, 80, 0, 2));
    CHECK(!warning_rendered);
    return 0;
}

static int test_display_controls(void) {
    CHECK(led_feedback_init() == 0);
    connect_slot(0);
    connect_slot(1);
    report_battery(0, 10);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(64, 0, 0, 4));
    zmk_led_feedback_set_enabled(0);
    CHECK(pixels_match(0, 0, 0, 0));
    CHECK(run_until(1000) == 0);
    zmk_led_feedback_change_brightness(1);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(0, 80, 0, 4));
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    CHECK(run_until(2000) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}

static int test_controls_during_battery_warning(void) {
    CHECK(led_feedback_init() == 0);
    connect_slot(0);
    connect_slot(1);
    report_battery(0, 10);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(64, 0, 0, 4));

    fake_layer = 3;
    layer_listener(NULL);
    zmk_led_feedback_show_battery(1);
    zmk_led_feedback_show_layer();
    zmk_led_feedback_set_layer_always_on(1);
    zmk_led_feedback_change_brightness(1);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(0, 0, 80, 4));
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_ACTIVE);
    CHECK(!battery_work.pending);
    CHECK(!layer_show_work.pending);

    CHECK(run_until(2000) == 0);
    CHECK(pixels_match(80, 0, 0, 4));
    CHECK(run_until(11000) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    CHECK(pixels_match(0, 0, 80, 4));
    return 0;
}

static int test_warning_brightness_and_suppressed_requests(void) {
    CHECK(initialize_continuous_layer() == 0);
    report_battery(0, 10);
    CHECK(run_until(1100) == 0);
    CHECK(pixels_match(64, 0, 0, 4));
    CHECK(warning_state.phase_deadline_ms == 1500);
#if CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES > 0
    report_key_state(true);
    CHECK(sleep_work.deadline == 61100);
#endif
    zmk_led_feedback_show_layer();
    zmk_led_feedback_show_battery(1);
    zmk_led_feedback_change_brightness(1);
    CHECK(run_until(1100) == 0);
    CHECK(pixels_match(80, 0, 0, 4));
    CHECK(warning_state.phase_deadline_ms == 1500);
    CHECK(!layer_show_work.pending && !battery_work.pending);
    CHECK(run_until(1500) == 0);
    CHECK(pixels_match(80, 80, 0, 4));
    CHECK(run_until(10000) == 0);
    CHECK(pixels_match(0, 80, 0, 1));
    CHECK(!battery_work.pending);
    return 0;
}

static int test_connection_dark_phase_and_layer_toggle(void) {
    CHECK(initialize_continuous_layer() == 0);
    CHECK(run_until(1000) == 0);
    disconnect_slot(1);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(64, 0, 0, 2));
    zmk_led_feedback_show_layer();
    zmk_led_feedback_set_layer_always_on(-1);
    zmk_led_feedback_change_brightness(1);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(80, 0, 0, 2));
    CHECK(warning_state.phase_deadline_ms == 1500);
    CHECK(run_until(1500) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    zmk_led_feedback_set_layer_always_on(1);
    zmk_led_feedback_show_layer();
    CHECK(run_until(1500) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    connect_slot(1);
    CHECK(run_until(1500) == 0);
    CHECK(pixels_match(0, 80, 0, 1));
    CHECK(!layer_show_work.pending);
    return 0;
}

static int test_brightness_turns_on_connection_warning(void) {
    CHECK(led_feedback_init() == 0);
    CHECK(run_until(0) == 0);
    zmk_led_feedback_set_enabled(0);
    CHECK(pixels_match(0, 0, 0, 0));
    zmk_led_feedback_change_brightness(1);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(80, 0, 0, 2));
    CHECK(!layer_show_work.pending);
    return 0;
}

static int test_warning_cancels_layer_requests_and_preview(void) {
    CHECK(led_feedback_init() == 0);
    connect_slot(0);
    connect_slot(1);
    CHECK(run_until(1000) == 0);
    zmk_led_feedback_show_layer();
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(0, 64, 0, 1));
    disconnect_slot(1);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(64, 0, 0, 2));
    connect_slot(1);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    zmk_led_feedback_change_brightness(1);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(0, 80, 0, 4));
    disconnect_slot(1);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(80, 0, 0, 2));
    connect_slot(1);
    CHECK(run_until(3000) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    CHECK(brightness == 80);
    return 0;
}

static int test_display_off_restarts_battery_clear_wait(void) {
    CHECK(initialize_continuous_layer() == 0);
    report_battery(0, 10);
    CHECK(run_until(500) == 0);
    zmk_led_feedback_set_enabled(0);
    CHECK(run_until(1500) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_PENDING);
    zmk_led_feedback_set_enabled(1);
    CHECK(run_until(2499) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_PENDING);
    CHECK(run_until(2500) == 0);
    CHECK(pixels_match(64, 0, 0, 4));
    return 0;
}

static int test_brightness_stops_at_bounds(void) {
    CHECK(led_feedback_init() == 0);
    connect_slot(0);
    connect_slot(1);
    CHECK(run_until(0) == 0);
    for (int step = 0; step < 10; step++) {
        zmk_led_feedback_change_brightness(1);
    }
    CHECK(brightness == CONFIG_ZMK_LED_FEEDBACK_MAX_BRIGHTNESS);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(0, 128, 0, 4));

    for (int step = 0; step < 10; step++) {
        zmk_led_feedback_change_brightness(-1);
    }
    CHECK(brightness == CONFIG_ZMK_LED_FEEDBACK_MIN_BRIGHTNESS);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(0, 10, 0, 4));
    return 0;
}

static int test_early_connection(void) {
    connect_slot(0);
    connect_slot(1);
    CHECK(led_feedback_init() == 0);
    CHECK(run_until(0) == 0);
    CHECK(!warning_state.connection_active);
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}

static int test_layer_before_warning_initialization(void) {
    connect_slot(0);
    connect_slot(1);
    fake_layer = 1;
    layer_listener(NULL);
    CHECK(run_until(0) == 0);
    CHECK(transient_layer_active);
    CHECK(led_feedback_init() == 0);
    report_battery(0, 10);
    CHECK(warning_state.layer_active);
    CHECK(run_until(999) == 0);
    CHECK(pixels_match(0, 64, 0, 2));
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(64, 0, 0, 4));
    return 0;
}

static int test_early_battery_and_disconnect_order(void) {
    connect_slot(0);
    connect_slot(1);
    report_battery(0, 10);
    disconnect_slot(0);
    connect_slot(0);
    report_battery(1, 10);
    CHECK(led_feedback_init() == 0);
    CHECK(warning_state.connected_slots == 3);
    CHECK(warning_state.battery_levels[0] == 0);
    CHECK(warning_state.battery_levels[1] == 10);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(64, 0, 0, 4));
    return 0;
}

static int test_stale_layer_and_battery_callbacks(void) {
    CHECK(initialize_continuous_layer() == 0);
    fake_layer = 1;
    layer_listener(NULL);
    CHECK(run_until(0) == 0);
    zmk_led_feedback_show_battery(1);
    CHECK(run_until(500) == 0);
    CHECK(pixels_match(0, 0, 64, 1));
    layer_clear_handler(&layer_clear_work.work);
    CHECK(pixels_match(0, 0, 64, 1));
    zmk_led_feedback_set_enabled(0);
    zmk_led_feedback_set_enabled(1);
    CHECK(run_until(500) == 0);
    CHECK(pixels_match(0, 64, 0, 4));
    battery_handler(&battery_work.work);
    CHECK(!battery_work.pending);
    CHECK(pixels_match(0, 64, 0, 4));
    return 0;
}

static int test_stale_battery_callback_after_restart(void) {
    CHECK(initialize_continuous_layer() == 0);
    zmk_led_feedback_show_battery(1);
    CHECK(run_until(100) == 0);
    zmk_led_feedback_show_battery(2);
    CHECK(battery_work.deadline == 600);
    battery_handler(&battery_work.work);
    CHECK(pixels_match(0, 0, 0, 0));
    CHECK(battery_work.pending && battery_work.deadline == 600);
    CHECK(run_until(600) == 0);
    CHECK(pixels_match(0, 0, 64, 1));
    return 0;
}

static int test_battery_only_feedback(void) {
    CHECK(led_feedback_init() == 0);
    connect_slot(0);
    connect_slot(1);
    CHECK(run_until(20000) == 0);
    disconnect_slot(1);
    CHECK(run_until(20000) == 0);
    CHECK(pixels_match(64, 0, 0, 2));
    connect_slot(1);
    CHECK(run_until(20000) == 0);
    report_battery(1, 0);
    zmk_led_feedback_show_battery(2);
    CHECK(run_until(20500) == 0);
    CHECK(pixels_match(0, 0, 64, 1));
    CHECK(run_until(21500) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}

static int test_interrupted_battery_display(void) {
    CHECK(led_feedback_init() == 0);
    connect_slot(0);
    connect_slot(1);
    report_battery(0, 80);
    CHECK(run_until(0) == 0);
    zmk_led_feedback_show_battery(1);
    CHECK(run_until(500) == 0);
    CHECK(pixels_match(0, 64, 0, 4));
    disconnect_slot(1);
    CHECK(run_until(500) == 0);
    CHECK(pixels_match(64, 0, 0, 2));
    CHECK(!battery_work.pending);
    connect_slot(1);
    CHECK(run_until(500) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    CHECK(run_until(2500) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}

static int test_battery_request_releases_transient_layer(void) {
    CHECK(initialize_continuous_layer() == 0);
    fake_layer = 1;
    layer_listener(NULL);
    CHECK(run_until(0) == 0);
    CHECK(warning_state.layer_active);

    zmk_led_feedback_show_battery(1);
    CHECK(!warning_state.layer_active);
    disconnect_slot(1);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(64, 0, 0, 2));
    CHECK(!battery_work.pending);
    return 0;
}

static int test_display_off_during_paused_warning(void) {
    CHECK(initialize_continuous_layer() == 0);
    report_battery(0, 10);
    CHECK(run_until(1000) == 0);
    fake_layer = 1;
    layer_listener(NULL);
    CHECK(run_until(1000) == 0);
    CHECK(warning_state.layer_active);
    zmk_led_feedback_set_enabled(0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    zmk_led_feedback_set_enabled(1);
    CHECK(run_until(10000) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    CHECK(pixels_match(0, 64, 0, 2));
    return 0;
}

static int test_battery_only_required_filter(void) {
    CHECK(led_feedback_init() == 0);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    connect_slot(1);
    report_battery(1, 10);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    connect_slot(0);
    report_battery(0, 10);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(64, 0, 0, 4));
    CHECK(run_until(10000) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}

static int test_battery_restart(void) {
    CHECK(led_feedback_init() == 0);
    connect_slot(0);
    connect_slot(1);
    report_battery(0, 10);
    CHECK(run_until(1500) == 0);
    CHECK(pixels_match(64, 64, 0, 4));
    disconnect_slot(1);
    CHECK(run_until(1500) == 0);
    CHECK(pixels_match(64, 64, 0, 4));
    CHECK(run_until(9999) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_ACTIVE);
    CHECK(run_until(10000) == 0);
    CHECK(pixels_match(64, 0, 0, 2));
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    return 0;
}

static int test_delayed_deadline(void) {
    CHECK(led_feedback_init() == 0);
    connect_slot(0);
    connect_slot(1);
    CHECK(run_until(0) == 0);
    fake_now_ms = 19900;
    disconnect_slot(0);
    CHECK(run_until(19900) == 0);
    CHECK(warning_state.connection_active);
    CHECK(pixels_match(64, 0, 0, 1));

    fake_now_ms = 20001;
    disconnect_slot(1);
    CHECK(run_until(20001) == 0);
    CHECK(pixels_match(64, 0, 0, 2));
    CHECK(warning_state.connection_active);
    CHECK(warning_state.connected_slots == 0);
    return 0;
}

static int test_connection_phase_exact_deadline(void) {
    CHECK(led_feedback_init() == 0);
    connect_slot(0);
    connect_slot(1);
    CHECK(run_until(0) == 0);

    fake_now_ms = 19500;
    disconnect_slot(0);
    CHECK(run_until(19500) == 0);
    CHECK(warning_state.connection_active);
    CHECK(warning_state.phase_deadline_ms == 20000);
    CHECK(pixels_match(64, 0, 0, 1));

    CHECK(run_until(20000) == 0);
    CHECK(warning_state.connection_active);
    CHECK(pixels_match(0, 0, 0, 0));
    CHECK(run_until(20500) == 0);
    CHECK(pixels_match(64, 0, 0, 1));
    return 0;
}

static int test_delayed_connection_render(void) {
    CHECK(led_feedback_init() == 0);
    connect_slot(0);
    connect_slot(1);
    CHECK(run_until(0) == 0);

    fake_now_ms = 19400;
    disconnect_slot(0);
    CHECK(warning_state.connection_pending);
    CHECK(!warning_state.connection_active);
    fake_now_ms = 19501;
    warning_work.pending = false;
    warning_work_handler(NULL);
    CHECK(!warning_state.connection_pending);
    CHECK(warning_state.connection_active);
    CHECK(warning_state.phase_deadline_ms == 20001);
    CHECK(pixels_match(64, 0, 0, 1));
    return 0;
}

static int test_suppressed_connection_preserves_battery(void) {
    CHECK(led_feedback_init() == 0);
    connect_slot(0);
    connect_slot(1);
    CHECK(run_until(0) == 0);

    fake_now_ms = 19500;
    report_battery(0, 10);
    CHECK(run_until(19500) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_ACTIVE);
    CHECK(pixels_match(64, 0, 0, 4));

    fake_now_ms = 19501;
    disconnect_slot(1);
    CHECK(!warning_state.connection_pending);
    fake_now_ms = 19502;
    warning_work.pending = false;
    warning_work_handler(NULL);
    CHECK(!warning_state.connection_active);
    CHECK(!warning_state.connection_pending);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_ACTIVE);
    CHECK(pixels_match(64, 0, 0, 4));
    return 0;
}

static int test_display_off_before_init(void) {
    zmk_led_feedback_set_enabled(0);
    CHECK(led_feedback_init() == 0);
    CHECK(run_until(0) == 0);
    CHECK(!warning_state.display_enabled);
    CHECK(pixels_match(0, 0, 0, 0));
    connect_slot(0);
    connect_slot(1);
    report_battery(0, 10);
    CHECK(run_until(0) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_PENDING);
    CHECK(pixels_match(0, 0, 0, 0));
    zmk_led_feedback_set_enabled(1);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(64, 0, 0, 4));
    return 0;
}

static int test_layer_hooks(void) {
    CHECK(led_feedback_init() == 0);
    connect_slot(0);
    connect_slot(1);
    CHECK(run_until(0) == 0);
    fake_layer = 3;
    layer_listener(NULL);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(0, 0, 64, 4));
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}

#if CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES > 0
static int test_sleep_inactivity_timeout(void) {
    CHECK(initialize_continuous_layer() == 0);
    CHECK(run_until(1000) == 0);
    CHECK(sleep_work.deadline == 60000);
    CHECK(run_until(39999) == 0);

    fake_now_ms = 40000;
    report_key_state(true);
    CHECK(sleep_work.deadline == 100000);
    fake_now_ms = 40001;
    report_key_state(false);
    CHECK(sleep_work.deadline == 100000);
    sleep_timeout_handler(NULL);
    CHECK(sleep_work.deadline == 100000);
    CHECK(!feedback_sleeping());

    CHECK(run_until(99999) == 0);
    CHECK(pixels_match(0, 64, 0, 1));
    CHECK(run_until(100000) == 0);
    CHECK(feedback_sleeping());
    CHECK(pixels_match(0, 0, 0, 0));

    report_key_state(false);
    CHECK(feedback_sleeping());
    report_key_state(true);
    CHECK(run_until(100000) == 0);
    CHECK(!feedback_sleeping());
    CHECK(sleep_work.deadline == 160000);
    CHECK(pixels_match(0, 64, 0, 1));
    return 0;
}

static int test_sleep_waits_for_battery_warning(void) {
    CHECK(initialize_continuous_layer() == 0);

    report_battery(0, 10);
    CHECK(run_until(1000) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_ACTIVE);
    sleep_deadline_ms = 1500;
    lf_warning_set_sleep_deadline(&warning_state, 1500);
    k_work_reschedule(&sleep_work, K_MSEC(500));

    CHECK(run_until(1500) == 0);
    CHECK(!feedback_sleeping());
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_ACTIVE);

    CHECK(run_until(10000) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    CHECK(feedback_sleeping());
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}

static int test_sleep_deferred_reset(void) {
    CHECK(initialize_continuous_layer() == 0);
    report_battery(0, 10);
    CHECK(run_until(1000) == 0);
    sleep_deadline_ms = 1500;
    lf_warning_set_sleep_deadline(&warning_state, 1500);
    k_work_reschedule(&sleep_work, K_MSEC(500));
    CHECK(run_until(1500) == 0);
    CHECK(!feedback_sleeping());
    report_key_state(true);
    CHECK(sleep_work.deadline == 61500);
    CHECK(run_until(10000) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    CHECK(!feedback_sleeping());
    CHECK(pixels_match(0, 64, 0, 1));
    return 0;
}

static int test_sleep_deferred_replayed_key(void) {
    CHECK(initialize_continuous_layer() == 0);
    struct zmk_position_state_changed event = {.state = true, .timestamp = 0};
    position_listener((const zmk_event_t *)&event);
    report_battery(0, 10);
    CHECK(run_until(1000) == 0);
    sleep_deadline_ms = 1500;
    lf_warning_set_sleep_deadline(&warning_state, 1500);
    k_work_reschedule(&sleep_work, K_MSEC(500));
    CHECK(run_until(1500) == 0);
    CHECK(!feedback_sleeping());
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_ACTIVE);
    position_listener((const zmk_event_t *)&event);
    CHECK(sleep_work.deadline == 61500);
    CHECK(run_until(10000) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    CHECK(!feedback_sleeping());
    CHECK(pixels_match(0, 64, 0, 1));
    position_listener((const zmk_event_t *)&event);
    CHECK(sleep_work.deadline == 70000);
    CHECK(run_until(12000) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    CHECK(!warning_rendered);
    CHECK(pixels_match(0, 64, 0, 1));
    CHECK(run_until(70000) == 0);
    CHECK(feedback_sleeping());
    position_listener((const zmk_event_t *)&event);
    CHECK(!feedback_sleeping());
    CHECK(run_until(71000) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    CHECK(!warning_rendered);
    return 0;
}

static int test_sleep_deferred_display_off(void) {
    CHECK(initialize_continuous_layer() == 0);
    report_battery(0, 10);
    CHECK(run_until(1000) == 0);
    sleep_deadline_ms = 1500;
    lf_warning_set_sleep_deadline(&warning_state, 1500);
    k_work_reschedule(&sleep_work, K_MSEC(500));
    CHECK(run_until(1500) == 0);
    CHECK(!feedback_sleeping());
    zmk_led_feedback_set_enabled(0);
    CHECK(run_until(1500) == 0);
    CHECK(feedback_sleeping());
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}

static int test_sleep_waits_for_paused_battery(void) {
    CHECK(initialize_continuous_layer() == 0);
    report_battery(0, 10);
    CHECK(run_until(1100) == 0);
    fake_layer = 1;
    layer_listener(NULL);
    CHECK(run_until(1100) == 0);
    CHECK(pixels_match(0, 64, 0, 2));
    sleep_deadline_ms = 1200;
    lf_warning_set_sleep_deadline(&warning_state, 1200);
    k_work_reschedule(&sleep_work, K_MSEC(100));
    CHECK(run_until(1200) == 0);
    CHECK(!feedback_sleeping());
    CHECK(run_until(2100) == 0);
    CHECK(pixels_match(64, 0, 0, 4));
    CHECK(run_until(11099) == 0);
    CHECK(!feedback_sleeping());
    CHECK(run_until(11100) == 0);
    CHECK(feedback_sleeping());
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}

static int test_sleep_paused_warning_keypress_cancels_deferral(void) {
    CHECK(initialize_continuous_layer() == 0);
    report_battery(0, 10);
    CHECK(run_until(1100) == 0);
    fake_layer = 1;
    layer_listener(NULL);
    CHECK(run_until(1100) == 0);
    sleep_deadline_ms = 1200;
    lf_warning_set_sleep_deadline(&warning_state, 1200);
    k_work_reschedule(&sleep_work, K_MSEC(100));
    CHECK(run_until(1200) == 0);
    CHECK(!feedback_sleeping());
    report_key_state(true);
    CHECK(sleep_work.deadline == 61200);
    CHECK(run_until(11100) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    CHECK(!feedback_sleeping());
    CHECK(pixels_match(0, 64, 0, 2));
    return 0;
}

static int test_sleep_after_battery_skips_connection_flash(void) {
    CHECK(initialize_continuous_layer() == 0);
    report_battery(0, 10);
    CHECK(run_until(1000) == 0);
    sleep_deadline_ms = 1500;
    lf_warning_set_sleep_deadline(&warning_state, 1500);
    k_work_reschedule(&sleep_work, K_MSEC(500));
    disconnect_slot(1);
    int connection_updates = fake_connection_red_updates;
    CHECK(run_until(10000) == 0);
    CHECK(feedback_sleeping());
    CHECK(fake_connection_red_updates == connection_updates);
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}

static int test_sleep_at_battery_check_boundary(void) {
    CHECK(initialize_continuous_layer() == 0);
    report_battery(0, 10);
    sleep_deadline_ms = 1000;
    lf_warning_set_sleep_deadline(&warning_state, 1000);
    k_work_reschedule(&sleep_work, K_MSEC(1000));
    CHECK(run_until(1000) == 0);
    CHECK(feedback_sleeping());
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_PENDING);
    report_key_state(true);
    CHECK(run_until(1999) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_PENDING);
    CHECK(run_until(2000) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_ACTIVE);
    CHECK(pixels_match(64, 0, 0, 4));
    return 0;
}

static int test_sleep_display_off(void) {
    zmk_led_feedback_set_enabled(0);
    CHECK(initialize_continuous_layer() == 0);
    CHECK(run_until(20000) == 0);
    CHECK(sleep_work.deadline == 60000);
    CHECK(pixels_match(0, 0, 0, 0));

    fake_now_ms = 30000;
    report_key_state(true);
    CHECK(sleep_work.deadline == 90000);
    CHECK(pixels_match(0, 0, 0, 0));

    zmk_led_feedback_set_enabled(1);
    CHECK(run_until(30000) == 0);
    CHECK(sleep_work.deadline == 90000);

    zmk_led_feedback_set_enabled(0);
    CHECK(sleep_work.pending);
    fake_now_ms = 50000;
    report_key_state(true);
    CHECK(pixels_match(0, 0, 0, 0));

    CHECK(sleep_work.deadline == 110000);
    CHECK(run_until(110000) == 0);
    CHECK(feedback_sleeping());
    report_key_state(true);
    CHECK(run_until(110000) == 0);
    CHECK(!feedback_sleeping());
    CHECK(!atomic_get(&leds_enabled));
    CHECK(pixels_match(0, 0, 0, 0));
    zmk_led_feedback_set_enabled(1);
    CHECK(run_until(110000) == 0);
    CHECK(atomic_get(&leds_enabled));
    CHECK(sleep_work.deadline == 170000);
    return 0;
}

static int test_sleep_cancels_battery_display(void) {
    CHECK(initialize_continuous_layer() == 0);
    CHECK(run_until(59500) == 0);
    zmk_led_feedback_show_battery(1);
    CHECK(battery_work.pending);
    CHECK(run_until(60000) == 0);
    CHECK(feedback_sleeping());
    CHECK(!battery_work.pending);
    CHECK(pixels_match(0, 0, 0, 0));
    report_key_state(true);
    CHECK(run_until(60000) == 0);
    CHECK(!battery_work.pending);
    CHECK(pixels_match(0, 64, 0, 1));
    return 0;
}

static int test_sleep_cancels_layer_and_preview(void) {
    CHECK(initialize_continuous_layer() == 0);
    layer_always_on = false;
    CHECK(run_until(59500) == 0);
    fake_layer = 1;
    layer_listener(NULL);
    CHECK(run_until(59500) == 0);
    CHECK(pixels_match(0, 64, 0, 2));
    CHECK(run_until(60000) == 0);
    CHECK(feedback_sleeping());
    report_key_state(true);
    CHECK(run_until(60000) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    CHECK(run_until(119500) == 0);
    zmk_led_feedback_change_brightness(1);
    CHECK(run_until(119500) == 0);
    CHECK(pixels_match(0, 80, 0, 4));
    CHECK(run_until(120000) == 0);
    CHECK(feedback_sleeping());
    report_key_state(true);
    CHECK(run_until(120000) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}

static int test_sleep_during_connection_warning(void) {
    CHECK(led_feedback_init() == 0);
    CHECK(sleep_init() == 0);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(64, 0, 0, 2));
    CHECK(run_until(59999) == 0);
    connect_slot(0);
    report_battery(0, 10);
    report_key_state(false);
    layer_listener(NULL);
    CHECK(sleep_work.deadline == 60000);
    CHECK(run_until(59999) == 0);
    CHECK(pixels_match(0, 64, 0, 1));
    CHECK(run_until(60000) == 0);
    CHECK(feedback_sleeping());
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}

static int test_sleep_tracks_events_without_waking(void) {
    CHECK(initialize_continuous_layer() == 0);
    CHECK(run_until(60000) == 0);
    CHECK(feedback_sleeping());
    int updates = fake_strip_updates;
    layer_listener(NULL);
    disconnect_slot(1);
    report_battery(0, 15);
    warning_work_handler(NULL);
    layer_show_handler(&layer_show_work.work);
    layer_clear_handler(&layer_clear_work.work);
    battery_handler(&battery_work.work);
    CHECK(!(warning_state.connected_slots & (1U << 1)));
    CHECK(warning_state.battery_levels[0] == 15);
    CHECK(!warning_work.pending);
    CHECK(!layer_show_work.pending);
    CHECK(feedback_sleeping());
    CHECK(pixels_match(0, 0, 0, 0));
    CHECK(fake_strip_updates == updates);
    report_key_state(false);
    CHECK(feedback_sleeping());
    report_key_state(true);
    CHECK(run_until(60000) == 0);
    CHECK(!feedback_sleeping());
    CHECK(pixels_match(64, 0, 0, 2));
    return 0;
}

static int test_sleep_reconnection_without_waking(void) {
    CHECK(initialize_continuous_layer() == 0);
    CHECK(run_until(60000) == 0);
    disconnect_slot(1);
    connect_slot(1);
    CHECK(feedback_sleeping());
    CHECK(!warning_work.pending);
    report_key_state(true);
    CHECK(run_until(60000) == 0);
    CHECK(!feedback_sleeping());
    CHECK(pixels_match(0, 64, 0, 1));
    return 0;
}

static int test_sleep_replayed_key(void) {
    CHECK(initialize_continuous_layer() == 0);
    fake_now_ms = 1000;
    report_key_state(true);
    fake_now_ms = 2000;
    struct zmk_position_state_changed replay = {.state = true, .timestamp = 1000};
    position_listener((const zmk_event_t *)&replay);
    CHECK(sleep_work.deadline == 62000);
    fake_now_ms = 3000;
    replay.timestamp = 999;
    position_listener((const zmk_event_t *)&replay);
    CHECK(sleep_work.deadline == 63000);
    fake_now_ms = 4000;
    replay.state = false;
    position_listener((const zmk_event_t *)&replay);
    CHECK(sleep_work.deadline == 63000);
    CHECK(run_until(63000) == 0);
    CHECK(feedback_sleeping());
    position_listener((const zmk_event_t *)&replay);
    CHECK(feedback_sleeping());
    replay.state = true;
    CHECK(position_listener((const zmk_event_t *)&replay) == ZMK_EV_EVENT_BUBBLE);
    CHECK(!feedback_sleeping());
    CHECK(sleep_work.deadline == 123000);
    CHECK(run_until(64000) == 0);
    CHECK(warning_state.battery_status == LF_WARNING_BATTERY_DONE);
    CHECK(!warning_rendered);

    zmk_led_feedback_set_enabled(0);
    CHECK(run_until(123000) == 0);
    CHECK(feedback_sleeping());
    position_listener((const zmk_event_t *)&replay);
    CHECK(!feedback_sleeping());
    CHECK(!atomic_get(&leds_enabled));
    CHECK(sleep_work.deadline == 183000);
    CHECK(pixels_match(0, 0, 0, 0));
    return 0;
}
#else
static int test_sleep_timeout_disabled(void) {
    CHECK(initialize_continuous_layer() == 0);
    CHECK(run_until(20 * 60 * 1000) == 0);
    CHECK(layer_continuous_enabled());
    CHECK(pixels_match(0, 64, 0, 1));
    return 0;
}
#endif

static int test_mapped_required_filter(void) {
    CHECK(led_feedback_init() == 0);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(64, 0, 0, 1));
    connect_slot(1);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    report_battery(0, 10);
    CHECK(run_until(0) == 0);
    CHECK(pixels_match(0, 0, 0, 0));
    zmk_led_feedback_show_battery(2);
    CHECK(run_until(500) == 0);
    CHECK(pixels_match(64, 0, 0, 1));
    report_battery(1, 10);
    CHECK(run_until(1000) == 0);
    CHECK(pixels_match(64, 0, 0, 4));
    CHECK(!battery_work.pending);
    return 0;
}

#ifdef LF_FAKE_THREADS
struct concurrent_callback {
    pthread_mutex_t lock;
    pthread_cond_t changed;
    bool started;
    bool finished;
    int action;
};

static void *run_concurrent_callback(void *arg) {
    struct concurrent_callback *callback = arg;
    pthread_mutex_lock(&callback->lock);
    callback->started = true;
    pthread_cond_signal(&callback->changed);
    pthread_mutex_unlock(&callback->lock);

    switch (callback->action) {
    case 0:
        disconnect_slot(1);
        break;
    case 1:
        report_battery(0, 10);
        break;
    case 2:
        layer_listener(NULL);
        break;
    case 3:
        report_key_state(true);
        break;
    case 4:
        zmk_led_feedback_change_brightness(1);
        break;
    }

    pthread_mutex_lock(&callback->lock);
    callback->finished = true;
    pthread_cond_signal(&callback->changed);
    pthread_mutex_unlock(&callback->lock);
    return NULL;
}

static int test_callbacks_serialize_with_display(void) {
    CHECK(initialize_continuous_layer() == 0);
    for (int action = 0; action < 5; action++) {
        struct concurrent_callback callback = {
            .lock = PTHREAD_MUTEX_INITIALIZER,
            .changed = PTHREAD_COND_INITIALIZER,
            .action = action,
        };
        pthread_t thread;
        CHECK(k_mutex_lock(&strip_lock, K_FOREVER) == 0);
        CHECK(pthread_create(&thread, NULL, run_concurrent_callback, &callback) == 0);
        CHECK(pthread_mutex_lock(&callback.lock) == 0);
        while (!callback.started) {
            CHECK(pthread_cond_wait(&callback.changed, &callback.lock) == 0);
        }
        struct timespec deadline;
        CHECK(clock_gettime(CLOCK_REALTIME, &deadline) == 0);
        deadline.tv_nsec += 100000000;
        if (deadline.tv_nsec >= 1000000000) {
            deadline.tv_sec++;
            deadline.tv_nsec -= 1000000000;
        }
        int result = 0;
        while (!callback.finished && result == 0) {
            result = pthread_cond_timedwait(&callback.changed, &callback.lock, &deadline);
        }
        bool blocked = !callback.finished && result == ETIMEDOUT;
        CHECK(pthread_mutex_unlock(&callback.lock) == 0);
        CHECK(k_mutex_unlock(&strip_lock) == 0);
        CHECK(pthread_join(thread, NULL) == 0);
        CHECK(blocked);
        CHECK(pthread_cond_destroy(&callback.changed) == 0);
        CHECK(pthread_mutex_destroy(&callback.lock) == 0);
    }
    CHECK(run_until(0) == 0);
    CHECK(!(warning_state.connected_slots & (1U << 1)));
    CHECK(warning_state.battery_levels[0] == 10);
    return 0;
}
#endif

struct runtime_case {
    const char *name;
    int (*run)(void);
};

int main(int argc, char **argv) {
#ifdef LF_FAKE_THREADS
    pthread_mutexattr_t attr;
    CHECK(pthread_mutexattr_init(&attr) == 0);
    CHECK(pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE) == 0);
    CHECK(pthread_mutex_init(&strip_lock.native, &attr) == 0);
    CHECK(pthread_mutexattr_destroy(&attr) == 0);
#endif
    static const struct runtime_case cases[] = {
        {"priority_and_restore", test_priority_and_restore},
        {"display_controls", test_display_controls},
        {"controls_during_battery_warning", test_controls_during_battery_warning},
        {"warning_brightness_and_suppressed_requests", test_warning_brightness_and_suppressed_requests},
        {"connection_dark_phase_and_layer_toggle", test_connection_dark_phase_and_layer_toggle},
        {"brightness_turns_on_connection_warning", test_brightness_turns_on_connection_warning},
        {"warning_cancels_layer_requests_and_preview", test_warning_cancels_layer_requests_and_preview},
        {"display_off_restarts_battery_clear_wait", test_display_off_restarts_battery_clear_wait},
        {"brightness_stops_at_bounds", test_brightness_stops_at_bounds},
        {"early_connection", test_early_connection},
        {"layer_before_warning_initialization", test_layer_before_warning_initialization},
        {"early_battery_and_disconnect_order", test_early_battery_and_disconnect_order},
        {"stale_layer_and_battery_callbacks", test_stale_layer_and_battery_callbacks},
        {"stale_battery_callback_after_restart", test_stale_battery_callback_after_restart},
        {"battery_only_feedback", test_battery_only_feedback},
        {"interrupted_battery_display", test_interrupted_battery_display},
        {"battery_request_releases_transient_layer", test_battery_request_releases_transient_layer},
        {"display_off_during_paused_warning", test_display_off_during_paused_warning},
        {"battery_only_required_filter", test_battery_only_required_filter},
        {"battery_restart", test_battery_restart},
        {"delayed_deadline", test_delayed_deadline},
        {"connection_phase_exact_deadline", test_connection_phase_exact_deadline},
        {"delayed_connection_render", test_delayed_connection_render},
        {"suppressed_connection_preserves_battery", test_suppressed_connection_preserves_battery},
        {"display_off_before_init", test_display_off_before_init},
        {"layer_hooks", test_layer_hooks},
#if CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES > 0
        {"sleep_inactivity_timeout", test_sleep_inactivity_timeout},
        {"sleep_waits_for_battery_warning", test_sleep_waits_for_battery_warning},
        {"sleep_deferred_reset", test_sleep_deferred_reset},
        {"sleep_deferred_replayed_key", test_sleep_deferred_replayed_key},
        {"sleep_deferred_display_off", test_sleep_deferred_display_off},
        {"sleep_waits_for_paused_battery", test_sleep_waits_for_paused_battery},
        {"sleep_paused_warning_keypress_cancels_deferral", test_sleep_paused_warning_keypress_cancels_deferral},
        {"sleep_after_battery_skips_connection_flash", test_sleep_after_battery_skips_connection_flash},
        {"sleep_at_battery_check_boundary", test_sleep_at_battery_check_boundary},
        {"sleep_display_off", test_sleep_display_off},
        {"sleep_cancels_battery_display", test_sleep_cancels_battery_display},
        {"sleep_cancels_layer_and_preview", test_sleep_cancels_layer_and_preview},
        {"sleep_during_connection_warning", test_sleep_during_connection_warning},
        {"sleep_tracks_events_without_waking", test_sleep_tracks_events_without_waking},
        {"sleep_reconnection_without_waking", test_sleep_reconnection_without_waking},
        {"sleep_replayed_key", test_sleep_replayed_key},
#else
        {"sleep_timeout_disabled", test_sleep_timeout_disabled},
#endif
        {"mapped_required_filter", test_mapped_required_filter},
#ifdef LF_FAKE_THREADS
        {"callbacks_serialize_with_display", test_callbacks_serialize_with_display},
#endif
    };
    if (argc != 2) {
        fprintf(stderr, "Expected one runtime test case name\n");
        return 2;
    }
    for (size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index++) {
        if (strcmp(argv[1], cases[index].name) == 0) {
            return cases[index].run();
        }
    }
    fprintf(stderr, "Unknown runtime test case: %s\n", argv[1]);
    return 2;
}