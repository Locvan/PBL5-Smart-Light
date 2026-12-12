set(srcs "app_main.c"
                    "app_pm.c"
                    "app_driver.c"
                    "app_sensors.c"
                    "app_insights.c")
set(include_dirs "include")
set(DEVELOPMENT_BOARD "board_esp32c3_devkitc.h")

idf_component_register(SRCS "${srcs}"
                    INCLUDE_DIRS "${include_dirs}"
                    REQUIRES light_driver button app_storage app_wifi esp_rainmaker esp_schedule esp_insights esp_diagnostics nvs_flash esp_wifi esp_event esp_netif esp_pm esp_driver_i2c esp_driver_gpio esp_timer)

target_add_binary_data(${COMPONENT_TARGET} "server.crt" TEXT)

idf_build_set_property(COMPILE_DEFINITIONS "-DDEVELOPMENT_BOARD=\"${DEVELOPMENT_BOARD}\"" APPEND)
