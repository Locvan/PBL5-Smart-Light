/* ESP32-C3 Light Example

   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/

#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "lwip/sockets.h"
#include "lwip/err.h"
#include "lwip/sys.h"

#include "esp_rmaker_core.h"
#include "esp_rmaker_standard_types.h"
#include "esp_rmaker_standard_params.h"
#include "esp_rmaker_standard_devices.h"
#include "esp_rmaker_ota.h"
#include "esp_rmaker_schedule.h"
#include "esp_rmaker_scenes.h"

#include "app_wifi.h"
#include "app_storage.h"
#include "app_priv.h"
#include "app_sensors.h"
#include "app_insights.h"

static const char *TAG = "smart_light_pbl5";

esp_rmaker_device_t *light_device;

extern const char ota_server_cert[] asm("_binary_server_crt_start");

/* Callback to handle commands received from the RainMaker cloud */
static esp_err_t write_cb(const esp_rmaker_device_t *device, const esp_rmaker_param_t *param,
            const esp_rmaker_param_val_t val, void *priv_data, esp_rmaker_write_ctx_t *ctx)
{
    if (ctx) {
        ESP_LOGI(TAG, "Received write request via : %s", esp_rmaker_device_cb_src_to_str(ctx->src));
    }
    const char *device_name = esp_rmaker_device_get_name(device);
    const char *param_name = esp_rmaker_param_get_name(param);
    if (strcmp(param_name, ESP_RMAKER_DEF_POWER_NAME) == 0) {
        ESP_LOGI(TAG, "Received value = %s for %s - %s",
                val.val.b? "true" : "false", device_name, param_name);
        if (ctx && ctx->src != ESP_RMAKER_REQ_SRC_INIT && app_sensors_get_auto_mode()) {
            app_sensors_set_auto_mode(false);
            esp_rmaker_param_t *auto_param = esp_rmaker_device_get_param_by_name(device, APP_PARAM_AUTO_MODE);
            if (auto_param) {
                esp_rmaker_param_update_and_report(auto_param, esp_rmaker_bool(false));
            }
        }
        app_light_set_power(val.val.b);
    } else if (strcmp(param_name, ESP_RMAKER_DEF_BRIGHTNESS_NAME) == 0) {
        ESP_LOGI(TAG, "Received value = %d for %s - %s",
                val.val.i, device_name, param_name);
        app_light_set_brightness(val.val.i);
    } else if (strcmp(param_name, ESP_RMAKER_DEF_HUE_NAME) == 0) {
        ESP_LOGI(TAG, "Received value = %d for %s - %s",
                val.val.i, device_name, param_name);
        app_light_set_hue(val.val.i);
    } else if (strcmp(param_name, ESP_RMAKER_DEF_SATURATION_NAME) == 0) {
        ESP_LOGI(TAG, "Received value = %d for %s - %s",
                val.val.i, device_name, param_name);
        app_light_set_saturation(val.val.i);
    } else if (strcmp(param_name, APP_PARAM_BLINK) == 0) {
        ESP_LOGI(TAG, "Received value = %s for %s - %s",
                val.val.b? "true" : "false", device_name, param_name);
        app_driver_set_blink(val.val.b);
#if ENABLE_RAINBOW_FEATURE
        if (val.val.b) {
            esp_rmaker_param_t *rainbow_p = esp_rmaker_device_get_param_by_name(light_device, APP_PARAM_RAINBOW);
            if (rainbow_p) {
                esp_rmaker_param_update_and_report(rainbow_p, esp_rmaker_bool(false));
            }
        }
    } else if (strcmp(param_name, APP_PARAM_RAINBOW) == 0) {
        ESP_LOGI(TAG, "Received value = %s for %s - %s",
                val.val.b? "true" : "false", device_name, param_name);
        app_driver_set_rainbow(val.val.b);
        if (val.val.b) {
            esp_rmaker_param_t *power_p = esp_rmaker_device_get_param_by_name(light_device, ESP_RMAKER_DEF_POWER_NAME);
            if (power_p) {
                esp_rmaker_param_update_and_report(power_p, esp_rmaker_bool(true));
            }
            esp_rmaker_param_t *blink_p = esp_rmaker_device_get_param_by_name(light_device, APP_PARAM_BLINK);
            if (blink_p) {
                esp_rmaker_param_update_and_report(blink_p, esp_rmaker_bool(false));
            }
        }
#endif
    } else if (strcmp(param_name, APP_PARAM_AUTO_MODE) == 0) {
        ESP_LOGI(TAG, "Received value = %s for %s - %s",
                val.val.b ? "true" : "false", device_name, param_name);
        app_sensors_set_auto_mode(val.val.b);
    } else if (strcmp(param_name, APP_PARAM_LUX_THRESHOLD) == 0) {
        ESP_LOGI(TAG, "Received value = %d for %s - %s",
                val.val.i, device_name, param_name);
        app_sensors_set_lux_threshold(val.val.i);
    } else if (strcmp(param_name, APP_PARAM_OFF_TIMEOUT) == 0) {
        ESP_LOGI(TAG, "Received value = %d for %s - %s",
                val.val.i, device_name, param_name);
        app_sensors_set_off_timeout_sec(val.val.i);
    } else {
        /* Silently ignoring invalid params */
        return ESP_OK;
    }
    esp_rmaker_param_update_and_report(param, val);
    return ESP_OK;
}

