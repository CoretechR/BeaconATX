#include "controller.h"

#include <math.h>
#include <stddef.h>

settings_t settings_defaults(void) {
    const settings_t defaults = {
        .on = {PATTERN_PASSTHROUGH, 100, 1},
        .standby = {PATTERN_PASSTHROUGH, 100, 1},
    };
    return defaults;
}

static bool mode_valid(const mode_settings_t *mode) {
    return mode->pattern < PATTERN_COUNT && mode->brightness <= 100 && mode->solid_on <= 1;
}

bool settings_valid(const settings_t *settings) {
    return settings != NULL && mode_valid(&settings->on) && mode_valid(&settings->standby);
}

void power_detector_init(power_detector_t *detector, bool input, uint32_t now) {
    *detector = (power_detector_t){
        .state = input ? POWER_ON : POWER_OFF,
        .input = input,
        .candidate = input,
        .candidate_since = now,
        .last_edge = now,
    };
}

void power_detector_update(power_detector_t *detector, bool input, uint32_t now) {
    if (input != detector->candidate) {
        detector->candidate = input;
        detector->candidate_since = now;
    }

    if (detector->candidate != detector->input &&
        now - detector->candidate_since >= INPUT_DEBOUNCE_MS) {
        detector->input = detector->candidate;
        uint32_t phase = now - detector->last_edge;
        if (detector->seen_edge && phase >= BLINK_MIN_PHASE_MS && phase <= BLINK_MAX_PHASE_MS) {
            if (detector->valid_phases < 2) detector->valid_phases++;
            if (detector->valid_phases >= 2) detector->state = POWER_STANDBY;
        } else {
            detector->valid_phases = 0;
        }
        detector->seen_edge = true;
        detector->last_edge = now;
    }

    if (detector->candidate == detector->input &&
        now - detector->last_edge > BLINK_MAX_PHASE_MS) {
        detector->state = detector->input ? POWER_ON : POWER_OFF;
        detector->valid_phases = 0;
        detector->seen_edge = false;
    }
}

static float candle_point(uint32_t index) {
    uint32_t value = index ^ 0x68bc21ebu;
    value = (value ^ (value >> 16)) * 0x7feb352du;
    value = (value ^ (value >> 15)) * 0x846ca68bu;
    value ^= value >> 16;
    return (float)(value & 0xffffu) / 65535.0f;
}

uint16_t pattern_level(const mode_settings_t *mode, bool input, uint32_t elapsed_ms) {
    float level;
    switch (mode->pattern) {
        case PATTERN_PASSTHROUGH:
            level = input ? 1.0f : 0.0f;
            break;
        case PATTERN_SOLID:
            level = mode->solid_on ? 1.0f : 0.0f;
            break;
        case PATTERN_BREATHING: {
            float phase = (float)(elapsed_ms % BREATHING_PERIOD_MS) / BREATHING_PERIOD_MS;
            float smooth = 0.5f - 0.5f * cosf(6.28318530718f * phase);
            level = smooth * smooth;
            break;
        }
        case PATTERN_TRIANGLE: {
            float phase = (float)(elapsed_ms % TRIANGLE_PERIOD_MS) / TRIANGLE_PERIOD_MS;
            level = phase < 0.5f ? 2.0f * phase : 2.0f * (1.0f - phase);
            break;
        }
        case PATTERN_HEARTBEAT: {
            uint32_t phase = elapsed_ms % HEARTBEAT_PERIOD_MS;
            if (phase < 300) {
                level = 0.5f - 0.5f * cosf(6.28318530718f * (float)phase / 300.0f);
            } else if (phase >= 400 && phase < 660) {
                level = 0.65f * (0.5f - 0.5f * cosf(6.28318530718f * (float)(phase - 400) / 260.0f));
            } else {
                level = 0.0f;
            }
            break;
        }
        case PATTERN_CANDLE: {
            uint32_t index = elapsed_ms / CANDLE_INTERVAL_MS;
            float phase = (float)(elapsed_ms % CANDLE_INTERVAL_MS) / CANDLE_INTERVAL_MS;
            float blend = phase * phase * (3.0f - 2.0f * phase);
            float first = candle_point(index);
            float second = candle_point(index + 1);
            level = 0.15f + 0.8f * (first + (second - first) * blend);
            break;
        }
        case PATTERN_SONAR: {
            uint32_t phase = elapsed_ms % SONAR_PERIOD_MS;
            if (phase < 100) {
                level = (float)phase / 100.0f;
            } else if (phase < 200) {
                level = 1.0f;
            } else {
                float t = (float)(phase - 200) / (SONAR_PERIOD_MS - 200);
                level = (expf(-4.0f * t) - expf(-4.0f)) / (1.0f - expf(-4.0f));
            }
            break;
        }
        default:
            return 0;
    }
    return (uint16_t)(level * ((float)mode->brightness / 100.0f) * LED_PWM_MAX + 0.5f);
}
