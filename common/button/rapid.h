#pragma once

#include <stdbool.h>
#include <stdint.h>

// Wire and flash format. Distances are percentages of the calibrated stroke.
typedef struct {
  uint8_t button;  // 1-based USB button, 0 disables output
  uint8_t ap;      // initial actuation depth
  uint8_t rp;      // release travel in rapid mode, absolute depth in fixed mode
  uint8_t repeat;  // re-actuation travel, 0 selects fixed mode
} TriggerConfig;

typedef struct {
  bool pressed;
  bool tracking;
  uint8_t extreme;
} TriggerState;

static inline uint8_t Trigger_Scale(uint16_t raw, uint16_t low, uint16_t high, bool inverted) {
  if (high <= low || high > 4095) return 0;
  if (raw < low) raw = low;
  if (raw > high) raw = high;
  unsigned depth = (raw - low) * 255u / (high - low);
  return inverted ? 255 - depth : depth;
}

static inline bool Trigger_Valid(TriggerConfig key, uint8_t buttons) {
  return key.button <= buttons && key.ap >= 1 && key.ap <= 100 &&
    key.rp <= 100 && key.repeat <= 100 &&
    (key.repeat ? key.rp >= 1 : key.rp < key.ap);
}

static inline uint8_t Trigger_Depth(uint8_t percent) {
  return (percent * 255 + 50) / 100;
}

static inline bool Trigger_Update(TriggerState *state, TriggerConfig key, uint8_t value) {
  if (!key.repeat) {
    state->pressed = state->pressed ? value > Trigger_Depth(key.rp)
                                    : value >= Trigger_Depth(key.ap);
    return state->pressed;
  }

  // Returning to the top cancels tracking, so noise cannot bypass the first AP.
  if (value < Trigger_Depth(1)) {
    *state = (TriggerState){0};
  } else if (!state->tracking) {
    if (value >= Trigger_Depth(key.ap))
      *state = (TriggerState){true, true, value};
  } else if (state->pressed) {
    if (value > state->extreme) state->extreme = value;
    if (state->extreme - value >= Trigger_Depth(key.rp)) {
      state->pressed = false;
      state->extreme = value;
    }
  } else {
    if (value < state->extreme) state->extreme = value;
    if (value - state->extreme >= Trigger_Depth(key.repeat) || value == 255) {
      state->pressed = true;
      state->extreme = value;
    }
  }
  return state->pressed;
}

static inline uint16_t Trigger_Map(const TriggerConfig *keys, unsigned count, uint16_t physical) {
  uint16_t buttons = 0;
  for (unsigned i = 0; i < count; ++i) {
    if ((physical & (1u << i)) && keys[i].button)
      buttons |= 1u << (keys[i].button - 1);
  }
  return buttons;
}
