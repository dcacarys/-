idf_component_register(
    SRCS http_utils.c
    INCLUDE_DIRS .
    REQUIRES esp_http_client json mbedtls lvgl__lvgl
)
