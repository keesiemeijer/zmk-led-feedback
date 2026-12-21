#include "warning_state.h"

#include <string.h>

#define LF_WARNING_RED 0xFF0000
#define LF_WARNING_YELLOW 0xFFFF00
#define LF_WARNING_BATTERY_PAUSE_MS 1000

static bool slot_required(const struct lf_warning_state *state, uint8_t slot) {
    int required = state->config.required_count < 0 ? state->config.peripheral_count
                                                    : state->config.required_count;
    uint8_t number = state->config.device_numbers[slot];
    return number > 0 && number <= required;
}

static bool valid_config(const struct lf_warning_config *config) {
    if (!config || config->peripheral_count > LF_WARNING_MAX_PERIPHERALS ||
        config->required_count < -1 || config->required_count > config->peripheral_count ||
        !config->strip_length || config->blink_interval_ms < 100 ||
        config->blink_interval_ms > 1000 || config->battery_blinks < 1 ||
        config->battery_blinks > 10 || config->battery_threshold == 1 ||
        config->battery_threshold > 100) {
        return false;
    }

    uint32_t numbers = 0;
    for (uint8_t slot = 0; slot < config->peripheral_count; slot++) {
        uint8_t number = config->device_numbers[slot];
        if (!number || number > config->peripheral_count) {
            return false;
        }
        uint32_t bit = UINT32_C(1) << (number - 1);
        if (numbers & bit) {
            return false;
        }
        numbers |= bit;
    }
    return true;
}

static uint32_t missing_slots(const struct lf_warning_state *state) {
    uint32_t missing = 0;
    for (uint8_t slot = 0; slot < state->config.peripheral_count; slot++) {
        uint32_t bit = UINT32_C(1) << slot;
        if (slot_required(state, slot) && !(state->connected_slots & bit)) {
            missing |= bit;
        }
    }
    return missing;
}

static bool connection_needed(const struct lf_warning_state *state) {
    return state->config.connection_enabled && missing_slots(state);
}

static struct lf_warning_output connection_output(const struct lf_warning_state *state,
                                                  bool red) {
    struct lf_warning_output output = {.type = LF_WARNING_OUTPUT_CONNECTION};
    if (!red) {
        return output;
    }

    uint32_t missing = missing_slots(state);
    uint8_t highest_number = 0;
    for (uint8_t slot = 0; slot < state->config.peripheral_count; slot++) {
        if ((missing & (UINT32_C(1) << slot)) &&
            state->config.device_numbers[slot] > highest_number) {
            highest_number = state->config.device_numbers[slot];
        }
    }
    output.led_count = state->config.strip_length < state->config.peripheral_count
                           ? state->config.strip_length
                           : highest_number;
    output.color = LF_WARNING_RED;
    return output;
}

static void reconcile(struct lf_warning_state *state, uint64_t now_ms) {
    bool missing = connection_needed(state);
    if (!state->display_enabled || missing) {
        state->clear_deadline_ms = LF_WARNING_NO_DEADLINE;
        state->clear_ready = false;
    } else if (state->battery_status == LF_WARNING_BATTERY_PENDING &&
               !state->clear_ready && state->clear_deadline_ms == LF_WARNING_NO_DEADLINE) {
        state->clear_deadline_ms = now_ms + LF_WARNING_CONNECTION_CLEAR_MS;
    }

    if (!state->display_enabled || !missing || state->layer_active ||
        state->battery_status == LF_WARNING_BATTERY_ACTIVE) {
        if (state->connection_active) {
            state->phase_deadline_ms = LF_WARNING_NO_DEADLINE;
        }
        state->connection_active = false;
        state->connection_pending = false;
    } else if (!state->connection_active) {
        state->connection_pending = true;
    }
}

