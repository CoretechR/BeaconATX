#ifndef BEACON_APP_H
#define BEACON_APP_H

#include "controller.h"

void app_init(uint32_t now);
void app_tick(uint32_t now);
const settings_t *app_settings(void);
const power_detector_t *app_detector(void);
int app_preview_mode(void);
void app_preview_start(int mode, const mode_settings_t *settings, uint32_t now);
void app_preview_stop(uint32_t now);
bool app_save(const settings_t *settings, uint32_t now);
bool app_factory_reset(uint32_t now);
void app_schedule_bootsel(uint32_t now);

#endif
