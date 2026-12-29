#pragma once

#include "settings.h"
#include "flash.h"

#define TRIGGER_HEADER "M5R\x01"
#define TRIGGER_HEADER_SIZE 4
_Static_assert(sizeof(TriggerConfig) == 4, "Unexpected key record size");
_Static_assert(TRIGGER_HEADER_SIZE + sizeof(_settings.keys) + 1 <= sizeof(((USB_CommandResponse_t *)0)->data),
               "Key settings exceed one report");
_Static_assert(4 * BUTTONS_ACTIVE + TRIGGER_HEADER_SIZE <= sizeof(((USB_CommandRequest_t *)0)->data),
               "Calibration exceeds one report");

static inline bool Trigger_Get(CommandReport_t *command) {
  uint8_t *out = command->response.data;
  memcpy(out, TRIGGER_HEADER, TRIGGER_HEADER_SIZE);
  memcpy(out + TRIGGER_HEADER_SIZE, _settings.keys, sizeof(_settings.keys));
  out[TRIGGER_HEADER_SIZE + sizeof(_settings.keys)] = _settings.dirty;
  return true;
}

static inline bool Trigger_RequestValid(CommandReport_t *command) {
  return !memcmp(command->request.data, TRIGGER_HEADER, TRIGGER_HEADER_SIZE);
}

static inline bool Trigger_Set(CommandReport_t *command) {
  if (!Trigger_RequestValid(command)) return false;
  TriggerConfig keys[BUTTONS_ACTIVE];
  memcpy(keys, command->request.data + TRIGGER_HEADER_SIZE, sizeof(keys));
  for (unsigned i = 0; i < BUTTONS_ACTIVE; ++i)
    if (!Trigger_Valid(keys[i], USB_BUTTONS_ACTIVE)) return false;
  if (memcmp(_settings.keys, keys, sizeof(keys))) {
    memcpy(_settings.keys, keys, sizeof(keys));
    _settings.dirty = true;
    _impl_button_reset();
  }
  return Trigger_Get(command);
}

static inline bool Trigger_Save(CommandReport_t *command) {
  return Trigger_RequestValid(command) && Flash_Write() && Trigger_Get(command);
}

static inline bool Trigger_Monitor(CommandReport_t *command) {
  uint8_t *out = command->response.data;
  for (unsigned i = 0; i < BUTTONS_ACTIVE; ++i) {
    uint16_t raw = _magnetic[i].sample;
    out[3*i] = raw;
    out[3*i+1] = raw >> 8;
    out[3*i+2] = Analog_Get(i);
  }
  uint16_t mask = Button_GetAll();
  out[3*BUTTONS_ACTIVE] = mask;
  out[3*BUTTONS_ACTIVE+1] = mask >> 8;
  return true;
}

// Each pair is little-endian (released, fully pressed). Validate the entire
// batch before updating any channel, including sensors with reverse polarity.
static inline bool Trigger_Calibrate(CommandReport_t *command) {
  if (!Trigger_RequestValid(command)) return false;
  uint16_t pairs[BUTTONS_ACTIVE][2];
  memcpy(pairs, command->request.data + TRIGGER_HEADER_SIZE, sizeof(pairs));
  for (unsigned i = 0; i < BUTTONS_ACTIVE; ++i) {
    int span = (int)pairs[i][1] - pairs[i][0];
    if (pairs[i][0] > 4095 || pairs[i][1] > 4095 || (span > -32 && span < 32))
      return false;
  }
  for (unsigned i = 0; i < BUTTONS_ACTIVE; ++i)
    _impl_analog_setCalibration(i, pairs[i][0], pairs[i][1]);
  _impl_button_reset();
  return true;
}
