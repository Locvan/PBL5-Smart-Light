// Copyright 2017 Espressif Systems (Shanghai) PTE LTD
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

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/ledc.h"
#include "iot_led.h"
#include "led_strip.h"

#define LEDC_TIMER_PRECISION (LEDC_TIMER_13_BIT)
#define LEDC_VALUE_TO_DUTY(value) ((uint32_t)(value) * ((1 << LEDC_TIMER_PRECISION)) / (UINT16_MAX))
#define LEDC_FIXED_Q (8)
#define FLOATINT_2_FIXED(X, Q) ((int)((X) * (0x1U << (Q))))
#define FIXED_2_FLOATING(X, Q) ((int)((X) / (0x1U << (Q))))
#define GET_FIXED_INTEGER_PART(X, Q) ((X) >> (Q))
#define GET_FIXED_DECIMAL_PART(X, Q) ((X) & ((0x1U << (Q)) - 1))

#define WS2812_NUM_LEDS 8

typedef struct {
    int cur;
    int final;
    int step;
    int cycle;
    size_t num;
} ledc_fade_data_t;

typedef struct {
    ledc_fade_data_t fade_data[LEDC_CHANNEL_MAX];
    ledc_mode_t speed_mode;
    ledc_timer_t timer_num;
    esp_timer_handle_t timer_handle;
} iot_light_t;

static const char *TAG = "iot_light";
static iot_light_t *g_light_config = NULL;
static uint16_t *g_gamma_table = NULL;
static bool g_hw_timer_started = false;
static led_strip_handle_t s_led_strip = NULL;

static void iot_timer_start(void)
{
    if (g_light_config && g_light_config->timer_handle && !g_hw_timer_started) {
        esp_timer_start_periodic(g_light_config->timer_handle, DUTY_SET_CYCLE * 1000U);
        g_hw_timer_started = true;
    }
}

static void iot_timer_stop(void)
{
    if (g_light_config && g_light_config->timer_handle && g_hw_timer_started) {
        esp_timer_stop(g_light_config->timer_handle);
        g_hw_timer_started = false;
    }
}

static void gamma_table_create(uint16_t *gamma_table, float correction)
{
    float value_tmp = 0;

    /**
     * @brief gamma curve formula: y=a*x^(1/gm)
     * x in (0,(GAMMA_TABLE_SIZE-1)/GAMMA_TABLE_SIZE)
     * a = GAMMA_TABLE_SIZE
     */
    for (int i = 0; i < GAMMA_TABLE_SIZE; i++) {
        value_tmp = (float)(i) / (GAMMA_TABLE_SIZE - 1);
        value_tmp = powf(value_tmp, 1.0f / correction);
        gamma_table[i] = (uint16_t)FLOATINT_2_FIXED((value_tmp * GAMMA_TABLE_SIZE), LEDC_FIXED_Q);
    }

    if (gamma_table[255] == 0) {
        gamma_table[255] = UINT16_MAX;
    }
}

static uint32_t gamma_value_to_duty(int value)
{
    if (!g_gamma_table) {
        return 0;
    }
    uint32_t tmp_q = GET_FIXED_INTEGER_PART(value, LEDC_FIXED_Q);
    uint32_t tmp_r = GET_FIXED_DECIMAL_PART(value, LEDC_FIXED_Q);

    if (tmp_q >= GAMMA_TABLE_SIZE) {
        tmp_q = GAMMA_TABLE_SIZE - 1;
    }

    uint16_t cur = LEDC_VALUE_TO_DUTY(g_gamma_table[tmp_q]);
    uint16_t next = tmp_q < (GAMMA_TABLE_SIZE - 1) ? LEDC_VALUE_TO_DUTY(g_gamma_table[tmp_q + 1]) : cur;
    uint32_t tmp = (cur + (next - cur) * tmp_r / (0x1U << LEDC_FIXED_Q));
    return tmp;
}

static void iot_led_update_ws2812(void)
{
    if (!s_led_strip || !g_light_config) {
        return;
    }

    int r = FIXED_2_FLOATING(g_light_config->fade_data[0].cur, LEDC_FIXED_Q);
    int g = FIXED_2_FLOATING(g_light_config->fade_data[1].cur, LEDC_FIXED_Q);
    int b = FIXED_2_FLOATING(g_light_config->fade_data[2].cur, LEDC_FIXED_Q);
    int warm = FIXED_2_FLOATING(g_light_config->fade_data[3].cur, LEDC_FIXED_Q);
    int cold = FIXED_2_FLOATING(g_light_config->fade_data[4].cur, LEDC_FIXED_Q);

    if (warm > 0 || cold > 0) {
        r += warm + cold;
        g += (warm * 8 / 10) + cold;
        b += (warm * 4 / 10) + cold;
    }

    r = (r > 255) ? 255 : ((r < 0) ? 0 : r);
    g = (g > 255) ? 255 : ((g < 0) ? 0 : g);
    b = (b > 255) ? 255 : ((b < 0) ? 0 : b);

    if (r == 0 && g == 0 && b == 0) {
        led_strip_clear(s_led_strip);
    } else {
        for (int i = 0; i < WS2812_NUM_LEDS; i++) {
            led_strip_set_pixel(s_led_strip, i, (uint32_t)r, (uint32_t)g, (uint32_t)b);
        }
        led_strip_refresh(s_led_strip);
    }
}

