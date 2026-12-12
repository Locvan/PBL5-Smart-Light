#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"

#include <esp_rmaker_core.h>
#include <esp_rmaker_standard_params.h>

#include DEVELOPMENT_BOARD
#include "app_priv.h"
#include "app_sensors.h"

static const char *TAG = "app_sensors";

#define BH1750_CMD_POWER_ON     0x01
#define BH1750_CMD_CONT_H_RES   0x10

#define SENSOR_POLL_INTERVAL_MS     200
#define LUX_REPORT_INTERVAL_MS      1000
#define BRI_ADJUST_INTERVAL_MS      800
#define MIN_AUTO_BRIGHTNESS         15
#define MAX_AUTO_BRIGHTNESS         100

extern esp_rmaker_device_t *light_device;

static i2c_master_bus_handle_t s_i2c_bus = NULL;
static i2c_master_dev_handle_t s_bh1750_dev = NULL;
static bool s_bh1750_ready = false;

static volatile bool s_auto_mode = DEFAULT_AUTO_MODE;
static volatile int s_lux_threshold = DEFAULT_LUX_THRESHOLD;
static volatile int s_off_timeout_sec = DEFAULT_OFF_TIMEOUT_SEC;
static volatile int s_current_lux = 0;
static volatile bool s_motion_active = false;
static int64_t s_last_motion_ms = 0;

static inline int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000LL;
}

static esp_err_t bh1750_try_init(void)
{
    if (s_bh1750_ready && s_bh1750_dev != NULL) {
        return ESP_OK;
    }

    uint16_t found_addr = 0;
    if (i2c_master_probe(s_i2c_bus, SENSOR_BH1750_ADDR_LOW, 100) == ESP_OK) {
        found_addr = SENSOR_BH1750_ADDR_LOW;
    } else if (i2c_master_probe(s_i2c_bus, SENSOR_BH1750_ADDR_HIGH, 100) == ESP_OK) {
        found_addr = SENSOR_BH1750_ADDR_HIGH;
    } else {
        return ESP_ERR_NOT_FOUND;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = found_addr,
        .scl_speed_hz = SENSOR_I2C_FREQ_HZ,
    };
    esp_err_t err = i2c_master_bus_add_device(s_i2c_bus, &dev_cfg, &s_bh1750_dev);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t cmd_pwr = BH1750_CMD_POWER_ON;
    uint8_t cmd_mode = BH1750_CMD_CONT_H_RES;
    err = i2c_master_transmit(s_bh1750_dev, &cmd_pwr, 1, 100);
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(10));
        err = i2c_master_transmit(s_bh1750_dev, &cmd_mode, 1, 100);
    }

    if (err != ESP_OK) {
        i2c_master_bus_rm_device(s_bh1750_dev);
        s_bh1750_dev = NULL;
        return err;
    }

    s_bh1750_ready = true;
    ESP_LOGI(TAG, "BH1750 initialized at I2C addr 0x%02X (SDA=GPIO%d, SCL=GPIO%d)",
             found_addr, SENSOR_I2C_SDA_GPIO, SENSOR_I2C_SCL_GPIO);
    return ESP_OK;
}

