#ifndef __APP_SENSORS_H__
#define __APP_SENSORS_H__

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DEFAULT_AUTO_MODE       false
#define DEFAULT_LUX_THRESHOLD   150
#define DEFAULT_OFF_TIMEOUT_SEC 30

/**
 * @brief Initialize BH1750 (I2C) and PIR AM312 (GPIO) sensors.
 */
esp_err_t app_sensors_init(void);

/**
 * @brief Start background FreeRTOS task for sensor polling & auto lighting.
 */
void app_sensors_start(void);

/**
 * @brief Enable or disable automatic sensor-driven lighting mode.
 */
void app_sensors_set_auto_mode(bool enabled);
bool app_sensors_get_auto_mode(void);

/**
 * @brief Set/get ambient light threshold (in Lux) below which auto mode turns on.
 */
void app_sensors_set_lux_threshold(int threshold);
int app_sensors_get_lux_threshold(void);

/**
 * @brief Set/get inactivity timeout (in seconds) before auto mode turns off.
 */
void app_sensors_set_off_timeout_sec(int timeout_sec);
int app_sensors_get_off_timeout_sec(void);

/**
 * @brief Get latest sensor readings.
 */
int app_sensors_get_lux(void);
bool app_sensors_get_motion(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_SENSORS_H__ */
