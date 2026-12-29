#include <string.h>
#include "config.h"
#include "settings.h"

#include "hardware/sync.h"
#include "hardware/flash.h"
#include "hardware/watchdog.h"

static inline uint8_t* _impl_flash_addr(void) {
  return (uint8_t*) (XIP_BASE + FLASH_TARGET_OFFSET);
}

#ifdef RAPID_TRIGGER_ENABLED
#include "pico/flash.h"
#include <stddef.h>

_Static_assert(sizeof(Settings_t) <= FLASH_PAGE_SIZE, "Settings must fit in one flash page");

static uint16_t settings_checksum(const Settings_t *settings) {
  const uint8_t *bytes = (const uint8_t *)settings;
  uint16_t crc = 0xffff;
  for (size_t i = 0; i < offsetof(Settings_t, checksum); ++i) {
    crc ^= bytes[i];
    for (unsigned bit = 0; bit < 8; ++bit)
      crc = (crc >> 1) ^ ((crc & 1) ? 0xa001 : 0);
  }
  return crc;
}

void _impl_flash_init(void) {
  Settings_Init();
}

bool _impl_flash_read(void) {
  const Settings_t *src = (const Settings_t *)_impl_flash_addr();
  if (src->magic != SETTINGS_MAGIC) return false;
  // The old writer zero-filled the remainder of the sector.
  if (src->version == 0 && src->checksum == 0) {
    _settings.analog = src->analog;
    return true;
  }
  if (src->version != _settings.version || settings_checksum(src) != src->checksum)
    return false;
  for (unsigned i = 0; i < BUTTONS_ACTIVE; ++i)
    if (!Trigger_Valid(src->keys[i], USB_BUTTONS_ACTIVE)) return false;
  memcpy(&_settings, src, sizeof(_settings));
  return true;
}

static void program_settings(void *page) {
  flash_range_erase(FLASH_TARGET_OFFSET, FLASH_SECTOR_SIZE);
  flash_range_program(FLASH_TARGET_OFFSET, page, FLASH_PAGE_SIZE);
}

bool _impl_flash_write(void) {
  static uint8_t page[FLASH_PAGE_SIZE];
  _settings.dirty = false;
  _settings.checksum = settings_checksum(&_settings);
  if (!memcmp(_impl_flash_addr(), &_settings, sizeof(_settings))) return true;
  memcpy(page, &_settings, sizeof(_settings));
  if (flash_safe_execute(program_settings, page, 500) != PICO_OK ||
      memcmp(_impl_flash_addr(), page, sizeof(page))) {
    _settings.dirty = true;
    return false;
  }
  return true;
}
#else
void _impl_flash_init(void) {
  //
  // Check if the settings structure is already populated. Values are persisted
  // to flash by calling the 'commit' USB command, which sets the dirty flag and
  // reboots the device.
  //
  // This is mostly done because I'm not sure how to write to flash while the
  // controller is actively running without breaking things. It's easier to do
  // it now while nothing is running yet.
  //
  // If this is a regular boot, just copy the default settings instead.
  //
  if (!watchdog_caused_reboot()) {
    return;
  }

  // Prepare to copy settings from RAM to flash.
  _settings.dirty = false;

  uint8_t buffer[FLASH_SECTOR_SIZE] = {0};
  memcpy(buffer, &_settings, sizeof(Settings_t));

  const uint32_t interrupts = save_and_disable_interrupts();

  flash_range_erase(FLASH_TARGET_OFFSET, FLASH_SECTOR_SIZE);
  flash_range_program(FLASH_TARGET_OFFSET, buffer, FLASH_SECTOR_SIZE);

  restore_interrupts(interrupts);
}

bool _impl_flash_read(void) {
  //
  // If the current settings aren't valid, initialize defaults.
  //
  if (_settings.magic != SETTINGS_MAGIC) {
    Settings_Init();
  }

  //
  // Ensure the existing data in flash is valid before copying.
  //
  const Settings_t* src = (Settings_t*) _impl_flash_addr();

  if (src->magic != SETTINGS_MAGIC) {
    return false;
  }

  memcpy(&_settings, src, sizeof(Settings_t));

  return true;
}

bool _impl_flash_write(void) {
  //
  // Set the dirty flag and reboot.
  //
  _settings.dirty = true;

  watchdog_reboot(0, 0, 0);

  return true;
}
#endif
