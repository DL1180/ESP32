#include "io_ultrasonic.h"
#include "io_i2c.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include <string.h>

static const char *TAG = "io_ultrasonic";

#define PIN_ECHO                  4
#define PIN_S0                    7
#define PIN_S1                    8
#define PIN_S2                    9

#define MCP23008_ADDR             0x20
#define MCP23008_IODIR            0x00
#define MCP23008_OLAT             0x0A

// HC-SR04 timing. One sensor fires per slot, never all eight together.
#define SENSOR_INTERVAL_US       65000LL
#define ECHO_TIMEOUT_US          30000LL
#define READING_MAX_AGE_US      1000000LL
#define MIN_DISTANCE_M           0.02f
#define MAX_DISTANCE_M           4.0f

// Array index 0 = physical sensor 1.
static const uint8_t mux_channel[ULTRASONIC_SENSOR_COUNT] = {
    3, 2, 1, 0, 7, 6, 5, 4
};

static ultrasonic_reading_t readings[ULTRASONIC_SENSOR_COUNT];
static bool initialized = false;
static bool isr_service_installed = false;
static bool echo_handler_added = false;
static bool waiting_for_echo = false;
static uint8_t next_sensor = 0;
static uint8_t active_sensor = 0;
static int64_t next_trigger_us = 0;
static int64_t echo_deadline_us = 0;

// Shared between the GPIO interrupt and the task.
static portMUX_TYPE echo_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile bool capture_enabled = false;
static volatile bool rise_seen = false;
static volatile bool echo_complete = false;
static volatile int64_t echo_rise_us = 0;
static volatile int64_t echo_fall_us = 0;

static void echo_isr(void *arg)
{
    (void)arg;
    int level = gpio_get_level(PIN_ECHO);
    int64_t now_us = esp_timer_get_time();

    portENTER_CRITICAL_ISR(&echo_lock);
    if (capture_enabled) {
        if (level && !rise_seen) {
            echo_rise_us = now_us;
            rise_seen = true;
        } else if (!level && rise_seen) {
            echo_fall_us = now_us;
            echo_complete = true;
            capture_enabled = false;
        }
    }
    portEXIT_CRITICAL_ISR(&echo_lock);
}

static void stop_capture(void)
{
    gpio_intr_disable(PIN_ECHO);
    portENTER_CRITICAL(&echo_lock);
    capture_enabled = false;
    portEXIT_CRITICAL(&echo_lock);
    waiting_for_echo = false;
}

static void stop_on_i2c_error(esp_err_t err)
{
    stop_capture();
    initialized = false;
    for (int i = 0; i < ULTRASONIC_SENSOR_COUNT; i++) {
        readings[i].valid = false;
    }
    // Do not continue firing if the expander's output state is uncertain.
    ESP_LOGE(TAG, "I2C error: %s; reinitialize after fixing the bus",
             esp_err_to_name(err));
}

