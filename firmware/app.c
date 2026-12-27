#include "app.h"

#include <string.h>

#include "board_config.h"
#include "storage.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "pico/bootrom.h"

static settings_t saved_settings;
static power_detector_t detector;
static mode_settings_t preview_settings;
static int preview_mode = -1;
static uint32_t pattern_started;
static power_state_t previous_state;
static bool bootsel_pending;
static uint32_t bootsel_requested;
static uint32_t last_render;
static uint16_t output_level;
static uint16_t transition_from;
static uint32_t transition_started;

static void start_transition(uint32_t now) {
    transition_from = output_level;
    transition_started = now;
}

void app_init(uint32_t now) {
    gpio_init(A_PWM_LED_GPIO);
    gpio_put(A_PWM_LED_GPIO, 0);
    gpio_set_dir(A_PWM_LED_GPIO, GPIO_OUT);
    gpio_set_function(A_PWM_LED_GPIO, GPIO_FUNC_PWM);
    uint slice = pwm_gpio_to_slice_num(A_PWM_LED_GPIO);
    pwm_set_wrap(slice, LED_PWM_MAX);
    pwm_set_gpio_level(A_PWM_LED_GPIO, 0);
    pwm_set_enabled(slice, true);

    gpio_init(E_POWERSTATE_GPIO);
    gpio_set_dir(E_POWERSTATE_GPIO, GPIO_IN);
    gpio_disable_pulls(E_POWERSTATE_GPIO);
    storage_init(&saved_settings);
    power_detector_init(&detector, !gpio_get(E_POWERSTATE_GPIO), now);
    previous_state = detector.state;
    preview_mode = -1;
    bootsel_pending = false;
    output_level = 0;
    start_transition(now);
    pattern_started = now;
    last_render = now - 5;
}

void app_tick(uint32_t now) {
    power_detector_update(&detector, !gpio_get(E_POWERSTATE_GPIO), now);
    if (detector.state != previous_state) {
        previous_state = detector.state;
        if (preview_mode < 0) {
            start_transition(now);
            pattern_started = now;
        }
    }

    if (now - last_render >= 5) {
        last_render = now;
        uint16_t level = 0;
        if (preview_mode >= 0) {
            uint32_t elapsed = now - pattern_started;
            bool preview_input = preview_mode == 0 || elapsed % 1000 < 500;
            level = pattern_level(&preview_settings, preview_input, elapsed);
        } else if (detector.state != POWER_OFF) {
            const mode_settings_t *mode = detector.state == POWER_ON ? &saved_settings.on : &saved_settings.standby;
            bool input = detector.state == POWER_ON || detector.input;
            level = pattern_level(mode, input, now - pattern_started);
        }
        uint32_t elapsed = now - transition_started;
        if (elapsed < MODE_TRANSITION_MS) {
            level = (uint16_t)(((uint32_t)transition_from * (MODE_TRANSITION_MS - elapsed) +
                                (uint32_t)level * elapsed + MODE_TRANSITION_MS / 2) / MODE_TRANSITION_MS);
        }
        output_level = level;
        pwm_set_gpio_level(A_PWM_LED_GPIO, output_level);
    }

    if (bootsel_pending && now - bootsel_requested >= 750) {
        reset_usb_boot(0, 0);
    }
}

const settings_t *app_settings(void) { return &saved_settings; }
const power_detector_t *app_detector(void) { return &detector; }
int app_preview_mode(void) { return preview_mode; }

void app_preview_start(int mode, const mode_settings_t *settings, uint32_t now) {
    if (preview_mode == mode && memcmp(&preview_settings, settings, sizeof(*settings)) == 0) return;
    bool restart = preview_mode != mode || preview_settings.pattern != settings->pattern;
    start_transition(now);
    preview_settings = *settings;
    preview_mode = mode;
    if (restart) pattern_started = now;
}

void app_preview_stop(uint32_t now) {
    if (preview_mode < 0) return;
    start_transition(now);
    preview_mode = -1;
    pattern_started = now;
}

bool app_save(const settings_t *settings, uint32_t now) {
    if (!storage_save(settings)) return false;
    const mode_settings_t *previous = detector.state == POWER_ON ? &saved_settings.on : &saved_settings.standby;
    const mode_settings_t *next = detector.state == POWER_ON ? &settings->on : &settings->standby;
    bool changed = detector.state != POWER_OFF && memcmp(previous, next, sizeof(*next)) != 0;
    bool restart = previous->pattern != next->pattern;
    saved_settings = *settings;
    if (preview_mode < 0 && changed) {
        start_transition(now);
        if (restart) pattern_started = now;
    }
    return true;
}

bool app_factory_reset(uint32_t now) {
    settings_t defaults = settings_defaults();
    if (!app_save(&defaults, now)) return false;
    app_preview_stop(now);
    return true;
}

void app_schedule_bootsel(uint32_t now) {
    bootsel_pending = true;
    bootsel_requested = now;
}
