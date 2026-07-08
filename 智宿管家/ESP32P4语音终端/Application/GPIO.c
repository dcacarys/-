/*
 * GPIO.c — GPIO Pin Control Utility implementation
 *
 * Wraps ESP-IDF driver/gpio.h with per-pin direction/state tracking
 * and reserved-pin awareness for the ESP32-P4 Function EV Board.
 *
 * All public symbols are prefixed gpio_util_ to avoid collisions
 * with driver/gpio.h (gpio_set_level, gpio_get_level, etc.).
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "GPIO.h"

#include <string.h>
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "GPIO";

/* ── per-pin tracking ── */
static gpio_pin_dir_t   s_dir[GPIO_UTIL_MAX_PIN + 1];
static gpio_pin_state_t s_state[GPIO_UTIL_MAX_PIN + 1];
static bool             s_inited = false;

/* ── reserved pin table ──
 *
 * ESP32-P4 Function EV Board — pins consumed by on-board peripherals.
 * Mark them reserved so the UI greys them out.
 *
 * Sources: bsp/esp32_p4_function_ev_board.h, schematic
 */
typedef struct {
    uint8_t     pin;
    const char *function;
} reserved_entry_t;

/*
 * Reserved pins — per ESP32-P4X Function EV Board schematic V1.7
 *
 * Pins NOT listed here are free on the expansion headers.
 *
 * Changes:
 *   - GPIO 23: was Ext Flash CS → freed (single flash), now E27 RESET
 */
static const reserved_entry_t s_reserved[] = {
    /* ── Audio Codec I2S (ES8311) ── */
    {  9, "I2S DSDIN"     },
    { 10, "I2S LRCK"      },
    { 11, "I2S ASDOUT"    },
    { 12, "I2S SCLK"      },
    { 13, "I2S MCLK"      },

    /* ── MicroSD / SD2 ── */
    { 14, "SD2 D0"        },
    { 15, "SD2 D1"        },
    { 16, "SD2 D2"        },
    { 17, "SD2 D3"        },
    { 18, "SD2 CLK"       },
    { 19, "SD2 CMD"       },

    /* ── Ethernet RMII ── */
    { 28, "RMII CRSDV"    },
    { 29, "RMII RXD0"     },
    { 30, "RMII RXD1"     },
    { 31, "PHY RSTN"      },
    { 49, "RMII TXEN"     },
    { 50, "RMII CLK"      },
    { 51, "MDC"           },
    { 52, "MDIO"          },

    /* ── WiFi/BT SDIO (SD1) ── */
    { 39, "SD1 D0"        },
    { 40, "SD1 D1"        },
    { 41, "SD1 D2"        },
    { 42, "SD1 D3"        },
    { 43, "SD1 CLK"       },
    { 44, "SD1 CMD"       },

    /* ── MSPI Flash / PSRAM (dedicated pads, not GPIOs) ── */
    /* FLASH_CS / FLASH_D / FLASH_Q / FLASH_WP / FLASH_HOLD / FLASH_CK */
    /* PSRAM_CS / PSRAM_CLK */
    /* These are dedicated MSPI pads — not accessible as GPIOs on ESP32-P4 */
    { 48, "MSPI Flash Bus"    },  /* FLASH_D pad */
    /* Note: FLASH_CS, FLASH_Q, FLASH_WP, FLASH_HOLD, FLASH_CK, PSRAM_*
     * are dedicated MSPI pads without GPIO numbers.  Only the D pad
     * appears on GPIO48.  ALL MSPI pads are untouchable. */

    /* ── Boot mode / USB / high-speed ── */
    { 34, "GPIO34 BOOTMODE" },
    { 35, "GPIO35 BOOTMODE" },
    { 36, "GPIO36 BOOTMODE" },
    { 37, "GPIO37 BOOTMODE" },
    { 38, "GPIO38 BOOTMODE" },
    /* USB_DP/DM, USB1P1, DSI_*, CSI_* — dedicated high-speed pads */

    /* ── Pin-header I2C (shared with on-board peripherals) ── */
    {  7, "ESP I2C SDA"    },
    {  8, "ESP I2C SCL"    },

    /* ── C6 module control ── */
    {  6, "C6 WAKEUP"      },
    { 54, "C6 EN"          },

    /* ── E27-EVK 4G 模组 ── */
    { 20, "E27 UART TX"   },
    { 21, "E27 UART RX"   },
    { 22, "E27 PWRKEY"    },
    { 23, "E27 RESET"     },

    /* ── Audio PA / Ethernet MDIO ── */
    { 53, "PA CTRL / MDIO" },
};

