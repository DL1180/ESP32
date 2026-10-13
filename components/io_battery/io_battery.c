#include "io_battery.h"
#include "driver/adc.h"
#include "esp_adc_cal.h"
#include "esp_log.h"
#include "io_shiftreg.h"
#include "io_i2c.h"


#define ADC_CHANNEL ADC1_CHANNEL_0 // GPIO36
#define BATT_STAT_1 // SR Bit 5
#define BATT_STAT_2 // SR Bit 6
#define BATT_PG     // SR Bit 4


// ADDRESS OF THE I2C BATTERY MONITOR
#define BATTERY_MONITOR_ADDR 0b1001011
//PGA = 2.048V, so LSB = 62.5mV


// drive battery voltage divider from 29V to 2.048V (max ADC input)
float v_ain0   = (code0 / 32768.0f) * 2.048f;
float v_pack   = v_ain0 * (107.5f / 7.5f);   // ≈ *14.33

// logic battery voltage divider from 3.7V to 2.048V (max ADC input)
float v_ain1   = (code1 / 32768.0f) * 2.048f;
float v_cell   = v_ain1 * (182.0f / 82.0f);  // ≈ *2.22

void read_batteries(float* pack, float* cell);
