#include <string.h>
#include "esp_log.h"
#include "esp_event.h"

#include <esp_rmaker_core.h>
#include <esp_rmaker_mqtt.h>
#include <esp_rmaker_common_events.h>
#include <esp_rmaker_utils.h>

#include "app_priv.h"
#include "app_sensors.h"
#include "app_insights.h"

static const char *TAG = "app_insights";

#ifdef CONFIG_ESP_INSIGHTS_ENABLED

#include <esp_insights.h>
#include <esp_diagnostics.h>
#include <esp_diagnostics_metrics.h>

#ifdef CONFIG_ESP_INSIGHTS_TRANSPORT_MQTT
#define INSIGHTS_TOPIC_SUFFIX       "diagnostics/from-node"
#define INSIGHTS_TOPIC_RULE         "insights_from_node"
#endif

#define METRIC_TAG_LIGHT            "light"
#define METRIC_TAG_SENSORS          "sensors"

#define KEY_POWER                   "power"
#define KEY_BRIGHTNESS              "brightness"
#define KEY_HUE                     "hue"
#define KEY_SATURATION              "saturation"
#define KEY_LUX                     "lux"
#define KEY_MOTION                  "motion"
#define KEY_AUTO_MODE               "auto_mode"

static bool s_metrics_registered = false;

#ifdef CONFIG_ESP_INSIGHTS_TRANSPORT_HTTPS
static const char s_insights_auth_key[] =
    "eyJhbGciOiJSUzI1NiIsInR5cCI6IkpXVCJ9."
    "eyJ1c2VyIjoiMDQyODg0MzgtODAwMS03MGMxLTA0ODItMWU2ZjI1ZjFlMjBlIiwiaXNzIjoiZTMyMmI1OWMtNjNjYy00ZTQwLThlYTItNGU3NzY2NTQ1Y2NhIiwic3ViIjoiYTAwNjQzZWEtYjMzZi00N2QxLTg5MmMtZjIzNmM0N2Q4MGI0IiwiZXhwIjoyMTEyMzk1MDgzLCJpYXQiOjE3OTcwMzUwODN9."
    "MJ34FbKFx_AcJblKC7oR6c5hm2SaVjI9_imMYIorXMe3oMWiJel4QUQO6zYBr8Re0TRBXWKpQMnbZMqUzQ93_mObOIlKAWevGR3t2mEjd3u7etqjrjUAJI9B-zhH0DzBcbPAfR6OQlKoS4UutvvfAfSn4BTw7aGbx7n26OER5QvQ-26DF97ag_wEdEszSPrPkYYWCeGrFr3jBVoxtHT8W97FAqewjAeo7UZvEdAKM-nFg5OpIQrBqqqBkwnjGjeyclKjowLY7mRAzdlLyuc27UD0yWwNMW62dz-f0P6gmVpM_YuNn-MDKSAGLXHPAEyT7o63QyJWD9IqrcLB6f6bYQ";
#else
static void rmaker_mqtt_event_handler(void *arg, esp_event_base_t event_base,
                                      int32_t event_id, void *event_data)
{
    if (event_base != RMAKER_COMMON_EVENT) {
        return;
    }
    esp_insights_transport_event_data_t data;
    switch (event_id) {
        case RMAKER_MQTT_EVENT_PUBLISHED:
            memset(&data, 0, sizeof(data));
            if (event_data) {
                data.msg_id = *(int *)event_data;
            }
            esp_event_post(INSIGHTS_EVENT, INSIGHTS_EVENT_TRANSPORT_SEND_SUCCESS, &data, sizeof(data), portMAX_DELAY);
            break;
#ifdef CONFIG_MQTT_REPORT_DELETED_MESSAGES
        case RMAKER_MQTT_EVENT_MSG_DELETED:
            memset(&data, 0, sizeof(data));
            if (event_data) {
                data.msg_id = *(int *)event_data;
            }
            esp_event_post(INSIGHTS_EVENT, INSIGHTS_EVENT_TRANSPORT_SEND_FAILED, &data, sizeof(data), portMAX_DELAY);
            break;
#endif
        default:
            break;
    }
}

