// Copyright 2020 Espressif Systems (Shanghai) Co. Ltd.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#ifndef __APP_PRIVATE_H__
#define __APP_PRIVATE_H__

#define DEFAULT_POWER       true
#define DEFAULT_HUE         180
#define DEFAULT_SATURATION  100
#define DEFAULT_BRIGHTNESS  25

#ifndef ENABLE_RAINBOW_FEATURE
#define ENABLE_RAINBOW_FEATURE 1
#endif

#define APP_PARAM_BLINK         "Blink"
#define APP_PARAM_RAINBOW       "Rainbow"
#define APP_PARAM_AUTO_MODE     "Auto Mode"
#define APP_PARAM_LUX           "Ambient Lux"
#define APP_PARAM_MOTION        "Motion"
#define APP_PARAM_LUX_THRESHOLD "Lux Threshold"
#define APP_PARAM_OFF_TIMEOUT   "Auto Off (s)"

/**
 * @brief 
 * 
 */
void app_driver_init(void);

/**
 * @brief 
 * 
 * @param state 
 * @return int 
 */
int app_driver_set_state(bool state);

/**
 * @brief 
 * 
 * @return true 
 * @return false 
 */
bool app_driver_get_state(void);

/**
 * @brief 
 * 
 * @param hue 
 * @param saturation 
 * @param brightness 
 * @return esp_err_t 
 */
esp_err_t app_light_set(uint32_t hue, uint32_t saturation, uint32_t brightness);

/**
 * @brief 
 * 
 * @param power 
 * @return esp_err_t 
 */
esp_err_t app_light_set_power(bool power);

/**
 * @brief 
 * 
 * @param brightness 
 * @return esp_err_t 
 */
esp_err_t app_light_set_brightness(uint16_t brightness);

/**
 * @brief Get current brightness (0-100)
 */
uint16_t app_light_get_brightness(void);

/**
 * @brief Get current hue (0-360) and saturation (0-100)
 */
uint16_t app_light_get_hue(void);
uint16_t app_light_get_saturation(void);

/**
 * @brief 
 * 
 * @param hue 
 * @return esp_err_t 
 */
esp_err_t app_light_set_hue(uint16_t hue);

/**
 * @brief 
 * 
 * @param saturation 
 * @return esp_err_t 
 */
esp_err_t app_light_set_saturation(uint16_t saturation);

/**
 * @brief Set blink mode
 * 
 * @param blink 
 * @return esp_err_t 
 */
esp_err_t app_driver_set_blink(bool blink);

/**
 * @brief Get blink mode
 * 
 * @return bool 
 */
bool app_driver_get_blink(void);

#if ENABLE_RAINBOW_FEATURE
/**
 * @brief Set/get rainbow effect mode
 */
esp_err_t app_driver_set_rainbow(bool rainbow);
bool app_driver_get_rainbow(void);
#endif

/**
 * @brief 
 * 
 * @return esp_err_t 
 */
esp_err_t app_pm_init();

/**
 * @brief 
 * 
 * @return esp_err_t 
 */
esp_err_t app_pm_lock_acquire();

/**
 * @brief 
 * 
 * @return esp_err_t 
 */
esp_err_t app_pm_lock_release();

/**
 * @brief Dump PM locks and mode statistics (Mode stats / Sleep stats)
 */
void app_pm_dump_stats(void);

#endif /**< __APP_PRIVATE_H__ */
