#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "io_i2c.h"

// This program needs to include interfaces for both the digital mux and the I²C extender. 
// Extender is at address 0x20
// Digital Mux handles inputs of ECHO pins from sensors
// I²C Extender SDA/SCL handles the TRIG pins of sensors, sending rotating trigger signals to each sensor in turn.
// Perhaps we can include a "focus mode" where a sensor that trips can be focused on for a few seconds to get a more accurate reading, or to avoid interference from other sensors.
// MUX pins are as follows:
/* 
PIN Sensor
1   1
2   2
3   3
4   4
12  5
13  6
14  7
15  8

Data in on ESP32 is GPIO 4
Selection pins are GPIO 9, 10, 11 */