#pragma once

#include <stdint.h>
#include <stdbool.h>

/* -------- SR1 (closest to ESP32): bits 8–15 -------- */
#define SR_MODE_MANUAL         8   // Mode: Manual, PIN 11
#define SR_MODE_ASSISTED       9   // Mode: Assisted, PIN 12
#define SR_MODE_FULLAUTO      10   // Mode: Full Auto, PIN 13
#define SR_DEADMAN            11   // Deadman Switch, PIN 14
#define SR_PG                 12   // MCP73871 Power Good, PIN 3
#define SR_STAT1              13   // MCP73871 STAT1, PIN 4
#define SR_STAT2              14   // MCP73871 STAT2, PIN 5
#define SR_SABERTOOTH_FAULT   15   // Sabertooth Fault (active low), PIN 6

/* -------- SR2 (furthest from ESP32): bits 0–7 -------- */
#define SR_JOYSTICK_0          0   // UP, PIN 11
#define SR_JOYSTICK_1          1   // LEFT, PIN 12
#define SR_JOYSTICK_2          2   // DOWN, PIN 13
#define SR_JOYSTICK_3          3   // RIGHT, PIN 14
#define SR_VBUS_ACTIVE         4   // VBUS Active, PIN 3
// Bit 5: unused, PIN 4
// Bit 6: unused, PIN 5
// Bit 7: unused, PIN 6

// System bit helpers return raw pin levels from the last read.
bool shiftreg_mode_manual(void);
bool shiftreg_mode_assisted(void);
bool shiftreg_mode_fullauto(void);
bool shiftreg_deadman(void);
bool shiftreg_pg(void);
bool shiftreg_stat1(void);
bool shiftreg_stat2(void);
bool shiftreg_sabertooth_fault(void);
bool shiftreg_vbus_active(void);

// Returns the four raw joystick input levels in bits 0–3.
uint8_t shiftreg_get_joystick(void);

// Initialize GPIOs for the shift register chain.
void io_shiftreg_init(void);

// Read all 16 bits from the daisy-chained 74HC165s and cache the result.
uint16_t io_shiftreg_read(void);

// Return the last reading without clocking the shift registers again.
uint16_t io_shiftreg_get_cached(void);