#define NUM_RESERVED (sizeof(s_reserved) / sizeof(s_reserved[0]))

/* ── mutex for direction/state arrays ── */
static SemaphoreHandle_t s_mutex = NULL;

/* ── string conversions ── */

const char *gpio_util_state_to_str(gpio_pin_state_t s)
{
    switch (s) {
    case GPIO_PIN_STATE_LOW:   return "Low";
    case GPIO_PIN_STATE_HIGH:  return "High";
    case GPIO_PIN_STATE_HIGHZ: return "Hi-Z";
    default:                   return "?";
    }
}

const char *gpio_util_dir_to_str(gpio_pin_dir_t d)
{
    switch (d) {
    case GPIO_PIN_DIR_OUTPUT:   return "Output";
    case GPIO_PIN_DIR_INPUT:    return "Input";
    case GPIO_PIN_DIR_DISABLED: return "Disabled";
    default:                    return "?";
    }
}

const char *gpio_util_pull_to_str(gpio_util_pull_t p)
{
    switch (p) {
    case GPIO_UTIL_PULL_NONE: return "None";
    case GPIO_UTIL_PULL_UP:   return "Pull-Up";
    case GPIO_UTIL_PULL_DOWN: return "Pull-Down";
    default:                  return "?";
    }
}

/* ── helpers ── */

static bool is_reserved_pin(uint8_t pin)
{
    for (size_t i = 0; i < NUM_RESERVED; i++) {
        if (s_reserved[i].pin == pin) return true;
    }
    return false;
}

static const char *reserved_function(uint8_t pin)
{
    for (size_t i = 0; i < NUM_RESERVED; i++) {
        if (s_reserved[i].pin == pin) return s_reserved[i].function;
    }
    return "Free";
}

/* ── lifecycle ── */

void gpio_util_init(void)
{
    if (s_inited) return;

    s_mutex = xSemaphoreCreateMutex();
    if (!s_mutex) {
        ESP_LOGE(TAG, "Failed to create mutex");
        return;
    }

    /* Initialise tracking arrays: all pins start disabled / high-z */
    for (int i = GPIO_UTIL_MIN_PIN; i <= GPIO_UTIL_MAX_PIN; i++) {
        s_dir[i]   = GPIO_PIN_DIR_DISABLED;
        s_state[i] = GPIO_PIN_STATE_HIGHZ;
    }

    /* Mark reserved pins so they stay grey */
    for (size_t i = 0; i < NUM_RESERVED; i++) {
        uint8_t p = s_reserved[i].pin;
        s_dir[p]   = GPIO_PIN_DIR_DISABLED;
        s_state[p] = GPIO_PIN_STATE_HIGHZ;
    }

    s_inited = true;
    ESP_LOGI(TAG, "Initialised — %u pins, %u reserved",
             GPIO_UTIL_MAX_PIN - GPIO_UTIL_MIN_PIN + 1, (unsigned)NUM_RESERVED);
}

/* ── pin control ── */

esp_err_t gpio_util_set_direction(uint8_t pin, gpio_pin_dir_t dir)
{
    if (pin > GPIO_UTIL_MAX_PIN) return ESP_ERR_INVALID_ARG;
    if (is_reserved_pin(pin)) {
        ESP_LOGW(TAG, "GPIO %u is reserved (%s) — cannot change direction",
                 pin, reserved_function(pin));
        return ESP_ERR_INVALID_ARG;
    }

    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << pin),
        .mode         = GPIO_MODE_DISABLE,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };

    switch (dir) {
    case GPIO_PIN_DIR_OUTPUT:
        cfg.mode = GPIO_MODE_OUTPUT;
        break;
    case GPIO_PIN_DIR_INPUT:
        cfg.mode = GPIO_MODE_INPUT;
        break;
    case GPIO_PIN_DIR_DISABLED:
    default:
        cfg.mode = GPIO_MODE_DISABLE;
        break;
    }

    esp_err_t ret = gpio_config(&cfg);
    if (ret == ESP_OK) {
        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            s_dir[pin]   = dir;
            s_state[pin] = (dir == GPIO_PIN_DIR_OUTPUT) ? GPIO_PIN_STATE_LOW
                           : GPIO_PIN_STATE_HIGHZ;
            xSemaphoreGive(s_mutex);
        }
        ESP_LOGI(TAG, "GPIO %u → %s", pin, gpio_util_dir_to_str(dir));
    } else {
        ESP_LOGE(TAG, "gpio_config(GPIO %u) failed: %d", pin, ret);
    }
    return ret;
}

