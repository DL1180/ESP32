//Client API for modeswitch

#include "io_modeswitch.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "io_shiftreg.h"

// ===============================
// Poll pin for shift register 16-bit word
// ===============================
// Adjust these to match your wiring
#define BIT_MODE_MANUAL (1 << 8) // NC1
#define BIT_MODE_ASSISTED (1 << 9) // NO1
#define BIT_MODE_AUTONOMOUS (1 << 10) // NO2

static mode_t last_valid = MODE_MANUAL;
static mode_t current_mode = MODE_MANUAL;

void io_modeswitch_update(uint16_t shift_bits)
{
    int m = (shift_bits & BIT_MODE_MANUAL) ? 1 : 0;
    int a = (shift_bits & BIT_MODE_ASSISTED) ? 1 : 0;
    int u = (shift_bits & BIT_MODE_AUTONOMOUS) ? 1 : 0;

    // Active low logic: switch pulls to GND
    m = !m;
    a = !a;
    u = !u;

    if (m) current_mode = MODE_MANUAL;
    else if (a) current_mode = MODE_ASSISTED;
    else if (u) current_mode = MODE_AUTONOMOUS;
    else current_mode = MODE_INVALID;

    if (current_mode != MODE_INVALID) 
        last_valid = current_mode;
}

mode_t io_modeswitch_get(void)
{
    return (current_mode == MODE_INVALID) ? last_valid : current_mode;
}

const char* mode_to_string(mode_t m)
{
    switch (m) {
        case MODE_MANUAL:       return "MANUAL";
        case MODE_ASSISTED:     return "ASSISTED";
        case MODE_AUTONOMOUS:   return "AUTONOMOUS";
        default:                return "INVALID";
    }