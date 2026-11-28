#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

// A valid state-of-charge percentage is 0–100.
#define BATTERY_SOC_UNKNOWN UINT8_MAX

typedef struct {
    uint16_t logic_mv;       // Logic battery voltage in millivolts
    uint16_t drive_mv;       // Drive battery voltage in millivolts
    bool voltages_valid;     // True when both readings succeeded

    uint8_t logic_soc;       // 0–100%, or BATTERY_SOC_UNKNOWN
    uint8_t drive_soc;       // 0–100%, or BATTERY_SOC_UNKNOWN

    bool charger_present;    // MCP73871 PG pin is LOW
    bool charging;           // Logic battery is charging
    bool charge_complete;    // Logic battery charge cycle completed
    bool charger_fault;      // MCP73871 reports a timer or temperature fault
} battery_status_t;

// Clear the cached status. Initialize the I2C bus separately at startup.
void io_battery_init(void);

// Read both battery voltages and decode PG, STAT1, and STAT2
// from a fresh io_inputs snapshot.
esp_err_t io_battery_update(uint16_t shift_bits);

// Return a copy of the latest status.
battery_status_t io_battery_get(void);

// Read the drive pack and logic battery voltages, in volts.
esp_err_t read_batteries(float *pack, float *cell);
