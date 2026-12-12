idf_component_register(SRCS "light_driver.c" "iot_led.c"
                    INCLUDE_DIRS "." "include"
                    REQUIRES app_storage driver esp_driver_ledc esp_driver_gpio esp_timer led_strip esp_driver_rmt
)
