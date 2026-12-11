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

    // Mainboard joystick contacts pass through a 74HC14 inverter.
    // Verify HIGH = pressed and all four LOW = neutral on the assembled PCB.
    bool up = (bits & (1U << SR_JOYSTICK_0)) != 0;
    bool left = (bits & (1U << SR_JOYSTICK_1)) != 0;
    bool down = (bits & (1U << SR_JOYSTICK_2)) != 0;
    bool right = (bits & (1U << SR_JOYSTICK_3)) != 0;
    inputs.joystick_conflict = (up && down) || (left && right);
    if (!inputs.joystick_conflict) {
        inputs.joystick_linear = (int8_t)up - (int8_t)down;
        inputs.joystick_turn = (int8_t)left - (int8_t)right;
    }
    return inputs;
}