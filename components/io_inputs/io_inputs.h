#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t raw_bits;        // Full reading, used by io_modeswitch_update()
    bool deadman_pressed;     // True when the deadman input is LOW
    bool sabertooth_fault;    // True when Sabertooth ERR is LOW
    uint8_t joystick_raw;     // Four raw joystick levels in bits 0-3
} io_inputs_t;

// Read the shift registers once and decode the control inputs.
io_inputs_t io_inputs_read(void);