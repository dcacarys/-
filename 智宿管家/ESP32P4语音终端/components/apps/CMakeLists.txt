set(APPS_DIR ./)
# Glob collects all .c/.cpp in subdirs including memory_monitor
file(GLOB_RECURSE APPS_C_SRCS ${APPS_DIR}/*.c)
file(GLOB_RECURSE APPS_CPP_SRCS ${APPS_DIR}/*.cpp)

# CAMERA TEMP DISABLE:
# Exclude only the camera app sources during ESP-SR integration. This keeps the
# camera files in the project and makes restore simple: uncomment Camera in
# apps.h/main.cpp, then comment out the two FILTER lines below.
list(FILTER APPS_C_SRCS EXCLUDE REGEX ".*[/\\\\]camera[/\\\\].*")
list(FILTER APPS_CPP_SRCS EXCLUDE REGEX ".*[/\\\\]camera[/\\\\].*")

list(APPEND APPS_C_SRCS ${APPS_DIR}/k230_face/assets/img_app_k230_face.c)
list(APPEND APPS_CPP_SRCS ${APPS_DIR}/k230_face/K230Face.cpp)
list(REMOVE_DUPLICATES APPS_C_SRCS)
list(REMOVE_DUPLICATES APPS_CPP_SRCS)

idf_component_register(
    SRCS ${APPS_C_SRCS} ${APPS_CPP_SRCS}
    INCLUDE_DIRS ${APPS_DIR}
    REQUIRES lvgl__lvgl esp_lvgl_adapter esp_event esp_wifi nvs_flash esp_mm spiffs spi_flash esp-brookesia bsp_extra esp32_p4_function_ev_board_noglib espressif__esp_lcd_touch_gt911 Application chmorgan__esp-audio-player chmorgan__esp-file-iterator wifi_manager http_utils mbedtls cjk_font esp_driver_jpeg driver)

target_compile_options(
    ${COMPONENT_LIB}
    PRIVATE
    $<$<COMPILE_LANGUAGE:C>:
        -Wno-format
        -Wno-incompatible-pointer-types
        -Wno-int-conversion
    >
    $<$<COMPILE_LANGUAGE:CXX>:
        -Wno-format
        -Wno-conversion-null
        -Wno-attributes
        -Wno-write-strings
    >
    -DLV_LVGL_H_INCLUDE_SIMPLE
)