static void advance_phase(struct lf_warning_state *state, uint64_t now_ms) {
    if (now_ms < state->phase_deadline_ms || state->layer_active) {
        return;
    }

    state->phase_deadline_ms = LF_WARNING_NO_DEADLINE;
    if (state->connection_active) {
        if (state->connection_red) {
            state->connection_red = false;
            state->phase_deadline_ms = now_ms + state->config.blink_interval_ms;
        } else {
            state->connection_pending = true;
        }
    } else if (state->battery_status == LF_WARNING_BATTERY_ACTIVE) {
        if (state->battery_phase == LF_WARNING_BATTERY_RED) {
            state->battery_phase = LF_WARNING_BATTERY_YELLOW;
        } else if (state->battery_phase == LF_WARNING_BATTERY_YELLOW) {
            state->battery_blinks_completed++;
            if (state->battery_blinks_completed >= state->config.battery_blinks) {
                state->battery_status = LF_WARNING_BATTERY_DONE;
                reconcile(state, now_ms);
                return;
            }
            state->battery_phase = LF_WARNING_BATTERY_PAUSE;
        } else {
            state->battery_phase = LF_WARNING_BATTERY_RED;
        }
        state->battery_phase_pending = true;
    }
}

bool lf_warning_init(struct lf_warning_state *state, const struct lf_warning_config *config,
                     uint64_t now_ms) {
    memset(state, 0, sizeof(*state));
    state->phase_deadline_ms = LF_WARNING_NO_DEADLINE;
    state->clear_deadline_ms = LF_WARNING_NO_DEADLINE;
    state->sleep_deadline_ms = LF_WARNING_NO_DEADLINE;
    if (!valid_config(config)) {
        return false;
    }

    state->config = *config;
    state->display_enabled = true;
    state->battery_status = config->battery_threshold ? LF_WARNING_BATTERY_PENDING
                                                       : LF_WARNING_BATTERY_DONE;
    reconcile(state, now_ms);
    return true;
}

void lf_warning_advance(struct lf_warning_state *state, uint64_t now_ms) {
    advance_phase(state, now_ms);
    if (state->clear_deadline_ms != LF_WARNING_NO_DEADLINE &&
        now_ms >= state->clear_deadline_ms) {
        state->clear_deadline_ms = LF_WARNING_NO_DEADLINE;
        state->clear_ready = true;
    }
    if (!state->display_enabled || state->layer_active || !state->clear_ready ||
        state->battery_status != LF_WARNING_BATTERY_PENDING ||
        now_ms >= state->sleep_deadline_ms) {
        return;
    }

    state->clear_ready = false;
    state->battery_status = LF_WARNING_BATTERY_DONE;
    for (uint8_t slot = 0; slot < state->config.peripheral_count; slot++) {
        uint8_t level = state->battery_levels[slot];
        if (slot_required(state, slot) && level > 0 && level < state->config.battery_threshold) {
            state->battery_status = LF_WARNING_BATTERY_ACTIVE;
            state->battery_phase = LF_WARNING_BATTERY_RED;
            state->battery_blinks_completed = 0;
            state->battery_phase_pending = true;
            break;
        }
    }
    reconcile(state, now_ms);
}

bool lf_warning_render_connection_phase(struct lf_warning_state *state, uint64_t phase_start_ms) {
    lf_warning_advance(state, phase_start_ms);
    if (!state->display_enabled || state->layer_active || !connection_needed(state) ||
        state->battery_status == LF_WARNING_BATTERY_ACTIVE ||
        phase_start_ms >= state->sleep_deadline_ms ||
        !state->connection_pending) {
        return false;
    }

    state->connection_pending = false;
    state->connection_active = true;
    state->connection_red = true;
    state->phase_deadline_ms = phase_start_ms + state->config.blink_interval_ms;
    return true;
}

void lf_warning_render_battery_phase(struct lf_warning_state *state, uint64_t phase_start_ms) {
    if (!state->display_enabled || state->layer_active ||
        state->battery_status != LF_WARNING_BATTERY_ACTIVE || !state->battery_phase_pending) {
        return;
    }
    state->battery_phase_pending = false;
    state->phase_deadline_ms =
        phase_start_ms + (state->battery_phase == LF_WARNING_BATTERY_PAUSE
                              ? LF_WARNING_BATTERY_PAUSE_MS
                              : state->config.blink_interval_ms);
}