void app_main()
{    
    esp_err_t err = ESP_OK;

#if ENABLE_RAINBOW_FEATURE
    ESP_LOGI(TAG, "=== Smart Light Firmware v1.1 (Rainbow Ready) ===");
#else
    ESP_LOGI(TAG, "=== Smart Light Firmware v1.0 ===");
#endif

    /**
     * @brief NVS Flash initialization
     */
    ESP_LOGI(TAG, "NVS Flash initialization");
    app_storage_init();

    /**
     * @brief Power Manager initialization
     */
    app_pm_init();

    /**
     * @brief Application driver and sensors initialization
     */
    ESP_LOGI(TAG, "Application driver initialization");
    app_driver_init();
    ESP_ERROR_CHECK(app_sensors_init());

    /**
     * @brief Initialize Wi-Fi. Note that, this should be called before esp_rmaker_init()
     */
    app_wifi_init();
    
    /**
     * @brief Initialize the ESP RainMaker Agent.
     * Note that this should be called after app_wifi_init() but before app_wifi_start()
     * */
    esp_rmaker_config_t rainmaker_cfg = {
        .enable_time_sync = false,
    };
    esp_rmaker_node_t *node = esp_rmaker_node_init(&rainmaker_cfg, "ESP RainMaker Device", "Lightbulb");
    if (!node) {
        ESP_LOGE(TAG, "Could not initialise node. Aborting!!!");
        vTaskDelay(pdMS_TO_TICKS(5000));
        abort();
    }

    /* Create a device and add the relevant parameters to it */
    light_device = esp_rmaker_lightbulb_device_create("Smart Light", NULL, DEFAULT_POWER);
    esp_rmaker_device_add_cb(light_device, write_cb, NULL);

    esp_rmaker_device_add_param(light_device, esp_rmaker_hue_param_create(ESP_RMAKER_DEF_HUE_NAME, DEFAULT_HUE));
    esp_rmaker_device_add_param(light_device, esp_rmaker_saturation_param_create(ESP_RMAKER_DEF_SATURATION_NAME, DEFAULT_SATURATION));
    esp_rmaker_device_add_param(light_device, esp_rmaker_brightness_param_create(ESP_RMAKER_DEF_BRIGHTNESS_NAME, DEFAULT_BRIGHTNESS));

    /* Auto Mode toggle */
    esp_rmaker_param_t *auto_param = esp_rmaker_param_create(APP_PARAM_AUTO_MODE, ESP_RMAKER_PARAM_TOGGLE,
            esp_rmaker_bool(DEFAULT_AUTO_MODE), PROP_FLAG_READ | PROP_FLAG_WRITE | PROP_FLAG_PERSIST);
    esp_rmaker_param_add_ui_type(auto_param, ESP_RMAKER_UI_TOGGLE);
    esp_rmaker_device_add_param(light_device, auto_param);

    /* Ambient Lux (read-only sensor value) */
    esp_rmaker_param_t *lux_param = esp_rmaker_param_create(APP_PARAM_LUX, NULL,
            esp_rmaker_int(0), PROP_FLAG_READ);
    esp_rmaker_param_add_ui_type(lux_param, ESP_RMAKER_UI_TEXT);
    esp_rmaker_device_add_param(light_device, lux_param);

    /* Motion status (read-only sensor value) */
    esp_rmaker_param_t *motion_param = esp_rmaker_param_create(APP_PARAM_MOTION, NULL,
            esp_rmaker_bool(false), PROP_FLAG_READ);
    esp_rmaker_param_add_ui_type(motion_param, ESP_RMAKER_UI_TEXT);
    esp_rmaker_device_add_param(light_device, motion_param);

    /* Lux Threshold slider */
    esp_rmaker_param_t *lux_thresh_param = esp_rmaker_param_create(APP_PARAM_LUX_THRESHOLD, ESP_RMAKER_PARAM_RANGE,
            esp_rmaker_int(DEFAULT_LUX_THRESHOLD), PROP_FLAG_READ | PROP_FLAG_WRITE | PROP_FLAG_PERSIST);
    esp_rmaker_param_add_bounds(lux_thresh_param, esp_rmaker_int(5), esp_rmaker_int(500), esp_rmaker_int(5));
    esp_rmaker_param_add_ui_type(lux_thresh_param, ESP_RMAKER_UI_SLIDER);
    esp_rmaker_device_add_param(light_device, lux_thresh_param);

    /* Auto-Off Timeout slider (seconds) */
    esp_rmaker_param_t *timeout_param = esp_rmaker_param_create(APP_PARAM_OFF_TIMEOUT, ESP_RMAKER_PARAM_RANGE,
            esp_rmaker_int(DEFAULT_OFF_TIMEOUT_SEC), PROP_FLAG_READ | PROP_FLAG_WRITE | PROP_FLAG_PERSIST);
    esp_rmaker_param_add_bounds(timeout_param, esp_rmaker_int(5), esp_rmaker_int(120), esp_rmaker_int(5));
    esp_rmaker_param_add_ui_type(timeout_param, ESP_RMAKER_UI_SLIDER);
    esp_rmaker_device_add_param(light_device, timeout_param);

    /* Add Blink toggle switch at the very bottom */
    esp_rmaker_param_t *blink_param = esp_rmaker_param_create(APP_PARAM_BLINK, ESP_RMAKER_PARAM_TOGGLE,
            esp_rmaker_bool(false), PROP_FLAG_READ | PROP_FLAG_WRITE);
    esp_rmaker_param_add_ui_type(blink_param, ESP_RMAKER_UI_TOGGLE);
    esp_rmaker_device_add_param(light_device, blink_param);

#if ENABLE_RAINBOW_FEATURE
    /* Add Rainbow animation toggle switch (v1.1+) */
    esp_rmaker_param_t *rainbow_param = esp_rmaker_param_create(APP_PARAM_RAINBOW, ESP_RMAKER_PARAM_TOGGLE,
            esp_rmaker_bool(false), PROP_FLAG_READ | PROP_FLAG_WRITE);
    esp_rmaker_param_add_ui_type(rainbow_param, ESP_RMAKER_UI_TOGGLE);
    esp_rmaker_device_add_param(light_device, rainbow_param);
#endif

    esp_rmaker_node_add_device(node, light_device);

    /* Enable OTA */
    esp_rmaker_ota_config_t ota_config = {
        .server_cert = ota_server_cert,
    };
    esp_rmaker_ota_enable(&ota_config, OTA_USING_TOPICS);

    /* Enable timezone service which will be require for setting appropriate timezone
     * from the phone apps for scheduling to work correctly.
     * For more information on the various ways of setting timezone, please check
     * https://rainmaker.espressif.com/docs/time-service.html.
     */
    esp_rmaker_timezone_service_enable();

    /* Enable scheduling and scenes. */
    esp_rmaker_schedule_enable();
    esp_rmaker_scenes_enable();

    /* Enable ESP Insights over RainMaker MQTT (requires CONFIG_ESP_INSIGHTS_ENABLED=y) */
    app_insights_enable();

    /* Start the ESP RainMaker Agent */
    esp_rmaker_start();

    /* Start the Wi-Fi.
     * If the node is provisioned, it will start connection attempts,
     * else, it will start Wi-Fi provisioning. The function will return
     * after a connection has been successfully established
     */
    err = app_wifi_start(POP_TYPE_RANDOM);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Could not start Wifi. Aborting!!!");
        vTaskDelay(pdMS_TO_TICKS(5000));
        abort();
    }

    /* Start sensor polling & auto-lighting task */
    app_sensors_start();

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(30000));
        app_insights_report_metrics();
    }
}
