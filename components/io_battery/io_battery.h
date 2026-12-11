#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define BATTERY_SOC_UNKNOWN UINT8_MAX

typedef struct {
    uint16_t logic_mv, drive_mv;
    bool voltages_valid;
    uint8_t logic_soc, drive_soc;
    bool charger_present, charging, charge_complete, charger_fault;
    bool charger_valid, charger_low;
    bool logic_low, drive_low, adc_fault;
} battery_status_t;

// All functions are called from the main control task.
void io_battery_init(void);
// Always decode charger pins. Only start ADC conversions if enabled.
void io_battery_update(uint16_t shift_bits, bool adc_enabled);
battery_status_t io_battery_get(void);
// Choose LED colors from the latest battery status.
esp_err_t io_battery_update_leds(void);
