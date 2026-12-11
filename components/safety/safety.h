#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "io_ultrasonic.h"

// Test values only. Verify stopping distance on the wheelchair.
#define STOP_DISTANCE_M 2.0f
#define CLEAR_DISTANCE_M 2.2f
#define SAFETY_OBSTACLE  (1U << 0)
#define SAFETY_INVALID   (1U << 1)
#define SAFETY_INPUT     (1U << 2)
#define SAFETY_TIMEOUT   (1U << 3)
#define SAFETY_MODE      (1U << 4)
#define SAFETY_LATCHED   (1U << 5)
#define SAFETY_INHIBITED (1U << 6)

uint8_t safety_check(const ultrasonic_reading_t readings[ULTRASONIC_SENSOR_COUNT],
                     bool stop_input, bool timeout, bool mode_valid);
