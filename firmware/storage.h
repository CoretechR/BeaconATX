#ifndef BEACON_STORAGE_H
#define BEACON_STORAGE_H

#include "controller.h"

void storage_init(settings_t *settings);
bool storage_save(const settings_t *settings);
bool storage_recovered(void);

#endif
