#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

// Captures HIGH and LOW edges on shared ECHO GPIO4 using an ISR.
// All functions except the ISR are called by io_ultrasonic.c in one task.
esp_err_t ultrasonic_echo_init(void);
esp_err_t ultrasonic_echo_start(void);
bool ultrasonic_echo_result(int64_t *rise_us, int64_t *fall_us);
void ultrasonic_echo_stop(void);
