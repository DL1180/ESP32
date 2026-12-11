#include "io_ultrasonic.h"
#include "ultrasonic_echo.h"
#include "io_i2c.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "esp_log.h"
#include <string.h>

#define PIN_ECHO         GPIO_NUM_4
#define PIN_S0           GPIO_NUM_7
#define PIN_S1           GPIO_NUM_8
#define PIN_S2           GPIO_NUM_9
#define MCP_ADDR         I2C_ADDR_MCP23008
#define MCP_IODIR        0x00
#define MCP_OLAT         0x0A
#define QUIET_US         65000LL
#define ECHO_TIMEOUT_US  30000LL
#define MAX_AGE_US     1000000LL

// Actual Mainboard wiring: US1->channel 3, ... US8->channel 4.
// MCP23008 GP7 triggers US1, down to GP0 for US8.
static const uint8_t channels[ULTRASONIC_SENSOR_COUNT] = {
    3, 2, 1, 0, 7, 6, 5, 4
};
static ultrasonic_reading_t readings[ULTRASONIC_SENSOR_COUNT];
static bool ready, waiting;
static uint8_t next_sensor, active_sensor;
static int64_t next_trigger, echo_deadline;

static void fail(esp_err_t err)
{
    ultrasonic_echo_stop();
    waiting = ready = false;
    for (int i = 0; i < ULTRASONIC_SENSOR_COUNT; i++)
        readings[i].valid = false;
    ESP_LOGE("ultrasonic", "Sensor I/O error %s; reinitialize after fixing hardware",
             esp_err_to_name(err));
}

esp_err_t io_ultrasonic_init(void)
{
    if (ready) return ESP_OK;
    memset(readings, 0, sizeof(readings));

    // Ensure every TRIG pin starts LOW before enabling MCP outputs.
    esp_err_t err = io_i2c_write_reg(MCP_ADDR, MCP_OLAT, 0);
    if (err != ESP_OK) return err;
    err = io_i2c_write_reg(MCP_ADDR, MCP_IODIR, 0);
    if (err != ESP_OK) return err;

    const gpio_config_t mux = {
        .pin_bit_mask = (1ULL << PIN_S0) | (1ULL << PIN_S1) |
                        (1ULL << PIN_S2),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    err = gpio_config(&mux);
    if (err != ESP_OK) return err;
    err = ultrasonic_echo_init();
    if (err != ESP_OK) return err;

    waiting = false;
    next_sensor = 0;
    next_trigger = 0;
    ready = true;
    return ESP_OK;
}

static void finish_measurement(int64_t now)
{
    int64_t rise, fall;
    bool complete = ultrasonic_echo_result(&rise, &fall);
    if (!complete && now < echo_deadline) return;

    ultrasonic_echo_stop();
    waiting = false;
    readings[active_sensor].valid = false; // Timeout is not a clear path.

    if (complete && fall > rise && fall <= echo_deadline) {
        float meters = (fall - rise) * 0.0001715f;
        if (meters >= ULTRASONIC_MIN_DISTANCE_M &&
            meters <= ULTRASONIC_MAX_DISTANCE_M) {
            readings[active_sensor].distance_m = meters;
            readings[active_sensor].measured_us = fall;
            readings[active_sensor].valid = true;
        }
    }
}

static void trigger_sensor(void)
{
    active_sensor = next_sensor;
    next_sensor = (next_sensor + 1) % ULTRASONIC_SENSOR_COUNT;

    uint8_t ch = channels[active_sensor];
    esp_err_t err = gpio_set_level(PIN_S0, ch & 1);
    if (err == ESP_OK) err = gpio_set_level(PIN_S1, (ch >> 1) & 1);
    if (err == ESP_OK) err = gpio_set_level(PIN_S2, (ch >> 2) & 1);
    if (err != ESP_OK) {
        fail(err);
        return;
    }
    esp_rom_delay_us(5);

    next_trigger = esp_timer_get_time() + QUIET_US;
    if (gpio_get_level(PIN_ECHO)) {
        readings[active_sensor].valid = false;
        return;
    }
    err = ultrasonic_echo_start();
    if (err != ESP_OK) {
        fail(err);
        return;
    }

    echo_deadline = esp_timer_get_time() + ECHO_TIMEOUT_US;
    waiting = true;

    uint8_t bit = (uint8_t)(1U << (7 - active_sensor));
    err = io_i2c_write_reg(MCP_ADDR, MCP_OLAT, bit);
    if (err == ESP_OK) esp_rom_delay_us(10);
    // Clear output even when HIGH write fails; do not keep firing on I2C error.
    esp_err_t clear_err = io_i2c_write_reg(MCP_ADDR, MCP_OLAT, 0);
    next_trigger = esp_timer_get_time() + QUIET_US;
    if (err != ESP_OK || clear_err != ESP_OK)
        fail(err != ESP_OK ? err : clear_err);
}

void io_ultrasonic_update(void)
{
    if (!ready) return;
    int64_t now = esp_timer_get_time();
    if (waiting) {
        finish_measurement(now);
        if (waiting) return;
    }
    if (now >= next_trigger) trigger_sensor();
}

bool io_ultrasonic_get(uint8_t index, ultrasonic_reading_t *out)
{
    if (index >= ULTRASONIC_SENSOR_COUNT || !out) return false;
    *out = readings[index];
    if (!ready || esp_timer_get_time() - out->measured_us >= MAX_AGE_US)
        out->valid = false;
    return true;
}

bool io_ultrasonic_is_ready(void)
{
    return ready;
}
