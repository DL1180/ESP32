#pragma once

#include <stdint.h>
#include "esp_err.h"

// Initialize the motor UART and send zero output to both motors.
esp_err_t io_sabertooth_init(void);

// Send signed motor output levels from -127 to +127.
esp_err_t io_sabertooth_set_motors(int16_t motor1, int16_t motor2);

// Send zero output to both motors.
esp_err_t io_sabertooth_stop(void);