static esp_err_t rmaker_insights_init(void *userdata)
{
    return esp_event_handler_register(RMAKER_COMMON_EVENT, ESP_EVENT_ANY_ID, rmaker_mqtt_event_handler, NULL);
}

static void rmaker_insights_deinit(void)
{
    esp_event_handler_unregister(RMAKER_COMMON_EVENT, ESP_EVENT_ANY_ID, rmaker_mqtt_event_handler);
}

static int rmaker_insights_data_send(void *data, size_t len)
{
    char topic[128];
    int msg_id = -1;
    if (!data || len == 0) {
        return 0;
    }
    esp_rmaker_create_mqtt_topic(topic, sizeof(topic), INSIGHTS_TOPIC_SUFFIX, INSIGHTS_TOPIC_RULE);
    if (esp_rmaker_mqtt_publish(topic, data, len, RMAKER_MQTT_QOS1, &msg_id) != ESP_OK) {
        return -1;
    }
    return msg_id;
}
#endif /* !CONFIG_ESP_INSIGHTS_TRANSPORT_HTTPS */

static void register_custom_metrics(void)
{
#if CONFIG_DIAG_ENABLE_METRICS
    esp_diag_metrics_register(METRIC_TAG_LIGHT, KEY_POWER, "Power", "light.power", ESP_DIAG_DATA_TYPE_BOOL);
    esp_diag_metrics_register(METRIC_TAG_LIGHT, KEY_BRIGHTNESS, "Brightness", "light.brightness", ESP_DIAG_DATA_TYPE_INT);
    esp_diag_metrics_register(METRIC_TAG_LIGHT, KEY_HUE, "Hue", "light.hue", ESP_DIAG_DATA_TYPE_INT);
    esp_diag_metrics_register(METRIC_TAG_LIGHT, KEY_SATURATION, "Saturation", "light.saturation", ESP_DIAG_DATA_TYPE_INT);
    esp_diag_metrics_register(METRIC_TAG_SENSORS, KEY_LUX, "Ambient Lux", "sensors.lux", ESP_DIAG_DATA_TYPE_INT);
    esp_diag_metrics_register(METRIC_TAG_SENSORS, KEY_MOTION, "Motion", "sensors.motion", ESP_DIAG_DATA_TYPE_BOOL);
    esp_diag_metrics_register(METRIC_TAG_SENSORS, KEY_AUTO_MODE, "Auto Mode", "sensors.auto_mode", ESP_DIAG_DATA_TYPE_BOOL);

#ifdef CONFIG_ESP_INSIGHTS_META_VERSION_10
    esp_diag_metrics_add_unit(KEY_BRIGHTNESS, "%");
    esp_diag_metrics_add_unit(KEY_HUE, "deg");
    esp_diag_metrics_add_unit(KEY_SATURATION, "%");
    esp_diag_metrics_add_unit(KEY_LUX, "lx");
#else
    esp_diag_metrics_add_unit(METRIC_TAG_LIGHT, KEY_BRIGHTNESS, "%");
    esp_diag_metrics_add_unit(METRIC_TAG_LIGHT, KEY_HUE, "deg");
    esp_diag_metrics_add_unit(METRIC_TAG_LIGHT, KEY_SATURATION, "%");
    esp_diag_metrics_add_unit(METRIC_TAG_SENSORS, KEY_LUX, "lx");
#endif
    s_metrics_registered = true;
    ESP_LOGI(TAG, "Registered Smart Light & Sensor custom metrics for ESP Insights");
#endif
}

