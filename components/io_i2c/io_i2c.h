#pragma once
#include "driver/i2c.h"
#include <stdint.h>

// I²C Addresses
#define I2C_ADDR_SOC_MON      0x4B   // Battery SoC monitor //netlist
#define I2C_ADDR_MCP23008     0x20   // I²C expander

// Bus configuration
#define I2C_BUS               I2C_NUM_0
#define I2C_PORT              I2C_NUM_0
#define I2C_SCL_PIN           6  //made this change by looking at the netlist
#define I2C_SDA_PIN           5  //netlist
#define I2C_FREQ_HZ           400000

// Public API
void io_i2c_init(void);
i2c_port_t io_i2c_get_port(void);

// Optional helpers (recommended)
esp_err_t io_i2c_write_reg(uint8_t addr, uint8_t reg, uint8_t data);
esp_err_t io_i2c_write_reg16(uint8_t addr, uint8_t reg, uint16_t value);
esp_err_t io_i2c_read_reg(uint8_t addr, uint8_t reg, uint8_t *data);
esp_err_t io_i2c_read_reg16(uint8_t addr, uint8_t reg, uint16_t *value);