static void fade_timercb(void *para)
{
    if (!g_light_config) {
        return;
    }

    int idle_channel_num = 0;

    for (int channel = 0; channel < LEDC_CHANNEL_MAX; channel++) {
        ledc_fade_data_t *fade_data = g_light_config->fade_data + channel;

        if (fade_data->num > 0) {
            fade_data->num--;

            if (fade_data->step) {
                fade_data->cur += fade_data->step;
            }
            if (fade_data->num == 0) {
                fade_data->cur = fade_data->final;
            }

            uint32_t duty = gamma_value_to_duty(fade_data->cur);
            ledc_set_duty(g_light_config->speed_mode, (ledc_channel_t)channel, duty);
            ledc_update_duty(g_light_config->speed_mode, (ledc_channel_t)channel);
        } else if (fade_data->cycle) {
            fade_data->num = fade_data->cycle - 1;

            if (fade_data->step) {
                fade_data->step *= -1;
                fade_data->cur  += fade_data->step;
            } else {
                fade_data->cur = (fade_data->cur == fade_data->final) ? 0 : fade_data->final;
            }

            uint32_t duty = gamma_value_to_duty(fade_data->cur);
            ledc_set_duty(g_light_config->speed_mode, (ledc_channel_t)channel, duty);
            ledc_update_duty(g_light_config->speed_mode, (ledc_channel_t)channel);
        } else {
            idle_channel_num++;
        }
    }

    iot_led_update_ws2812();

    if (idle_channel_num >= LEDC_CHANNEL_MAX) {
        iot_timer_stop();
    }
}

esp_err_t iot_led_init(ledc_timer_t timer_num, ledc_mode_t speed_mode, uint32_t freq_hz, ledc_clk_cfg_t clk_cfg, ledc_timer_bit_t duty_resolution)
{
    esp_err_t ret = ESP_OK;
    const ledc_timer_config_t ledc_time_config = {
        .speed_mode      = speed_mode,
        .duty_resolution = duty_resolution,
        .timer_num       = timer_num,
        .freq_hz         = freq_hz,
        .clk_cfg         = clk_cfg,
    };

    ret = ledc_timer_config(&ledc_time_config);
    LIGHT_ERROR_CHECK(ret != ESP_OK, ret, "LEDC timer configuration");

    if (g_gamma_table == NULL) {
        /* g_gamma_table[GAMMA_TABLE_SIZE] must be 0 */
        g_gamma_table = calloc(GAMMA_TABLE_SIZE + 1, sizeof(uint16_t));
        gamma_table_create(g_gamma_table, GAMMA_CORRECTION);
    } else {
        ESP_LOGE(TAG, "gamma_table has been initialized");
    }

    if (g_light_config == NULL) {
        g_light_config = calloc(1, sizeof(iot_light_t));
        g_light_config->timer_num  = timer_num;
        g_light_config->speed_mode = speed_mode;

        esp_timer_create_args_t timer_args = {
            .callback = fade_timercb,
            .arg = NULL,
            .dispatch_method = ESP_TIMER_TASK,
            .name = "fade_timer",
        };
        esp_timer_create(&timer_args, &g_light_config->timer_handle);
    } else {
        ESP_LOGE(TAG, "g_light_config has been initialized");
    }

    return ESP_OK;
}

esp_err_t iot_led_deinit(void)
{
    if (g_hw_timer_started) {
        iot_timer_stop();
    }

    if (s_led_strip) {
        led_strip_clear(s_led_strip);
        led_strip_del(s_led_strip);
        s_led_strip = NULL;
    }

    if (g_light_config) {
        if (g_light_config->timer_handle) {
            esp_timer_delete(g_light_config->timer_handle);
        }
        free(g_light_config);
        g_light_config = NULL;
    }

    if (g_gamma_table) {
        free(g_gamma_table);
        g_gamma_table = NULL;
    }

    return ESP_OK;
}

