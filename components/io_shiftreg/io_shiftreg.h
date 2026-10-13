#pragma once
#include <stdint.h>
#include <stdbool.h>


/* -------- SR1 (closest to ESP32) : bits 0–7 -------- */
#define SR_MODE_MANUAL        0   // Mode: Manual, PIN 11
#define SR_MODE_ASSISTED      1   // Mode: Assisted, PIN 12
#define SR_MODE_FULLAUTO      2   // Mode: Full Auto, PIN 13
#define SR_DEADMAN            3   // Deadman Switch, PIN 14
#define SR_PG                 4   // MCP73871 Power Good, PIN 3
#define SR_STAT1              5   // MCP73871 STAT1, PIN 4
#define SR_STAT2              6   // MCP73871 STAT2, PIN 5
#define SR_SABERTOOTH_FAULT   7   // Sabertooth Fault (active low), PIN 6

/* -------- SR2 (furthest from ESP32) : bits 8–15 -------- */
#define SR_JOYSTICK_0         8 // UP, PIN 11
#define SR_JOYSTICK_1         9 // LEFT, PIN 12
#define SR_JOYSTICK_2         10 // DOWN, PIN 13
#define SR_JOYSTICK_3         11 // RIGHT, PIN 14
#define SR_VBUS_ACTIVE        12 // VBUS Active, PIN 3
//#define Available         13 // PIN 16
//#define Available         14 // PIN 17
//#define Available         15 // PIN 18

// System bit helpers
bool shiftreg_mode_manual(void);
bool shiftreg_mode_assisted(void);
bool shiftreg_mode_fullauto(void);
bool shiftreg_deadman(void);
bool shiftreg_pg(void);
bool shiftreg_stat1(void);
bool shiftreg_stat2(void);
bool shiftreg_sabertooth_fault(void);
bool shiftreg_vbus_active(void);

// Joystick helper
uint8_t shiftreg_get_joystick(void);

// Core API
// Initialize GPIOs for the shift register chain
void io_shiftreg_init(void);
// Read all 13 active bits from the daisy-chained 74HC165s
uint16_t io_shiftreg_read(void);
// Optional: cached read (if you want to store last value)
uint16_t io_shiftreg_get_cached(void);