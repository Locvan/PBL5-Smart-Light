/*
   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/

#include <stdio.h>
#include "esp_log.h"
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "iot_button.h"
#include "light_driver.h"

#include <esp_rmaker_utils.h>
#include <esp_rmaker_core.h>
#include <esp_rmaker_standard_params.h>

#include DEVELOPMENT_BOARD
#include "app_priv.h"
#include "app_sensors.h"

#define TAG "app_driver"
#define REBOOT_DELAY        2

extern esp_rmaker_device_t *light_device;

static bool g_output_state = DEFAULT_POWER;
static uint32_t g_hue = DEFAULT_HUE;
static uint32_t g_saturation = DEFAULT_SATURATION;
static uint32_t g_brightness = DEFAULT_BRIGHTNESS;
static bool g_blink_enabled = false;
static TaskHandle_t g_blink_task_handle = NULL;
#if ENABLE_RAINBOW_FEATURE
static bool g_rainbow_enabled = false;
static TaskHandle_t g_rainbow_task_handle = NULL;
#endif
static int64_t s_btn_press_start_ms = 0;
static bool s_btn_stats_dumped = false;
static bool s_btn_factory_triggered = false;

static void hsv_to_rgb(uint32_t h, uint32_t s, uint32_t v, uint8_t *r, uint8_t *g, uint8_t *b);

static void blink_task(void *pvParameters)
{
    bool toggle = true;
    while (1) {
        if (toggle) {
            uint8_t r = 0, g = 0, b = 0;
            hsv_to_rgb(g_hue, g_saturation, g_brightness, &r, &g, &b);
            light_driver_set_rgb(r, g, b);
        } else {
            light_driver_set_rgb(0, 0, 0);
        }
        toggle = !toggle;
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

static void hsv_to_rgb(uint32_t h, uint32_t s, uint32_t v, uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (s == 0) {
        uint8_t val = (uint8_t)((v * 255) / 100);
        *r = val;
        *g = val;
        *b = val;
        return;
    }

    h = h % 360;
    float h_f = (float)h / 60.0f;
    int i = (int)h_f;
    float f = h_f - (float)i;

    float s_f = (float)s / 100.0f;
    float v_f = (float)v / 100.0f;

    float p = v_f * (1.0f - s_f);
    float q = v_f * (1.0f - s_f * f);
    float t = v_f * (1.0f - s_f * (1.0f - f));

    float r_f = 0, g_f = 0, b_f = 0;
    switch (i) {
        case 0: r_f = v_f; g_f = t;   b_f = p;   break;
        case 1: r_f = q;   g_f = v_f; b_f = p;   break;
        case 2: r_f = p;   g_f = v_f; b_f = t;   break;
        case 3: r_f = p;   g_f = q;   b_f = v_f; break;
        case 4: r_f = t;   g_f = p;   b_f = v_f; break;
        default:r_f = v_f; g_f = p;   b_f = q;   break;
    }

    *r = (uint8_t)(r_f * 255.0f + 0.5f);
    *g = (uint8_t)(g_f * 255.0f + 0.5f);
    *b = (uint8_t)(b_f * 255.0f + 0.5f);
}

#if ENABLE_RAINBOW_FEATURE
static void rainbow_task(void *pvParameters)
{
    uint32_t base_hue = 0;
    uint8_t pixels[8][3];

    while (1) {
        if (!g_output_state || !g_rainbow_enabled || g_brightness == 0) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        for (int i = 0; i < 8; i++) {
            uint32_t h = (base_hue + (uint32_t)i * 45) % 360;
            hsv_to_rgb(h, 100, g_brightness, &pixels[i][0], &pixels[i][1], &pixels[i][2]);
        }
        light_driver_set_pixels(pixels, 8);
        base_hue = (base_hue + 6) % 360;
        vTaskDelay(pdMS_TO_TICKS(40));
    }
}
#endif

static void app_driver_update_light(void)
{
    if (!g_output_state || g_brightness == 0) {
        if (g_blink_task_handle) {
            vTaskSuspend(g_blink_task_handle);
        }
#if ENABLE_RAINBOW_FEATURE
        if (g_rainbow_task_handle) {
            vTaskSuspend(g_rainbow_task_handle);
        }
#endif
        light_driver_set_rgb(0, 0, 0);
        ESP_LOGI(TAG, "Light OFF");
        app_pm_lock_release();
        return;
    }
    app_pm_lock_acquire();
#if ENABLE_RAINBOW_FEATURE
    if (g_rainbow_enabled) {
        if (g_blink_task_handle) {
            vTaskSuspend(g_blink_task_handle);
        }
        ESP_LOGI(TAG, "Light ON (Rainbow Mode ACTIVE)");
        if (g_rainbow_task_handle) {
            vTaskResume(g_rainbow_task_handle);
        }
    } else
#endif
    if (g_blink_enabled) {
#if ENABLE_RAINBOW_FEATURE
        if (g_rainbow_task_handle) {
            vTaskSuspend(g_rainbow_task_handle);
        }
#endif
        ESP_LOGI(TAG, "Light ON (Blink Mode ACTIVE)");
        if (g_blink_task_handle) {
            vTaskResume(g_blink_task_handle);
        }
    } else {
        if (g_blink_task_handle) {
            vTaskSuspend(g_blink_task_handle);
        }
#if ENABLE_RAINBOW_FEATURE
        if (g_rainbow_task_handle) {
            vTaskSuspend(g_rainbow_task_handle);
        }
#endif
        uint8_t r = 0, g = 0, b = 0;
        hsv_to_rgb(g_hue, g_saturation, g_brightness, &r, &g, &b);
        ESP_LOGI(TAG, "Light ON: HSV(%lu, %lu, %lu) -> RGB(%d, %d, %d)",
                 (unsigned long)g_hue, (unsigned long)g_saturation, (unsigned long)g_brightness, r, g, b);
        light_driver_set_rgb(r, g, b);
    }
}

static void push_btn_cb(void *arg)
{
    app_driver_set_state(!g_output_state);
    ESP_LOGI(TAG, "Physical button pressed -> Toggle Light to %s", g_output_state ? "ON" : "OFF");
    if (light_device) {
        esp_rmaker_param_t *power_param = esp_rmaker_device_get_param_by_name(light_device, ESP_RMAKER_DEF_POWER_NAME);
        if (power_param) {
            esp_rmaker_param_update_and_report(power_param, esp_rmaker_bool(g_output_state));
        }
    }
}

static void double_click_mode_cb(void *arg)
{
    bool next_auto = !app_sensors_get_auto_mode();
    app_sensors_set_auto_mode(next_auto);
    ESP_LOGI(TAG, "Physical button double-click -> Auto Mode %s", next_auto ? "ENABLED" : "DISABLED");
    if (light_device) {
        esp_rmaker_param_t *auto_param = esp_rmaker_device_get_param_by_name(light_device, APP_PARAM_AUTO_MODE);
        if (auto_param) {
            esp_rmaker_param_update_and_report(auto_param, esp_rmaker_bool(next_auto));
        }
    }
}

static void btn_press_down_cb(void *arg)
{
    s_btn_press_start_ms = esp_timer_get_time() / 1000LL;
    s_btn_stats_dumped = false;
    s_btn_factory_triggered = false;
}

static void btn_long_press_hold_cb(void *arg)
{
    int64_t held_ms = (esp_timer_get_time() / 1000LL) - s_btn_press_start_ms;
    if (!s_btn_stats_dumped && held_ms >= 2000) {
        s_btn_stats_dumped = true;
        app_pm_dump_stats();
    }
    if (!s_btn_factory_triggered && held_ms >= 6000) {
        s_btn_factory_triggered = true;
        ESP_LOGW(TAG, "Physical button held 6s -> Factory Reset");
        esp_rmaker_factory_reset(0, REBOOT_DELAY);
    }
}

void app_driver_init(void)
{
    /* Configure push button */
    button_config_t btn_cfg = {
        .type = BUTTON_TYPE_GPIO,
        .gpio_button_config = {
            .gpio_num     = LIGHT_BUTTON_GPIO,
            .active_level = LIGHT_BUTTON_ACTIVE_LEVEL,
        },
    };
    button_handle_t btn_handle = iot_button_create(&btn_cfg);
    if (btn_handle) {
        /* Single click: toggle light ON/OFF without changing Auto/Manual mode */
        iot_button_register_cb(btn_handle, BUTTON_SINGLE_CLICK, push_btn_cb);
        /* Double click: toggle Auto/Manual mode and sync to App */
        iot_button_register_cb(btn_handle, BUTTON_DOUBLE_CLICK, double_click_mode_cb);
        /* Track press start & hold: 2s dumps power stats log, 6s factory resets */
        iot_button_register_cb(btn_handle, BUTTON_PRESS_DOWN, btn_press_down_cb);
        iot_button_register_cb(btn_handle, BUTTON_LONG_PRESS_HOLD, btn_long_press_hold_cb);
    }

    /**
     * @brief Light driver initialization
     */
    light_driver_config_t driver_config = {
        .gpio_red        = LIGHT_GPIO_RED,
        .gpio_green      = LIGHT_GPIO_GREEN,
        .gpio_blue       = LIGHT_GPIO_BLUE,
        .gpio_cold       = LIGHT_GPIO_COLD,
        .gpio_warm       = LIGHT_GPIO_WARM,
        .fade_period_ms  = LIGHT_FADE_PERIOD_MS,
        .blink_period_ms = LIGHT_BLINK_PERIOD_MS,
        .freq_hz         = LIGHT_FREQ_HZ,
        .clk_cfg         = LEDC_AUTO_CLK,
        .duty_resolution = LEDC_TIMER_11_BIT,
    };
    ESP_ERROR_CHECK(light_driver_init(&driver_config));

    g_output_state = DEFAULT_POWER;
    g_hue = DEFAULT_HUE;
    g_saturation = DEFAULT_SATURATION;
    g_brightness = DEFAULT_BRIGHTNESS;

    /* Initialize blink task in suspended state */
    xTaskCreate(blink_task, "blink_task", 2048, NULL, 5, &g_blink_task_handle);
    vTaskSuspend(g_blink_task_handle);

