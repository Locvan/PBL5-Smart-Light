#ifndef __APP_INSIGHTS_H__
#define __APP_INSIGHTS_H__

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Enable ESP Insights over RainMaker MQTT and register Smart Light metrics.
 */
esp_err_t app_insights_enable(void);

/**
 * @brief Report current light and sensor metrics to ESP Insights.
 */
void app_insights_report_metrics(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_INSIGHTS_H__ */
