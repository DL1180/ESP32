#include "io_sabertooth.h"
#include "io_shiftreg.h"

//Recall that the ERR pin runs through bit 7 of the shift register, so we need to read it separately
#define SABER_ERR_BIT 7
//Deadman switch is bit 3 of the shift register, so we need to read it separately
#define DEADMAN_BIT 3
#define MOTOR_0 //GPIO_44 D7 RX
#define MOTOR_1 //GPIO_43 D6 TX
#define BRAKE_0 //GPIO_41 PDM_DATA RX1
#define BRAKE_1 //GPIO_42 PDM_CLK TX1