static esp_err_t bh1750_read_lux(int *out_lux)
{
    if (!s_bh1750_ready || s_bh1750_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t data[2] = {0};
    esp_err_t err = i2c_master_receive(s_bh1750_dev, data, sizeof(data), 100);
    if (err != ESP_OK) {
        return err;
    }

    uint16_t raw = ((uint16_t)data[0] << 8) | data[1];
    *out_lux = (int)((raw / 1.2f) + 0.5f);
    return ESP_OK;
}

static void report_bool_param(const char *param_name, bool val)
{
    if (!light_device) {
        return;
    }
    esp_rmaker_param_t *param = esp_rmaker_device_get_param_by_name(light_device, param_name);
    if (param) {
        esp_rmaker_param_update_and_report(param, esp_rmaker_bool(val));
    }
}

static void report_int_param(const char *param_name, int val)
{
    if (!light_device) {
        return;
    }
    esp_rmaker_param_t *param = esp_rmaker_device_get_param_by_name(light_device, param_name);
    if (param) {
        esp_rmaker_param_update_and_report(param, esp_rmaker_int(val));
    }
}

static int compute_auto_brightness(int lux, int threshold)
{
    if (threshold <= 0) {
        return MAX_AUTO_BRIGHTNESS;
    }
    if (lux <= 0) {
        return MAX_AUTO_BRIGHTNESS;
    }
    if (lux >= threshold) {
        return MIN_AUTO_BRIGHTNESS;
    }
    int range = MAX_AUTO_BRIGHTNESS - MIN_AUTO_BRIGHTNESS;
    int bri = MAX_AUTO_BRIGHTNESS - (lux * range) / threshold;
    if (bri < MIN_AUTO_BRIGHTNESS) {
        bri = MIN_AUTO_BRIGHTNESS;
    }
    if (bri > MAX_AUTO_BRIGHTNESS) {
        bri = MAX_AUTO_BRIGHTNESS;
    }
    return bri;
}

static void sensors_task(void *pvParameters)
{
    int last_reported_lux = -100;
    int64_t last_lux_report_ms = 0;
    int64_t last_bri_adjust_ms = 0;
    int64_t last_probe_ms = 0;
    bool last_reported_motion = false;
    int filtered_lux = -1;

    /* Give RainMaker and driver a brief moment to settle after boot */
    vTaskDelay(pdMS_TO_TICKS(1500));

    while (1) {
        int64_t t_now = now_ms();

        /* 1. Read PIR AM312 motion sensor */
        bool pir_high = (gpio_get_level(SENSOR_PIR_GPIO) == 1);
        if (pir_high) {
            s_last_motion_ms = t_now;
        }
        bool presence = pir_high || (s_last_motion_ms > 0 && (t_now - s_last_motion_ms) < ((int64_t)s_off_timeout_sec * 1000LL));
        s_motion_active = presence;

        if (presence != last_reported_motion) {
            last_reported_motion = presence;
            ESP_LOGI(TAG, "Motion / Presence: %s", presence ? "DETECTED" : "NONE");
            report_bool_param(APP_PARAM_MOTION, presence);
        }

        /* 2. Read BH1750 ambient light sensor (retry probe periodically if not plugged in yet) */
        if (!s_bh1750_ready && (t_now - last_probe_ms >= 5000)) {
            last_probe_ms = t_now;
            if (bh1750_try_init() == ESP_OK) {
                vTaskDelay(pdMS_TO_TICKS(150));
            }
        }

        if (s_bh1750_ready) {
            int lux = 0;
            if (bh1750_read_lux(&lux) == ESP_OK) {
                if (filtered_lux < 0) {
                    filtered_lux = lux;
                } else {
                    filtered_lux = (filtered_lux * 2 + lux) / 3;
                }
                s_current_lux = filtered_lux;
                if (abs(filtered_lux - last_reported_lux) >= 2 && (t_now - last_lux_report_ms) >= LUX_REPORT_INTERVAL_MS) {
                    last_reported_lux = filtered_lux;
                    last_lux_report_ms = t_now;
                    ESP_LOGI(TAG, "Ambient Lux: %d lx (raw=%d)", filtered_lux, lux);
                    report_int_param(APP_PARAM_LUX, filtered_lux);
                }
            } else {
                ESP_LOGW(TAG, "BH1750 read error, will re-probe");
                s_bh1750_ready = false;
                if (s_bh1750_dev) {
                    i2c_master_bus_rm_device(s_bh1750_dev);
                    s_bh1750_dev = NULL;
                }
            }
        }

        /* 3. Automatic lighting control when Auto Mode is enabled */
        if (s_auto_mode) {
            bool cur_power = app_driver_get_state();
            int cur_bri = (int)app_light_get_brightness();
            int threshold = s_lux_threshold;

            if (!presence) {
                if (cur_power) {
                    ESP_LOGI(TAG, "[AUTO] No motion for %ds -> Light OFF", s_off_timeout_sec);
                    app_light_set_power(false);
                    report_bool_param(ESP_RMAKER_DEF_POWER_NAME, false);
                }
            } else {
                /* Wide hysteresis prevents the LED's own light from turning itself off */
                int bright_off_limit = threshold + ((threshold > 120) ? threshold : 120);
                bool should_be_on = cur_power;
                if (s_bh1750_ready) {
                    if (!cur_power && s_current_lux < threshold) {
                        should_be_on = true;
                    } else if (cur_power && s_current_lux > bright_off_limit) {
                        should_be_on = false;
                    }
                } else {
                    should_be_on = true;
                }

                if (should_be_on) {
                    if (!cur_power) {
                        int init_bri = s_bh1750_ready ? compute_auto_brightness(s_current_lux, threshold) : cur_bri;
                        ESP_LOGI(TAG, "[AUTO] Motion + Dark (%d < %d lx) -> Light ON (%d%%)",
                                 s_current_lux, threshold, init_bri);
                        app_light_set_brightness((uint16_t)init_bri);
                        app_light_set_power(true);
                        report_bool_param(ESP_RMAKER_DEF_POWER_NAME, true);
                        report_int_param(ESP_RMAKER_DEF_BRIGHTNESS_NAME, init_bri);
                        last_bri_adjust_ms = t_now;
                    } else if (s_bh1750_ready && (t_now - last_bri_adjust_ms) >= BRI_ADJUST_INTERVAL_MS) {
                        int target_bri = compute_auto_brightness(s_current_lux, threshold);
                        if (abs(target_bri - cur_bri) >= 4) {
                            ESP_LOGI(TAG, "[AUTO] Auto-dimming: %d%% -> %d%% (Lux=%d/%d)",
                                     cur_bri, target_bri, s_current_lux, threshold);
                            app_light_set_brightness((uint16_t)target_bri);
                            report_int_param(ESP_RMAKER_DEF_BRIGHTNESS_NAME, target_bri);
                            last_bri_adjust_ms = t_now;
                        }
                    }
                } else if (cur_power) {
                    ESP_LOGI(TAG, "[AUTO] Room bright enough (%d > %d lx) -> Light OFF",
                             s_current_lux, bright_off_limit);
                    app_light_set_power(false);
                    report_bool_param(ESP_RMAKER_DEF_POWER_NAME, false);
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(SENSOR_POLL_INTERVAL_MS));
    }
}

esp_err_t app_sensors_init(void)
{
    /* Configure PIR AM312 GPIO input (disable internal pulldown to avoid dividing weak OUT signal) */
    gpio_config_t pir_cfg = {
        .pin_bit_mask = (1ULL << SENSOR_PIR_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&pir_cfg));
    ESP_LOGI(TAG, "PIR AM312 configured on GPIO%d", SENSOR_PIR_GPIO);

    /* Configure I2C Master Bus for BH1750 */
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = SENSOR_I2C_PORT,
        .sda_io_num = SENSOR_I2C_SDA_GPIO,
        .scl_io_num = SENSOR_I2C_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags = {
            .enable_internal_pullup = true,
        },
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &s_i2c_bus));

    if (bh1750_try_init() != ESP_OK) {
        ESP_LOGW(TAG, "BH1750 not detected at boot (SDA=GPIO%d, SCL=GPIO%d). Will retry periodically.",
                 SENSOR_I2C_SDA_GPIO, SENSOR_I2C_SCL_GPIO);
    }

    return ESP_OK;
}

void app_sensors_start(void)
{
    xTaskCreate(sensors_task, "sensors_task", 4096, NULL, 4, NULL);
}

void app_sensors_set_auto_mode(bool enabled)
{
    s_auto_mode = enabled;
    if (enabled) {
        s_last_motion_ms = now_ms();
    }
    ESP_LOGI(TAG, "Auto Mode: %s", enabled ? "ENABLED" : "DISABLED");
}

bool app_sensors_get_auto_mode(void)
{
    return s_auto_mode;
}

void app_sensors_set_lux_threshold(int threshold)
{
    if (threshold < 5) {
        threshold = 5;
    }
    if (threshold > 1000) {
        threshold = 1000;
    }
    s_lux_threshold = threshold;
    ESP_LOGI(TAG, "Lux Threshold set to %d lx", threshold);
}

int app_sensors_get_lux_threshold(void)
{
    return s_lux_threshold;
}

void app_sensors_set_off_timeout_sec(int timeout_sec)
{
    if (timeout_sec < 5) {
        timeout_sec = 5;
    }
    if (timeout_sec > 300) {
        timeout_sec = 300;
    }
    s_off_timeout_sec = timeout_sec;
    ESP_LOGI(TAG, "Auto Off Timeout set to %d s", timeout_sec);
}

int app_sensors_get_off_timeout_sec(void)
{
    return s_off_timeout_sec;
}

int app_sensors_get_lux(void)
{
    return s_current_lux;
}

bool app_sensors_get_motion(void)
{
    return s_motion_active;
}
