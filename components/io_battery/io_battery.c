#include "io_battery.h"
#include "io_i2c.h"
#include "io_shiftreg.h"

#include <stddef.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// ADS1115 registers
#define ADS1115_CONVERSION_REG  0x00
#define ADS1115_CONFIG_REG      0x01

// Single-shot conversion at 128 samples/s.
// PGA = ±4.096 V, so LSB = 125 µV.
#define ADS1115_AIN0_CONFIG     0xC383  // Logic battery
#define ADS1115_AIN1_CONFIG     0xD383  // Drive battery
#define ADS1115_WAIT_MS         15

static battery_status_t latest_status;
static portMUX_TYPE status_lock = portMUX_INITIALIZER_UNLOCKED;

static esp_err_t read_adc_code(uint16_t config, int16_t *code)
{
    // Select the ADC input and start one conversion.
    esp_err_t err = io_i2c_write_reg16(
        I2C_ADDR_SOC_MON, ADS1115_CONFIG_REG, config
    );
    if (err != ESP_OK) {
        return err;
    }

    // Allow the conversion to finish, accounting for tick rounding.
    vTaskDelay(pdMS_TO_TICKS(ADS1115_WAIT_MS) + 1);

    uint16_t raw;
    err = io_i2c_read_reg16(
        I2C_ADDR_SOC_MON, ADS1115_CONVERSION_REG, &raw
    );
    if (err == ESP_OK) {
        *code = (int16_t)raw;
    }

    return err;
}

esp_err_t read_batteries(float *pack, float *cell)
{
    if (pack == NULL || cell == NULL || pack == cell) {
        return ESP_ERR_INVALID_ARG;
    }

    int16_t code0;
    esp_err_t err = read_adc_code(ADS1115_AIN0_CONFIG, &code0);
    if (err != ESP_OK) {
        return err;
    }

    int16_t code1;
    err = read_adc_code(ADS1115_AIN1_CONFIG, &code1);
    if (err != ESP_OK) {
        return err;
    }

    // Logic battery on AIN0: 100 kΩ top, 330 kΩ bottom.
    float v_ain0 = (code0 / 32768.0f) * 4.096f;
    float v_cell = v_ain0 * (430.0f / 330.0f);

    // Drive battery on AIN1: 100 kΩ top, 13 kΩ bottom.
    float v_ain1 = (code1 / 32768.0f) * 4.096f;
    float v_pack = v_ain1 * (113.0f / 13.0f);

    // Update both outputs after both readings succeed.
    *pack = v_pack;
    *cell = v_cell;

    return ESP_OK;
}

static void save_battery_status(battery_status_t status)
{
    portENTER_CRITICAL(&status_lock);
    latest_status = status;
    portEXIT_CRITICAL(&status_lock);
}

void io_battery_init(void)
{
    battery_status_t status = {
        .logic_soc = BATTERY_SOC_UNKNOWN,
        .drive_soc = BATTERY_SOC_UNKNOWN,
    };

    save_battery_status(status);
}

esp_err_t io_battery_update(uint16_t shift_bits)
{
    // Read the active-low charger outputs from the input snapshot.
    bool pg_low = (shift_bits & (1U << SR_PG)) == 0;
    bool stat1_low = (shift_bits & (1U << SR_STAT1)) == 0;
    bool stat2_low = (shift_bits & (1U << SR_STAT2)) == 0;

    battery_status_t status = {
        .logic_soc = BATTERY_SOC_UNKNOWN,
        .drive_soc = BATTERY_SOC_UNKNOWN,
        .charger_present = pg_low,
        .charging = pg_low && stat1_low && !stat2_low,
        .charge_complete = pg_low && !stat1_low && stat2_low,
        .charger_fault = pg_low && stat1_low && stat2_low,
    };

    float pack;
    float cell;
    esp_err_t err = read_batteries(&pack, &cell);

    if (err == ESP_OK) {
        // Clamp small negative ADC offsets to zero and round to millivolts.
        status.drive_mv = pack > 0.0f
            ? (uint16_t)(pack * 1000.0f + 0.5f) : 0;
        status.logic_mv = cell > 0.0f
            ? (uint16_t)(cell * 1000.0f + 0.5f) : 0;
        status.voltages_valid = true;
    }

    // Publish charger status even if the voltage read failed.
    save_battery_status(status);
    return err;
}

battery_status_t io_battery_get(void)
{
    portENTER_CRITICAL(&status_lock);
    battery_status_t status = latest_status;
    portEXIT_CRITICAL(&status_lock);

    return status;
}
