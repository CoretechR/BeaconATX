#include "storage.h"

#include <stddef.h>
#include <string.h>

#include "hardware/address_mapped.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"

#define SETTINGS_MAGIC 0x42545831u
#define SETTINGS_VERSION 1u
#define SETTINGS_OFFSET (PICO_FLASH_SIZE_BYTES - 2u * FLASH_SECTOR_SIZE)

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t sequence;
    settings_t settings;
    uint8_t reserved[2];
    uint32_t checksum;
} settings_record_t;

_Static_assert(sizeof(settings_record_t) <= FLASH_PAGE_SIZE, "Settings must fit in one flash page");
_Static_assert(sizeof(settings_t) == 6, "Unexpected settings layout");

extern char __flash_binary_end[];
static int active_slot = -1;
static uint32_t active_sequence;
static settings_t active_settings;
static bool recovered;

static uint32_t checksum(const uint8_t *data, size_t length) {
    uint32_t crc = 0xffffffffu;
    while (length--) {
        crc ^= *data++;
        for (int i = 0; i < 8; i++) {
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static bool read_record(int slot, settings_record_t *record) {
    const uint8_t *address = (const uint8_t *)(XIP_BASE + SETTINGS_OFFSET + slot * FLASH_SECTOR_SIZE);
    memcpy(record, address, sizeof(*record));
    return record->magic == SETTINGS_MAGIC && record->version == SETTINGS_VERSION &&
           record->checksum == checksum((const uint8_t *)record, offsetof(settings_record_t, checksum)) &&
           settings_valid(&record->settings);
}

static bool record_blank(const settings_record_t *record) {
    const uint8_t *bytes = (const uint8_t *)record;
    for (size_t i = 0; i < sizeof(*record); i++) {
        if (bytes[i] != 0xff) return false;
    }
    return true;
}

static bool sector_blank(int slot) {
    const uint8_t *address = (const uint8_t *)(XIP_BASE + SETTINGS_OFFSET + slot * FLASH_SECTOR_SIZE);
    for (size_t i = 0; i < FLASH_SECTOR_SIZE; i++) {
        if (address[i] != 0xff) return false;
    }
    return true;
}

void storage_init(settings_t *settings) {
    if ((uintptr_t)__flash_binary_end > XIP_BASE + SETTINGS_OFFSET) {
        panic("Firmware overlaps settings flash");
    }

    active_slot = -1;
    active_sequence = 0;
    settings_record_t first, second;
    bool first_valid = read_record(0, &first);
    bool second_valid = read_record(1, &second);
    recovered = (!first_valid && !record_blank(&first)) || (!second_valid && !record_blank(&second));
    if (first_valid || second_valid) {
        active_slot = second_valid && (!first_valid || (int32_t)(second.sequence - first.sequence) > 0) ? 1 : 0;
        const settings_record_t *record = active_slot == 0 ? &first : &second;
        active_settings = record->settings;
        active_sequence = record->sequence;
    } else {
        active_settings = settings_defaults();
    }
    *settings = active_settings;
}

bool storage_save(const settings_t *settings) {
    if (!settings_valid(settings)) return false;
    if (active_slot >= 0 && !recovered && memcmp(settings, &active_settings, sizeof(*settings)) == 0) return true;

    int slot = active_slot == 0 ? 1 : 0;
    if (active_slot < 0 && recovered) {
        // With no valid record to preserve, clear the other invalid slot before writing.
        settings_record_t other;
        if (!read_record(1 - slot, &other) && !record_blank(&other)) {
            uint32_t interrupts = save_and_disable_interrupts();
            flash_range_erase(SETTINGS_OFFSET + (1 - slot) * FLASH_SECTOR_SIZE, FLASH_SECTOR_SIZE);
            restore_interrupts(interrupts);
            if (!sector_blank(1 - slot)) return false;
        }
    }

    settings_record_t record = {
        .magic = SETTINGS_MAGIC,
        .version = SETTINGS_VERSION,
        .sequence = active_sequence + 1,
        .settings = *settings,
        .reserved = {0, 0},
    };
    record.checksum = checksum((const uint8_t *)&record, offsetof(settings_record_t, checksum));
    uint8_t page[FLASH_PAGE_SIZE];
    memset(page, 0xff, sizeof(page));
    memcpy(page, &record, sizeof(record));

    uint32_t offset = SETTINGS_OFFSET + slot * FLASH_SECTOR_SIZE;
    uint32_t interrupts = save_and_disable_interrupts();
    flash_range_erase(offset, FLASH_SECTOR_SIZE);
    flash_range_program(offset, page, sizeof(page));
    restore_interrupts(interrupts);

    settings_record_t verified;
    if (!read_record(slot, &verified) || memcmp(&record, &verified, sizeof(record)) != 0) return false;
    active_slot = slot;
    active_sequence = record.sequence;
    active_settings = record.settings;
    settings_record_t other;
    bool other_valid = read_record(1 - slot, &other);
    recovered = !other_valid && !record_blank(&other);
    return true;
}

bool storage_recovered(void) { return recovered; }