esp_err_t iot_led_regist_channel(ledc_channel_t channel, gpio_num_t gpio_num)
{
    esp_err_t ret = ESP_OK;
    LIGHT_ERROR_CHECK(g_light_config == NULL, ESP_ERR_INVALID_ARG, "iot_led_init() must be called first");

    const ledc_channel_config_t ledc_ch_config = {
        .gpio_num   = gpio_num,
        .channel    = channel,
        .intr_type  = LEDC_INTR_DISABLE,
        .speed_mode = g_light_config->speed_mode,
        .timer_sel  = g_light_config->timer_num,
        .duty       = 0,
        .hpoint     = 0,
    };

    ret = ledc_channel_config(&ledc_ch_config);
    LIGHT_ERROR_CHECK(ret != ESP_OK, ret, "LEDC channel configuration");

    /* Initialize WS2812 RGB LED strip on the first registered channel (Red pin / GPIO 3) */
    if (channel == LEDC_CHANNEL_0 && s_led_strip == NULL) {
        gpio_reset_pin(gpio_num);
        led_strip_config_t strip_config = {
            .strip_gpio_num = gpio_num,
            .max_leds = WS2812_NUM_LEDS,
            .led_model = LED_MODEL_WS2812,
            .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
            .flags = {
                .invert_out = false,
            }
        };
        led_strip_rmt_config_t rmt_config = {
            .clk_src = RMT_CLK_SRC_DEFAULT,
            .resolution_hz = 10 * 1000 * 1000,
            .flags = {
                .with_dma = false,
            }
        };
        esp_err_t strip_err = led_strip_new_rmt_device(&strip_config, &rmt_config, &s_led_strip);
        if (strip_err == ESP_OK) {
            ESP_LOGI(TAG, "WS2812 LED strip initialized on GPIO %d (%d LEDs)", gpio_num, WS2812_NUM_LEDS);
            led_strip_clear(s_led_strip);
        } else {
            ESP_LOGW(TAG, "Failed to initialize WS2812 LED strip: %s", esp_err_to_name(strip_err));
        }
    }

    return ESP_OK;
}

esp_err_t iot_led_get_channel(ledc_channel_t channel, uint8_t *dst)
{
    LIGHT_ERROR_CHECK(g_light_config == NULL, ESP_ERR_INVALID_ARG, "iot_led_init() must be called first");
    LIGHT_ERROR_CHECK(dst == NULL, ESP_ERR_INVALID_ARG, "dst should not be NULL");
    int cur = g_light_config->fade_data[channel].cur;
    *dst = FIXED_2_FLOATING(cur, LEDC_FIXED_Q);
    return ESP_OK;
}

esp_err_t iot_led_set_channel(ledc_channel_t channel, uint8_t value, uint32_t fade_ms)
{
    LIGHT_ERROR_CHECK(g_light_config == NULL, ESP_ERR_INVALID_ARG, "iot_led_init() must be called first");
    ledc_fade_data_t *fade_data = g_light_config->fade_data + channel;

    fade_data->final = FLOATINT_2_FIXED(value, LEDC_FIXED_Q);

    if (fade_ms < DUTY_SET_CYCLE) {
        fade_data->num = 1;
    } else {
        fade_data->num   = fade_ms / DUTY_SET_CYCLE;
    }

    fade_data->step  = abs(fade_data->cur - fade_data->final) / (fade_data->num > 0 ? fade_data->num : 1);

    if (fade_data->cur > fade_data->final) {
        fade_data->step *= -1;
    }

    if (fade_data->cycle != 0) {
        fade_data->cycle = 0;
    }

    if (!g_hw_timer_started) {
        iot_timer_start();
    }

    return ESP_OK;
}

esp_err_t iot_led_start_blink(ledc_channel_t channel, uint8_t value, uint32_t period_ms, bool fade_flag)
{
    LIGHT_ERROR_CHECK(g_light_config == NULL, ESP_ERR_INVALID_ARG, "iot_led_init() must be called first");
    ledc_fade_data_t *fade_data = g_light_config->fade_data + channel;

    fade_data->final = fade_data->cur = FLOATINT_2_FIXED(value, LEDC_FIXED_Q);
    fade_data->cycle = period_ms / 2 / DUTY_SET_CYCLE;
    fade_data->num = (fade_flag) ? period_ms / 2 / DUTY_SET_CYCLE : 0;
    fade_data->step  = (fade_flag && fade_data->num > 0) ? (fade_data->cur / (int)fade_data->num * -1) : 0;

    if (!g_hw_timer_started) {
        iot_timer_start();
    }

    return ESP_OK;
}

esp_err_t iot_led_stop_blink(ledc_channel_t channel)
{
    LIGHT_ERROR_CHECK(g_light_config == NULL, ESP_ERR_INVALID_ARG, "iot_led_init() must be called first");
    ledc_fade_data_t *fade_data = g_light_config->fade_data + channel;
    fade_data->cycle = fade_data->num = 0;

    return ESP_OK;
}

esp_err_t iot_led_set_gamma_table(const uint16_t gamma_table[GAMMA_TABLE_SIZE])
{
    LIGHT_ERROR_CHECK(g_gamma_table == NULL, ESP_ERR_INVALID_ARG, "iot_led_init() must be called first");
    memcpy(g_gamma_table, gamma_table, GAMMA_TABLE_SIZE * sizeof(uint16_t));
    return ESP_OK;
}

esp_err_t iot_led_set_ws2812_pixels(const uint8_t pixels[][3], size_t num_leds)
{
    if (!s_led_strip || !pixels) {
        return ESP_ERR_INVALID_STATE;
    }
    if (g_hw_timer_started) {
        iot_timer_stop();
    }
    size_t count = (num_leds < WS2812_NUM_LEDS) ? num_leds : WS2812_NUM_LEDS;
    for (size_t i = 0; i < count; i++) {
        led_strip_set_pixel(s_led_strip, i, pixels[i][0], pixels[i][1], pixels[i][2]);
    }
    return led_strip_refresh(s_led_strip);
}
