#ifdef RAPID_TRIGGER_ENABLED
_Static_assert(BUTTONS_ACTIVE == ANALOG_CHANNELS_ACTIVE, "One sensor per key");
static TriggerState triggers[BUTTONS_ACTIVE];

void _impl_button_reset(void) {
  memset(triggers, 0, sizeof(triggers));
  _buttons.mask = 0;
  for (unsigned i = 0; i < BUTTONS_ACTIVE; ++i)
    _buttons.debounce[i] = 0xff;
}

void _impl_button_init(void) {
  _impl_button_reset();
}

// Called on the main core for each fresh filtered sample, without a debounce timer.
void _impl_button_sample(unsigned i, uint8_t depth) {
  bool pressed = Trigger_Update(&triggers[i], _settings.keys[i], depth);
  // Boot shortcuts use a stable physical threshold, independent of the user's AP.
  _buttons.debounce[i] = depth >= 128 ? 0 : 0xff; // Button_GetRaw is active low
  if (pressed) _buttons.mask |= 1u << i;
  else _buttons.mask &= ~(1u << i);
}
#else
repeating_timer_t _button_timer;

static bool down[BUTTONS_ACTIVE] = { false };

void _impl_button_poll(void) {
  for (int i = 0; i < BUTTONS_ACTIVE; i++) {
    // Get the filtered analog value for this button.
    const uint8_t value = Analog_Get(i);
    // Determine if the button is pressed.
    if (down[i] && value > BUTTON_UP_THRESHOLD) {
      down[i] = false;
    } else if (!down[i] && value < BUTTON_DOWN_THRESHOLD) {
      down[i] = true;
    }
    // Update the debounce state
    _buttons.debounce[i] <<= 1; if (down[i]) _buttons.debounce[i] |= 1;
    // If we have 7 consecutive lows, the button is pressed
    if (_buttons.debounce[i] == 0x80) { _buttons.mask |=  (1 << i); continue; }
    // If we have 7 consecutive highs, the button has been released
    if (_buttons.debounce[i] == 0x7F) { _buttons.mask &= ~(1 << i); continue; }
  }
}

bool _impl_button_interrupt(repeating_timer_t *rt) {
  _impl_button_poll();
  return true;
}

void _impl_button_init(void) {
#if BUTTONS_ACTIVE > 0
  static const uint   poll = 1000000 / 1000;

  for (int i = 0; i < BUTTONS_ACTIVE; i++) {
    // Start with an empty debounce register
    _buttons.debounce[i] = 0x55;
  }

  alarm_pool_add_repeating_timer_us(
    _impl_arch_alarmPool(),
    poll,
    _impl_button_interrupt,
    NULL,
    &_button_timer
  );
#endif
}
#endif
