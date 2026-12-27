#ifndef BEACON_CONTROLLER_H
#define BEACON_CONTROLLER_H

#include <stdbool.h>
#include <stdint.h>

enum {
    INPUT_DEBOUNCE_MS = 20,
    BLINK_MIN_PHASE_MS = 40,
    BLINK_MAX_PHASE_MS = 2000,
    BREATHING_PERIOD_MS = 5000,
    TRIANGLE_PERIOD_MS = 2000,
    HEARTBEAT_PERIOD_MS = 3000,
    CANDLE_INTERVAL_MS = 120,
    SONAR_PERIOD_MS = 3000,
    MODE_TRANSITION_MS = 250,
    LED_PWM_MAX = 4095
};

typedef enum {
    POWER_OFF,
    POWER_ON,
    POWER_STANDBY
} power_state_t;

typedef enum {
    PATTERN_PASSTHROUGH,
    PATTERN_SOLID,
    PATTERN_BREATHING,
    PATTERN_TRIANGLE,
    PATTERN_HEARTBEAT,
    PATTERN_CANDLE,
    PATTERN_SONAR,
    PATTERN_COUNT
} pattern_t;

typedef struct {
    uint8_t pattern;
    uint8_t brightness;
    uint8_t solid_on;
} mode_settings_t;

typedef struct {
    mode_settings_t on;
    mode_settings_t standby;
} settings_t;

typedef struct {
    power_state_t state;
    bool input;
    bool candidate;
    bool seen_edge;
    uint8_t valid_phases;
    uint32_t candidate_since;
    uint32_t last_edge;
} power_detector_t;

settings_t settings_defaults(void);
bool settings_valid(const settings_t *settings);
void power_detector_init(power_detector_t *detector, bool input, uint32_t now);
void power_detector_update(power_detector_t *detector, bool input, uint32_t now);
uint16_t pattern_level(const mode_settings_t *mode, bool input, uint32_t elapsed_ms);

#endif
