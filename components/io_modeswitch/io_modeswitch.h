//Client API for modeswitch (internal)
#pragma once
#include "driver/gpio.h"
#include <stdbool.h>
#include <stdint.h>
#include "io_shiftreg.h"



typedef enum {
    MODE_MANUAL = 0,
    MODE_ASSISTED,
    MODE_AUTONOMOUS,
    MODE_INVALID
} mode_t;

//Public API
void io_modeswitch_update(uint16_t shift_bits);
mode_t io_modeswitch_get(void);
const char* mode_to_string(mode_t m);