#if ENABLE_RAINBOW_FEATURE
    /* Initialize rainbow animation task in suspended state */
    xTaskCreate(rainbow_task, "rainbow_task", 2048, NULL, 5, &g_rainbow_task_handle);
    vTaskSuspend(g_rainbow_task_handle);
#endif

    app_driver_update_light();
}

int IRAM_ATTR app_driver_set_state(bool state)
{
    if (g_output_state != state) {
        g_output_state = state;
        app_driver_update_light();
    }
    return ESP_OK;
}

bool app_driver_get_state(void)
{
    return g_output_state;
}

esp_err_t app_light_set_power(bool power)
{
    g_output_state = power;
    app_driver_update_light();
    return ESP_OK;
}

esp_err_t app_light_set(uint32_t hue, uint32_t saturation, uint32_t brightness)
{
    g_hue = hue;
    g_saturation = saturation;
    g_brightness = brightness;
    app_driver_update_light();
    return ESP_OK;
}

esp_err_t app_light_set_brightness(uint16_t brightness)
{
    g_brightness = brightness;
    app_driver_update_light();
    return ESP_OK;
}

uint16_t app_light_get_brightness(void)
{
    return (uint16_t)g_brightness;
}

uint16_t app_light_get_hue(void)
{
    return (uint16_t)g_hue;
}

