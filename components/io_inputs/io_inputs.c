#include "io_inputs.h"
#include "io_shiftreg.h"

io_inputs_t io_inputs_read(void)
{
    uint16_t bits = io_shiftreg_read();

    io_inputs_t inputs = {
        .raw_bits = bits,
        .deadman_pressed = (bits & (1U << SR_DEADMAN)) == 0,
        .sabertooth_fault = (bits & (1U << SR_SABERTOOTH_FAULT)) == 0,
        .joystick_raw = (uint8_t)(bits & 0x0F),
    };

    return inputs;
}