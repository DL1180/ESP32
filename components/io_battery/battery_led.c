#include "battery_led.h"

#include <stddef.h>
#include <stdint.h>

#include "led_strip.h"

#define BATTERY_LED_GPIO     38
#define BATTERY_LED_COUNT    2
#define DRIVE_LED_INDEX      0
#define LOGIC_LED_INDEX      1

typedef struct {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
} battery_led_color_t;

// Use low brightness for the status indicators.
static const battery_led_color_t state_colors[] = {
    [BATTERY_LED_OFF]      = {  0,  0,  0 },
    [BATTERY_LED_NORMAL]   = {  0, 32,  0 },
    [BATTERY_LED_LOW]      = { 32, 12,  0 },
    [BATTERY_LED_CHARGING] = {  0,  0, 32 },
    [BATTERY_LED_FAULT]    = { 32,  0,  0 }
};

static led_strip_handle_t battery_strip = NULL;

esp_err_t battery_led_init(void)
{
    if (battery_strip != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    led_strip_config_t strip_config = {
        .strip_gpio_num = BATTERY_LED_GPIO,
        .max_leds = BATTERY_LED_COUNT,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB
    };

    led_strip_rmt_config_t rmt_config = {
        .resolution_hz = 10000000
    };

    led_strip_handle_t strip = NULL;
    esp_err_t err = led_strip_new_rmt_device(
        &strip_config, &rmt_config, &strip
    );

    if (err != ESP_OK) {
        return err;
    }

    err = led_strip_clear(strip);
    if (err != ESP_OK) {
        led_strip_del(strip);
        return err;
    }

    battery_strip = strip;
    return ESP_OK;
}

esp_err_t battery_led_update(
    battery_led_state_t drive_state,
    battery_led_state_t logic_state)
{
    if (battery_strip == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if ((unsigned)drive_state > BATTERY_LED_FAULT ||
        (unsigned)logic_state > BATTERY_LED_FAULT) {
        return ESP_ERR_INVALID_ARG;
    }

    battery_led_color_t drive = state_colors[drive_state];
    battery_led_color_t logic = state_colors[logic_state];

    esp_err_t err = led_strip_set_pixel(
        battery_strip, DRIVE_LED_INDEX,
        drive.red, drive.green, drive.blue
    );

    if (err != ESP_OK) {
        return err;
    }

    err = led_strip_set_pixel(
        battery_strip, LOGIC_LED_INDEX,
        logic.red, logic.green, logic.blue
    );

    if (err != ESP_OK) {
        return err;
    }

    // Send both colors to the LED chain together.
    return led_strip_refresh(battery_strip);
}