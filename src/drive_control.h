#pragma once
#include <stdbool.h>
#include <stdint.h>

bool drive_control_ready(void);
void drive_calculate(int16_t linear_mmps, int16_t angular_mradps,
                     int16_t *motor1, int16_t *motor2);
