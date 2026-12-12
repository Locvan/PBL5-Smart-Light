/*
   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/

#include <stdio.h>
#include "esp_log.h"
#include "esp_pm.h"
#include "app_priv.h"

#define LIGHT_EXAMPLE_MAX_CPU_FREQ_MHZ (80)
#define LIGHT_EXAMPLE_MIN_CPU_FREQ_MHZ (10)

static const char *TAG = "app_pm";
static bool g_pm_lock_acquired = false;
static esp_pm_lock_handle_t g_pm_apb_lock = NULL;

esp_err_t app_pm_init(void)
{
    // Configure dynamic frequency scaling:
    // maximum and minimum frequencies are set to 80MHz and 10MHz,
    // automatic light sleep is enabled with tickless idle support.
    esp_pm_config_t pm_config = {
        .max_freq_mhz = LIGHT_EXAMPLE_MAX_CPU_FREQ_MHZ,
        .min_freq_mhz = LIGHT_EXAMPLE_MIN_CPU_FREQ_MHZ,
        .light_sleep_enable = true
    };
    ESP_ERROR_CHECK(esp_pm_configure(&pm_config));
    ESP_LOGI(TAG, "[PM] Initialized: Max Freq = %d MHz, Min Freq = %d MHz, Light Sleep = Enabled",
             LIGHT_EXAMPLE_MAX_CPU_FREQ_MHZ, LIGHT_EXAMPLE_MIN_CPU_FREQ_MHZ);

    if (g_pm_apb_lock == NULL) {
        if (esp_pm_lock_create(ESP_PM_APB_FREQ_MAX, 0, "l_apb", &g_pm_apb_lock) != ESP_OK) {
            ESP_LOGE(TAG, "esp pm lock l_apb create failed");
        }
    }

    return ESP_OK;
}

esp_err_t app_pm_lock_acquire(void)
{
    if (!g_pm_lock_acquired) {
        ESP_ERROR_CHECK(esp_pm_lock_acquire(g_pm_apb_lock));
        g_pm_lock_acquired = true;
        ESP_LOGI(TAG, "[PM] APB lock ACQUIRED -> CPU freq: %d MHz (Active mode for LED)", LIGHT_EXAMPLE_MAX_CPU_FREQ_MHZ);
    }
    return ESP_OK;
}

esp_err_t app_pm_lock_release(void)
{
    if (g_pm_lock_acquired) {
        ESP_ERROR_CHECK(esp_pm_lock_release(g_pm_apb_lock));
        g_pm_lock_acquired = false;
        ESP_LOGI(TAG, "[PM] APB lock RELEASED -> CPU freq drops to %d MHz (Entering Light Sleep)", LIGHT_EXAMPLE_MIN_CPU_FREQ_MHZ);
    }
    return ESP_OK;
}

void app_pm_dump_stats(void)
{
    printf("\n==================== [POWER PROFILING STATS] ====================\n");
    esp_pm_dump_locks(stdout);
    printf("=================================================================\n\n");
}

