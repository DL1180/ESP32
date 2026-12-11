#pragma once

#include <stdint.h>

typedef enum {
    MODE_MANUAL = 0,
    MODE_ASSISTED,
    MODE_AUTONOMOUS,
    MODE_INVALID
} wheelchair_mode_t;

// Decode the mode contacts from a shift-register reading.
void io_modeswitch_update(uint16_t shift_bits);
// Return the current mode, including invalid states.
wheelchair_mode_t io_modeswitch_get(void);

// Return a readable mode name for logging.
const char *mode_to_string(wheelchair_mode_t mode);