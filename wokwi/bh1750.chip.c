#include "wokwi-api.h"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
  uint32_t lux_attr;
  uint8_t byte_index;
  uint16_t raw_val;
} chip_state_t;

static bool on_i2c_connect(void *user_data, uint32_t address, bool read) {
  chip_state_t *chip = (chip_state_t *)user_data;
  if (address != 0x23 && address != 0x5C) {
    return false;
  }
  if (read) {
    float lux = attr_read_float(chip->lux_attr);
    uint32_t raw = (uint32_t)(lux * 1.2f);
    if (raw > 0xFFFF) raw = 0xFFFF;
    chip->raw_val = (uint16_t)raw;
    chip->byte_index = 0;
  }
  return true;
}

static uint8_t on_i2c_read(void *user_data) {
  chip_state_t *chip = (chip_state_t *)user_data;
  if (chip->byte_index == 0) {
    chip->byte_index = 1;
    return (uint8_t)(chip->raw_val >> 8);
  }
  return (uint8_t)(chip->raw_val & 0xFF);
}

static bool on_i2c_write(void *user_data, uint8_t data) {
  (void)user_data;
  (void)data;
  return true;
}

void chip_init(void) {
  chip_state_t *chip = (chip_state_t *)malloc(sizeof(chip_state_t));
  chip->lux_attr = attr_init_float("lux", 100.0f);
  chip->byte_index = 0;
  chip->raw_val = 120;

  const i2c_config_t i2c_config = {
    .address = 0x23,
    .scl = pin_init("SCL", INPUT),
    .sda = pin_init("SDA", INPUT),
    .connect = on_i2c_connect,
    .read = on_i2c_read,
    .write = on_i2c_write,
    .user_data = chip,
  };
  i2c_init(&i2c_config);
}