void lf_warning_connection_event(struct lf_warning_state *state, uint64_t now_ms, uint8_t slot,
                                 bool connected) {
    if (slot >= state->config.peripheral_count || slot >= LF_WARNING_MAX_PERIPHERALS) {
        return;
    }
    uint32_t bit = UINT32_C(1) << slot;
    if (connected) {
        state->connected_slots |= bit;
    } else {
        state->connected_slots &= ~bit;
        state->battery_levels[slot] = 0;
    }
    reconcile(state, now_ms);
}

void lf_warning_battery_event(struct lf_warning_state *state, uint64_t now_ms, uint8_t slot,
                              uint8_t level) {
    if (slot >= state->config.peripheral_count || slot >= LF_WARNING_MAX_PERIPHERALS) {
        return;
    }
    state->battery_levels[slot] = level;
    (void)now_ms;
}

void lf_warning_set_display(struct lf_warning_state *state, uint64_t now_ms, bool enabled) {
    if (state->display_enabled == enabled) {
        return;
    }
    state->display_enabled = enabled;
    if (!enabled) {
        if (state->battery_status == LF_WARNING_BATTERY_ACTIVE) {
            state->battery_status = LF_WARNING_BATTERY_DONE;
        }
        state->battery_phase_pending = false;
        state->phase_deadline_ms = LF_WARNING_NO_DEADLINE;
    }
    reconcile(state, now_ms);
}

void lf_warning_set_layer(struct lf_warning_state *state, uint64_t now_ms, bool active) {
    if (state->layer_active == active) {
        return;
    }
    if (active) {
        advance_phase(state, now_ms);
        state->layer_active = true;
        if (state->battery_status == LF_WARNING_BATTERY_ACTIVE) {
            state->battery_phase_pending = true;
            state->phase_deadline_ms = LF_WARNING_NO_DEADLINE;
        }
    } else {
        state->layer_active = false;
    }
    reconcile(state, now_ms);
    lf_warning_advance(state, now_ms);
}

void lf_warning_set_sleep_deadline(struct lf_warning_state *state, uint64_t deadline_ms) {
    state->sleep_deadline_ms = deadline_ms;
}

uint64_t lf_warning_next_deadline(const struct lf_warning_state *state) {
    return state->clear_deadline_ms < state->phase_deadline_ms ? state->clear_deadline_ms
                                                              : state->phase_deadline_ms;
}

bool lf_warning_is_active(const struct lf_warning_state *state) {
    return state->display_enabled &&
           (connection_needed(state) || state->battery_status == LF_WARNING_BATTERY_ACTIVE);
}

struct lf_warning_output lf_warning_get_connection_candidate(const struct lf_warning_state *state) {
    struct lf_warning_output output = {0};
    if (state->display_enabled && !state->layer_active && connection_needed(state) &&
        state->battery_status != LF_WARNING_BATTERY_ACTIVE &&
        state->connection_pending) {
        return connection_output(state, true);
    }
    return output;
}

struct lf_warning_output lf_warning_get_output(const struct lf_warning_state *state) {
    struct lf_warning_output output = {0};
    if (!state->display_enabled || state->layer_active) {
        return output;
    }

    if (state->battery_status == LF_WARNING_BATTERY_ACTIVE) {
        output.type = LF_WARNING_OUTPUT_BATTERY;
        if (state->battery_phase != LF_WARNING_BATTERY_PAUSE) {
            output.led_count = state->config.strip_length < 4 ? state->config.strip_length : 4;
            output.color = state->battery_phase == LF_WARNING_BATTERY_RED ? LF_WARNING_RED
                                                                          : LF_WARNING_YELLOW;
        }
    } else if (state->connection_active) {
        return connection_output(state, state->connection_red);
    }
    return output;
}