uint16_t app_light_get_saturation(void)
{
    return (uint16_t)g_saturation;
}

esp_err_t app_light_set_hue(uint16_t hue)
{
    g_hue = hue;
    app_driver_update_light();
    return ESP_OK;
}

esp_err_t app_light_set_saturation(uint16_t saturation)
{
    g_saturation = saturation;
    app_driver_update_light();
    return ESP_OK;
}

esp_err_t app_driver_set_blink(bool blink)
{
    g_blink_enabled = blink;
#if ENABLE_RAINBOW_FEATURE
    if (blink) {
        g_rainbow_enabled = false;
    }
#endif
    ESP_LOGI(TAG, "Blink mode: %s", blink ? "ENABLED" : "DISABLED");
    app_driver_update_light();
    return ESP_OK;
}

bool app_driver_get_blink(void)
{
    return g_blink_enabled;
}

#if ENABLE_RAINBOW_FEATURE
esp_err_t app_driver_set_rainbow(bool rainbow)
{
    g_rainbow_enabled = rainbow;
    if (rainbow) {
        g_blink_enabled = false;
        g_output_state = true;
    }
    ESP_LOGI(TAG, "Rainbow mode: %s", rainbow ? "ENABLED" : "DISABLED");
    app_driver_update_light();
    return ESP_OK;
}

bool app_driver_get_rainbow(void)
{
    return g_rainbow_enabled;
}
#endif
