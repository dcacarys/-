/*
 * GPIO.h — GPIO Pin Control Utility
 *
 * Provides a unified API for GPIO pin configuration, state control,
 * and property queries on the ESP32-P4 Function EV Board.
 *
 * Reserved pins (used by board peripherals) are tracked so the UI
 * can grey them out.
 *
 * NOTE: All identifiers are prefixed with gpio_util_ to avoid
 * conflicts with ESP-IDF driver/gpio.h (gpio_set_level, etc.).
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef GPIO_UTIL_H
#define GPIO_UTIL_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ── GPIO pin state ── */
typedef enum {
    GPIO_PIN_STATE_LOW   = 0,   /* output low  (0 V)   */
    GPIO_PIN_STATE_HIGH  = 1,   /* output high (3.3 V) */
    GPIO_PIN_STATE_HIGHZ = 2,   /* high-impedance (input / disabled) */
} gpio_pin_state_t;

/* ── GPIO pin direction ── */
typedef enum {
    GPIO_PIN_DIR_OUTPUT   = 0,
    GPIO_PIN_DIR_INPUT    = 1,
    GPIO_PIN_DIR_DISABLED = 2,
} gpio_pin_dir_t;

/* ── GPIO pull mode ── */
typedef enum {
    GPIO_UTIL_PULL_NONE = 0,
    GPIO_UTIL_PULL_UP   = 1,
    GPIO_UTIL_PULL_DOWN = 2,
} gpio_util_pull_t;

/* ── GPIO pin information ── */
typedef struct {
    uint8_t          pin_num;        /* GPIO number (0–53 for ESP32-P4) */
    gpio_pin_dir_t   direction;      /* current direction      */
    gpio_pin_state_t state;          /* current output/input state */
    bool             is_reserved;    /* used by board peripheral */
    const char      *function;       /* e.g. "MIPI DSI D0", "Free" */
    gpio_util_pull_t pull_mode;      /* pull-up / pull-down / none */
    int              drive_strength; /* 0–3 (ESP-IDF scale)        */
    bool             is_input_only;  /* pin is input-only (e.g. GPIO 46 on some chips) */
} gpio_util_pin_info_t;

/* ── Maximum GPIO number (ESP32-P4 has GPIO 0–53) ── */
#define GPIO_UTIL_MAX_PIN  53
#define GPIO_UTIL_MIN_PIN  0

/* ── Lifecycle ── */
/**
 * @brief Initialise the GPIO utility module.
 *
 * Scans reserved pins from board configuration and sets up internal
 * tracking.  Call once at startup.
 */
void gpio_util_init(void);

/* ── Pin control ── */
/**
 * @brief Configure GPIO pin direction.
 *
 * @param pin  GPIO number
 * @param dir  desired direction (output / input / disabled)
 * @return ESP_OK on success, ESP_ERR_INVALID_ARG if pin is reserved
 */
esp_err_t gpio_util_set_direction(uint8_t pin, gpio_pin_dir_t dir);

/**
 * @brief Set output level (only valid when direction == OUTPUT).
 *
 * @param pin   GPIO number
 * @param level 0 = low, 1 = high
 * @return ESP_OK on success
 */
esp_err_t gpio_util_set_level(uint8_t pin, uint8_t level);

/**
 * @brief Read the current logic level of a pin.
 *
 * @param pin  GPIO number
 * @return 0 or 1 on success, -1 on error
 */
int gpio_util_get_level(uint8_t pin);

/**
 * @brief Set high-impedance mode (disables output, sets input).
 */
esp_err_t gpio_util_set_highz(uint8_t pin);

/* ── Pin queries ── */
bool        gpio_util_is_reserved(uint8_t pin);
const char *gpio_util_get_function(uint8_t pin);

/**
 * @brief Fill a gpio_util_pin_info_t structure for the given pin.
 */
void gpio_util_get_pin_info(uint8_t pin, gpio_util_pin_info_t *info);

/**
 * @brief Fill `pins[]` with all GPIO numbers that are NOT reserved.
 *
 * @param pins     output buffer
 * @param max_pins size of buffer
 * @return number of pins written
 */
int gpio_util_get_available_pins(uint8_t *pins, int max_pins);

/**
 * @brief Fill `pins[]` with GPIO numbers that ARE reserved (in use).
 */
int gpio_util_get_reserved_pins(uint8_t *pins, int max_pins);

/* ── Helpers ── */
const char *gpio_util_state_to_str(gpio_pin_state_t s);
const char *gpio_util_dir_to_str(gpio_pin_dir_t d);
const char *gpio_util_pull_to_str(gpio_util_pull_t p);

#ifdef __cplusplus
}
#endif

#endif /* GPIO_UTIL_H */
