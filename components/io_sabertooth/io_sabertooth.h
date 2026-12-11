#pragma once

#include <stdint.h>
#include "esp_err.h"

// Initialize the motor UART and send zero output to both motors.
esp_err_t io_sabertooth_init(void);

// Send signed motor output levels from -127 to +127.
esp_err_t io_sabertooth_set_motors(int16_t motor1, int16_t motor2);

// Send zero output to both motors.
esp_err_t io_sabertooth_stop(void);

// Battery in 0.1 V, motor currents in 0.1 A, temperatures in C.
typedef struct {
    int16_t value[5];
    uint8_t valid_mask;
} sabertooth_readings_t;

void io_sabertooth_poll(void);
sabertooth_readings_t io_sabertooth_get(void);
