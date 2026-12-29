// Run the real trigger, command and flash code against in-memory peripherals.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#define RAPID_TRIGGER_ENABLED
#define ANALOG_DRIVER_MAGNETIC
#define BUTTONS_ACTIVE 11
#define ANALOG_CHANNELS_ACTIVE 11
#define USB_BUTTONS_ACTIVE 13
#define USB_CMD_REPORT_SIZE 64
#include "settings.h"
#include "button/defs.h"
#include "analog/defs.h"

Settings_t _settings;
static _button_t _buttons;
static volatile _analog_t _analogs[11];
static volatile _analog_digital_t _analogs_digital;
#include "arch/pico/impl/analog/magnetic.h"
#include "arch/pico/impl/button/magnetic.c"
#include "common/button.h"
void _impl_analog_init(void);
#include "common/analog.h"

#define FLASH_TARGET_OFFSET 0
#define FLASH_PAGE_SIZE 256
#define FLASH_SECTOR_SIZE 4096
#define XIP_BASE storage
#define PICO_OK 0
static uint8_t storage[FLASH_SECTOR_SIZE];
static int writes;
static bool fail_write;
static int flash_safe_execute(void (*fn)(void *), void *page, int timeout) {
  if (fail_write) return -1;
  fn(page);
  return 0;
}
static void flash_range_erase(unsigned offset, unsigned length) {
  memset(storage+offset, 255, length);
  ++writes;
}
static void flash_range_program(unsigned offset, void *data, unsigned length) {
  memcpy(storage+offset,data,length);
}
#include "arch/pico/impl/flash.c"
#include "common/flash.h"

// The ADC FIFO supplies one synthetic conversion at a time.
typedef int alarm_id_t;
static struct { unsigned cs; } adc, *adc_hw = &adc;
static uint16_t fifo;
#define adc_fifo_get() fifo
#define hw_set_bits(ptr,mask) ((void)adc_hw)
#define gpio_put_masked(...) ((void)0)
#define alarm_pool_add_alarm_in_us(...) ((void)0)
#define adc_irq_set_enabled(...) ((void)0)
#define irq_set_exclusive_handler(...) ((void)0)
#define irq_set_enabled(...) ((void)0)
#define adc_init() ((void)0)
#define adc_fifo_setup(...) ((void)0)
#define adc_set_clkdiv(...) ((void)0)
#define adc_gpio_init(...) ((void)0)
#define adc_select_input(...) ((void)0)
#define gpio_init_mask(...) ((void)0)
#define gpio_set_dir_out_masked(...) ((void)0)
#define watchdog_reboot(...) ((void)0)
#define _impl_arch_resetToBootloader() ((void)0)
#include "arch/pico/impl/analog/magnetic.c"
#include "command.h"

void boot(void) {
  Flash_Init();
  Flash_Read();
  Analog_Init();
  Button_Init();
}

void sample(uint16_t *values) {
  for (int n = 0; n < 8; n++) {
    for (int i = 0; i < 11; i++) {
      fifo = values[i];
      _impl_analog_processChannel(i);
    }
    Analog_Task();
  }
}

void exchange(const uint8_t *request, uint8_t *response) {
  CommandReport_t cmd = {0};
  memcpy(&cmd.request, request, 63);
  Command_Run(&cmd);
  assert(cmd.ready);
  memcpy(response, &cmd.response, 63);
}

int main(void) {
  TriggerState s = {0};
  TriggerConfig key = {1, 20, 5, 3};
  assert(!Trigger_Update(&s,key,50));
  assert(Trigger_Update(&s,key,51));
  assert(Trigger_Update(&s,key,210));
  assert(Trigger_Update(&s,key,198));
  assert(!Trigger_Update(&s,key,197));
  assert(!Trigger_Update(&s,key,40));
  assert(!Trigger_Update(&s,key,47));
  assert(Trigger_Update(&s,key,48)); // re-press below the initial AP
  assert(!Trigger_Update(&s,key,2));
  assert(!Trigger_Update(&s,key,48));
  assert(Trigger_Update(&s,key,255));
  assert(!Trigger_Update(&s,key,0));
  key.repeat = 0;
  assert(Trigger_Update(&s,key,51));
  assert(Trigger_Update(&s,key,14));
  assert(!Trigger_Update(&s,key,13));
  assert(!Trigger_Update(&s,key,50));
  assert(!Trigger_Valid((TriggerConfig){1,20,20,0},13));
  assert(!Trigger_Valid((TriggerConfig){1,20,0,5},13));
  assert(!Trigger_Valid((TriggerConfig){14,20,5,5},13));
  assert(Trigger_Valid((TriggerConfig){0,1,0,0},13));
  assert(Trigger_Scale(111,100,100,true) == 0);
  assert(Trigger_Scale(111,150,100,false) == 0);
  assert(Trigger_Scale(111,100,5000,true) == 0);
  assert(Trigger_Scale(20,100,200,true) == 255);
  assert(Trigger_Scale(400,100,200,true) == 0);
  assert(Trigger_Scale(150,100,200,false) == 127);

  memset(storage,255,sizeof(storage));
  boot();
  uint16_t values[11] = {2000,1000};
  sample(values);
  assert(!Button_GetAll()); // no calibration
  _impl_analog_setCalibration(0,1000,2000);
  _impl_analog_setCalibration(1,2000,1000);
  sample(values);
  assert(Button_GetAll() == 3 && Button_GetRaw(0));
  _impl_analog_setCalibration(1,1000,2000);
  sample(values);
  assert(Button_GetAll() == 1 && !Button_GetRaw(1));

  uint8_t req[63] = {0x10}, res[63];
  exchange(req,res);
  assert(!res[0] && !memcmp(res+1,"M5R\1",4));
  memcpy(req+1,res+1,62);
  req[0] = 0x11;
  req[5] = req[9] = 13;
  req[13] = 0;
  req[46] = 0; // last AP invalid, no partial updates
  exchange(req,res);
  assert(res[0] == 2 && _settings.keys[0].button == 1);
  req[46] = 10;
  exchange(req,res);
  assert(!res[0]);
  assert(Trigger_Map(_settings.keys,11,7) == 4096);
  assert(Trigger_Map(_settings.keys,11,2) == 4096);
  assert(Trigger_Map(_settings.keys,11,4) == 0);
  req[0] = 0x12;
  fail_write = true;
  exchange(req,res);
  assert(res[0] == 2 && writes == 0);
  fail_write = false;
  exchange(req,res);
  exchange(req,res);
  assert(!res[0] && writes == 1);
  boot();
  assert(_settings.keys[0].button == 13 && _settings.analog.min[0] == 1000);
  storage[100] ^= 1;
  boot();
  assert(_settings.keys[0].button == 1 && _settings.analog.min[0] == 0);
  memset(storage+95,0,sizeof(storage)-95);
  boot();
  assert(_settings.keys[0].button == 1 && _settings.analog.min[0] == 1000);
  req[0] = 0x14;
  memset(req+5,0,44);
  exchange(req,res);
  assert(res[0] == 2 && _settings.analog.min[0] == 1000);
  req[0] = 0x12;
  req[1] = 0;
  exchange(req,res);
  assert(res[0] == 2 && writes == 1);
  puts("mini-5 firmware tests passed");
}
