#include "io_modeswitch.h"
#include "io_shiftreg.h"
#include <stdbool.h>

// Bit positions in the shift-register reading.
// These still need to be checked against io_shiftreg.c.
#define BIT_MODE_MANUAL      (1U << SR_MODE_MANUAL)
#define BIT_MODE_ASSISTED    (1U << SR_MODE_ASSISTED)
#define BIT_MODE_AUTONOMOUS  (1U << SR_MODE_FULLAUTO)

static wheelchair_mode_t current_mode = MODE_INVALID;

void io_modeswitch_update(uint16_t shift_bits)
{
    // Active-low inputs: a zero bit means the contact is active.
    int manual = (shift_bits & BIT_MODE_MANUAL) == 0;
    int assisted = (shift_bits & BIT_MODE_ASSISTED) == 0;
    int autonomous = (shift_bits & BIT_MODE_AUTONOMOUS) == 0;

    // Exactly one mode must be active.
    if (manual + assisted + autonomous != 1) {
        current_mode = MODE_INVALID;
    } else if (manual) {
        current_mode = MODE_MANUAL;
    } else if (assisted) {
        current_mode = MODE_ASSISTED;
    } else if (autonomous) {
        current_mode = MODE_AUTONOMOUS;
    } else {
        current_mode = MODE_INVALID;
    }
}

wheelchair_mode_t io_modeswitch_get(void)
{
    return current_mode;
}

const char *mode_to_string(wheelchair_mode_t mode)
{
    switch (mode) {
        case MODE_MANUAL:
            return "MANUAL";

        case MODE_ASSISTED:
            return "ASSISTED";

        case MODE_AUTONOMOUS:
            return "AUTONOMOUS";

        default:
            return "INVALID";
    }
}