#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#define ULTRASONIC_SENSOR_COUNT 8
#define ULTRASONIC_MIN_DISTANCE_M 0.02f
#define ULTRASONIC_MAX_DISTANCE_M 4.0f

// MCP23008 at 0x20 sends the eight TRIG signals.
// 74HC151 selects one ECHO signal for ESP32 GPIO4.
// ESP32 mux select: GPIO7 = S0, GPIO8 = S1, GPIO9 = S2.
// I2C uses io_i2c: GPIO5 = SDA, GPIO6 = SCL.
/*
Sensor   Mux pin   Select S2 S1 S0   MCP23008
1        1         0  1  1          GP7
2        2         0  1  0          GP6
3        3         0  0  1          GP5
4        4         0  0  0          GP4
5        12        1  1  1          GP3
6        13        1  1  0          GP2
7        14        1  0  1          GP1
8        15        1  0  0          GP0
*/

typedef struct {
    float distance_m;  // Last successful distance; check valid before use
    bool valid;           // False for failed or stale readings
    int64_t measured_us;  // Time of last successful echo, since startup
} ultrasonic_reading_t;

// Initialize io_i2c separately first. This module owns all MCP23008 outputs.
esp_err_t io_ultrasonic_init(void);

// Advance round-robin sampling. Call regularly, ideally every 5 ms.
// Echo capture is interrupt-driven; I2C writes can still block.
void io_ultrasonic_update(void);

// Index 0-7 corresponds to physical sensor 1-8.
// Returns false for a bad index or NULL pointer; otherwise copies the result.
// Call init/update/get from the same task. Check out->valid before use.
bool io_ultrasonic_get(uint8_t sensor_index, ultrasonic_reading_t *out);

// False before successful initialization or after runtime I2C failure.
bool io_ultrasonic_is_ready(void);
