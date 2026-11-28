#pragma once

#include "esp_err.h"

typedef enum {
    BATTERY_LED_OFF = 0,
    BATTERY_LED_NORMAL,
    BATTERY_LED_LOW,
    BATTERY_LED_CHARGING,
    BATTERY_LED_FAULT
} battery_led_state_t;

// Initialize the two battery LEDs and turn them off.
esp_err_t battery_led_init(void);

// Update both battery indicators.
esp_err_t battery_led_update(
    battery_led_state_t drive_state,
    battery_led_state_t logic_state
);