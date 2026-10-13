// Check bit 11 of the shift register for the deadman switch state
#include "io_deadman.h"
#include "io_shiftreg.h"

bool deadman_read(void)
{
    uint16_t bits = io_shiftreg_read();
    return (bits & (1 << 11)) ? false : true; // Active low logic
}