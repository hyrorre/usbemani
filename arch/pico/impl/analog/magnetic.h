#pragma once

#define ANALOG_DRIVER_MAGNETIC

#include "settings.h"
#include "button/rapid.h"
#include "hardware/adc.h"

#ifdef RAPID_TRIGGER_ENABLED
void _impl_button_sample(unsigned i, uint8_t depth);
void _impl_button_reset(void);
#endif

typedef struct {
  _Atomic uint32_t sample; // sequence number (high half) and 12-bit ADC reading
  uint32_t consumed;
} _impl_magnetic_t;

extern _impl_magnetic_t _magnetic[ANALOG_CHANNELS_ACTIVE];

bool _impl_analog_takeSample(unsigned i);
void _impl_analog_setCalibration(int i, uint16_t up, uint16_t down);