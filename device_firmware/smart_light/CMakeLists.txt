cmake_minimum_required(VERSION 3.16)

add_compile_options(-fdiagnostics-color=always)

# Add common application components
set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/../components/light_driver
                        ${CMAKE_CURRENT_LIST_DIR}/../components/button
                        ${CMAKE_CURRENT_LIST_DIR}/../components/app_storage
                        ${CMAKE_CURRENT_LIST_DIR}/../components/app_wifi
                        )

set(PROJECT_VER "1.1")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(smart_light_pbl5)