esp_err_t app_insights_enable(void)
{
    esp_err_t err = ESP_OK;
#ifdef CONFIG_ESP_INSIGHTS_TRANSPORT_HTTPS
    esp_insights_config_t config = {
        .log_type = ESP_DIAG_LOG_TYPE_ERROR | ESP_DIAG_LOG_TYPE_WARNING | ESP_DIAG_LOG_TYPE_EVENT,
        .node_id = esp_rmaker_get_node_id(),
        .auth_key = s_insights_auth_key,
        .alloc_ext_ram = false,
    };
    err = esp_insights_init(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize ESP Insights (HTTPS): %s", esp_err_to_name(err));
        return err;
    }
#else
    esp_insights_transport_config_t transport = {
        .callbacks = {
            .init = rmaker_insights_init,
            .deinit = rmaker_insights_deinit,
            .data_send = rmaker_insights_data_send,
        },
        .userdata = NULL,
    };
    err = esp_insights_transport_register(&transport);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "Failed to register RainMaker Insights transport: %s", esp_err_to_name(err));
        return err;
    }

    esp_insights_config_t config = {
        .log_type = ESP_DIAG_LOG_TYPE_ERROR | ESP_DIAG_LOG_TYPE_WARNING | ESP_DIAG_LOG_TYPE_EVENT,
        .node_id = esp_rmaker_get_node_id(),
        .alloc_ext_ram = false,
    };
    err = esp_insights_enable(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to enable ESP Insights: %s", esp_err_to_name(err));
        return err;
    }

#ifdef CONFIG_ESP_INSIGHTS_CMD_RESP_ENABLED
    esp_insights_cmd_resp_enable();
#endif
#endif /* CONFIG_ESP_INSIGHTS_TRANSPORT_HTTPS */

    register_custom_metrics();
    app_insights_report_metrics();
    return ESP_OK;
}

void app_insights_report_metrics(void)
{
#if CONFIG_DIAG_ENABLE_METRICS
    if (!s_metrics_registered) {
        return;
    }
    bool power = app_driver_get_state();
    int brightness = (int)app_light_get_brightness();
    int hue = (int)app_light_get_hue();
    int sat = (int)app_light_get_saturation();
    int lux = app_sensors_get_lux();
    bool motion = app_sensors_get_motion();
    bool auto_mode = app_sensors_get_auto_mode();

#ifdef CONFIG_ESP_INSIGHTS_META_VERSION_10
    esp_diag_metrics_add_bool(KEY_POWER, power);
    esp_diag_metrics_add_int(KEY_BRIGHTNESS, brightness);
    esp_diag_metrics_add_int(KEY_HUE, hue);
    esp_diag_metrics_add_int(KEY_SATURATION, sat);
    esp_diag_metrics_add_int(KEY_LUX, lux);
    esp_diag_metrics_add_bool(KEY_MOTION, motion);
    esp_diag_metrics_add_bool(KEY_AUTO_MODE, auto_mode);
#else
    esp_diag_metrics_report_bool(METRIC_TAG_LIGHT, KEY_POWER, power);
    esp_diag_metrics_report_int(METRIC_TAG_LIGHT, KEY_BRIGHTNESS, brightness);
    esp_diag_metrics_report_int(METRIC_TAG_LIGHT, KEY_HUE, hue);
    esp_diag_metrics_report_int(METRIC_TAG_LIGHT, KEY_SATURATION, sat);
    esp_diag_metrics_report_int(METRIC_TAG_SENSORS, KEY_LUX, lux);
    esp_diag_metrics_report_bool(METRIC_TAG_SENSORS, KEY_MOTION, motion);
    esp_diag_metrics_report_bool(METRIC_TAG_SENSORS, KEY_AUTO_MODE, auto_mode);
#endif
#ifdef CONFIG_ESP_INSIGHTS_TRANSPORT_HTTPS
    static int s_report_count = 0;
    s_report_count++;
    if (s_report_count == 1 || (s_report_count % 2) == 0) {
        esp_insights_send_data();
    }
#endif
#endif
}

#else /* CONFIG_ESP_INSIGHTS_ENABLED */

esp_err_t app_insights_enable(void)
{
    ESP_LOGW(TAG, "ESP Insights disabled in sdkconfig");
    return ESP_OK;
}

void app_insights_report_metrics(void)
{
}

#endif /* CONFIG_ESP_INSIGHTS_ENABLED */