esp_err_t io_ultrasonic_init(void)
{
    if (initialized) return ESP_OK;

    memset(readings, 0, sizeof(readings));

    // Load LOW before making the expander pins outputs.
    esp_err_t err = io_i2c_write_reg(MCP23008_ADDR, MCP23008_OLAT, 0);
    if (err != ESP_OK) return err;
    err = io_i2c_write_reg(MCP23008_ADDR, MCP23008_IODIR, 0);
    if (err != ESP_OK) return err;

    gpio_config_t out_cfg = {
        .pin_bit_mask = (1ULL << PIN_S0) | (1ULL << PIN_S1) |
                        (1ULL << PIN_S2),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    err = gpio_config(&out_cfg);
    if (err != ESP_OK) return err;

    gpio_config_t in_cfg = {
        .pin_bit_mask = (1ULL << PIN_ECHO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    err = gpio_config(&in_cfg);
    if (err != ESP_OK) return err;

    // This version installs a normal (not IRAM-only) GPIO ISR service.
    // If your application already installs one, coordinate its ownership
    // before integrating this module instead of installing it twice.
    if (!isr_service_installed) {
        err = gpio_install_isr_service(0);
        if (err != ESP_OK) return err;
        isr_service_installed = true;
    }
    if (!echo_handler_added) {
        err = gpio_isr_handler_add(PIN_ECHO, echo_isr, NULL);
        if (err != ESP_OK) return err;
        echo_handler_added = true;
    }
    err = gpio_set_intr_type(PIN_ECHO, GPIO_INTR_ANYEDGE);
    if (err != ESP_OK) return err;
    stop_capture();

    next_sensor = 0;
    next_trigger_us = 0;
    initialized = true;
    return ESP_OK;
}

void io_ultrasonic_update(void)
{
    if (!initialized) return;

    int64_t now_us = esp_timer_get_time();

    if (waiting_for_echo) {
        bool complete;
        int64_t rise_us, fall_us;
        portENTER_CRITICAL(&echo_lock);
        complete = echo_complete;
        rise_us = echo_rise_us;
        fall_us = echo_fall_us;
        portEXIT_CRITICAL(&echo_lock);

        if (!complete && now_us < echo_deadline_us) return;
        stop_capture();

        // A timeout is an invalid reading, not a zero-distance obstacle
        // and not proof that the path is clear.
        readings[active_sensor].valid = false;
        if (complete && fall_us <= echo_deadline_us && fall_us > rise_us) {
            int64_t width_us = fall_us - rise_us;
            // Distance = round-trip time x speed of sound / 2.
            float distance_m = width_us * 0.0001715f;
            if (distance_m >= MIN_DISTANCE_M && distance_m <= MAX_DISTANCE_M) {
                readings[active_sensor].distance_m = distance_m;
                readings[active_sensor].measured_us = fall_us;
                readings[active_sensor].valid = true;
            }
        }
    }

    if (now_us < next_trigger_us) return;

    active_sensor = next_sensor;
    next_sensor = (next_sensor + 1) % ULTRASONIC_SENSOR_COUNT;
    // Keep the previous reading until this measurement finishes.
    uint8_t channel = mux_channel[active_sensor];
    gpio_set_level(PIN_S0, channel & 1);
    gpio_set_level(PIN_S1, (channel >> 1) & 1);
    gpio_set_level(PIN_S2, (channel >> 2) & 1);
    esp_rom_delay_us(5);

    // Skip a channel that is already HIGH before its trigger.
    next_trigger_us = esp_timer_get_time() + SENSOR_INTERVAL_US;
    if (gpio_get_level(PIN_ECHO)) {
        readings[active_sensor].valid = false;
        return;
    }

    portENTER_CRITICAL(&echo_lock);
    echo_rise_us = 0;
    echo_fall_us = 0;
    rise_seen = false;
    echo_complete = false;
    capture_enabled = true;
    portEXIT_CRITICAL(&echo_lock);
    if (gpio_intr_enable(PIN_ECHO) != ESP_OK) {
        readings[active_sensor].valid = false;
        stop_capture();
        return;
    }

    int64_t trigger_start_us = esp_timer_get_time();
    echo_deadline_us = trigger_start_us + ECHO_TIMEOUT_US;
    waiting_for_echo = true;

    // GP7 triggers sensor 1, GP6 sensor 2, ... GP0 sensor 8.
    uint8_t trigger = (uint8_t)(1U << (7 - active_sensor));
    esp_err_t err = io_i2c_write_reg(MCP23008_ADDR, MCP23008_OLAT, trigger);
    if (err == ESP_OK) {
        // At least 10 us HIGH. I2C transfer time makes the real pulse longer.
        esp_rom_delay_us(10);
    }

    // Always attempt to clear TRIG, even if the HIGH write failed.
    esp_err_t clear_err = io_i2c_write_reg(MCP23008_ADDR, MCP23008_OLAT, 0);
    // Leave the full quiet interval after the attempted trigger ends.
    next_trigger_us = esp_timer_get_time() + SENSOR_INTERVAL_US;
    if (err != ESP_OK || clear_err != ESP_OK) {
        stop_on_i2c_error(err != ESP_OK ? err : clear_err);
    }
}

bool io_ultrasonic_get(uint8_t sensor_index, ultrasonic_reading_t *out)
{
    if (sensor_index >= ULTRASONIC_SENSOR_COUNT || !out) return false;

    *out = readings[sensor_index];
    if (!initialized ||
        esp_timer_get_time() - out->measured_us >= READING_MAX_AGE_US) {
        out->valid = false;
    }
    return true;
}


bool io_ultrasonic_is_ready(void)
{
    return initialized;
}