esp_err_t gpio_util_set_level(uint8_t pin, uint8_t level)
{
    if (pin > GPIO_UTIL_MAX_PIN) return ESP_ERR_INVALID_ARG;
    if (is_reserved_pin(pin)) return ESP_ERR_INVALID_ARG;

    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) != pdTRUE)
        return ESP_ERR_TIMEOUT;

    if (s_dir[pin] != GPIO_PIN_DIR_OUTPUT) {
        xSemaphoreGive(s_mutex);
        ESP_LOGW(TAG, "GPIO %u is not an output — cannot set level", pin);
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreGive(s_mutex);

    esp_err_t ret = gpio_set_level((gpio_num_t)pin, level ? 1 : 0);
    if (ret == ESP_OK) {
        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            s_state[pin] = level ? GPIO_PIN_STATE_HIGH : GPIO_PIN_STATE_LOW;
            xSemaphoreGive(s_mutex);
        }
    }
    return ret;
}

int gpio_util_get_level(uint8_t pin)
{
    if (pin > GPIO_UTIL_MAX_PIN) return -1;
    return gpio_get_level((gpio_num_t)pin);
}

esp_err_t gpio_util_set_highz(uint8_t pin)
{
    return gpio_util_set_direction(pin, GPIO_PIN_DIR_INPUT);
}

/* ── queries ── */

bool gpio_util_is_reserved(uint8_t pin)
{
    if (pin > GPIO_UTIL_MAX_PIN) return true;
    return is_reserved_pin(pin);
}

const char *gpio_util_get_function(uint8_t pin)
{
    if (pin > GPIO_UTIL_MAX_PIN) return "Invalid";
    return reserved_function(pin);
}

void gpio_util_get_pin_info(uint8_t pin, gpio_util_pin_info_t *info)
{
    if (!info) return;
    memset(info, 0, sizeof(*info));

    if (pin > GPIO_UTIL_MAX_PIN) {
        info->pin_num = 0xFF;
        return;
    }

    info->pin_num     = pin;
    info->is_reserved = is_reserved_pin(pin);
    info->function    = reserved_function(pin);

    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        info->direction = s_dir[pin];
        info->state     = s_state[pin];
        xSemaphoreGive(s_mutex);
    }

    /* Read real HW level if input or output */
    if (info->direction == GPIO_PIN_DIR_INPUT ||
        info->direction == GPIO_PIN_DIR_OUTPUT) {
        int lvl = gpio_get_level(pin);
        if (lvl >= 0 && info->direction == GPIO_PIN_DIR_INPUT) {
            info->state = (lvl == 0) ? GPIO_PIN_STATE_LOW : GPIO_PIN_STATE_HIGH;
        }
    }

    /* Pull mode / drive strength not tracked per-pin; set defaults */
    info->pull_mode      = GPIO_UTIL_PULL_NONE;
    info->drive_strength = 0;
    info->is_input_only  = false;
}

int gpio_util_get_available_pins(uint8_t *pins, int max_pins)
{
    int count = 0;
    for (int i = GPIO_UTIL_MIN_PIN; i <= GPIO_UTIL_MAX_PIN && count < max_pins; i++) {
        if (!is_reserved_pin((uint8_t)i))
            pins[count++] = (uint8_t)i;
    }
    return count;
}

int gpio_util_get_reserved_pins(uint8_t *pins, int max_pins)
{
    int count = 0;
    for (size_t i = 0; i < NUM_RESERVED && count < max_pins; i++) {
        pins[count++] = s_reserved[i].pin;
    }
    return count;
}
