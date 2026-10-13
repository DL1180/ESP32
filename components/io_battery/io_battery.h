#pragma once

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint16_t logic_mv;      // Logic battery voltage in millivolts
    uint16_t drive_mv;      // Drive battery voltage in millivolts

    uint8_t  logic_soc;     // 0–100% (optional)
    uint8_t  drive_soc;     // 0–100% (optional)

    bool charger_present;   // MCP73871 PG pin
    bool charging;          // STAT1/STAT2 decode
    bool charge_complete;   // STAT1/STAT2 decode
} battery_status_t;

// Initialize ADS1115 + internal state
void io_battery_init(void);

// Call at 20–50 Hz to update readings
void io_battery_update(void);

// Returns pointer to latest battery status
const battery_status_t *io_battery_get(void);
