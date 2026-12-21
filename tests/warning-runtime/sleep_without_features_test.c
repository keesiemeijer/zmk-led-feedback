#include <stdio.h>
#include <string.h>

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

int main(void) {
    CHECK(sleep_init() == 0);
    CHECK(sleep_work.pending && sleep_work.deadline == 60000);
    fake_pixels[0] = (struct led_rgb){64, 0, 0};
    fake_now_ms = 60000;
    sleep_work.pending = false;
    sleep_timeout_handler(NULL);
    CHECK(feedback_sleeping());
    CHECK(memcmp(fake_pixels, (struct led_rgb[4]){{0}}, sizeof(fake_pixels)) == 0);

    struct zmk_position_state_changed event = {.state = false, .timestamp = fake_now_ms};
    position_listener((const zmk_event_t *)&event);
    CHECK(feedback_sleeping());
    event.state = true;
    position_listener((const zmk_event_t *)&event);
    CHECK(!feedback_sleeping());
    CHECK(sleep_work.deadline == 120000);

    zmk_led_feedback_set_enabled(0);
    fake_now_ms = 120000;
    sleep_work.pending = false;
    sleep_timeout_handler(NULL);
    CHECK(feedback_sleeping());
    event.timestamp = fake_now_ms;
    position_listener((const zmk_event_t *)&event);
    CHECK(!feedback_sleeping());
    CHECK(!atomic_get(&leds_enabled));
    return 0;
}
