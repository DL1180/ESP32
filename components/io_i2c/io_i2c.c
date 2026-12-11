#include "io_i2c.h"
#include "driver/i2c.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#define I2C_TIMEOUT_TICKS (pdMS_TO_TICKS(10) > 0 ? pdMS_TO_TICKS(10) : 1)
void io_i2c_init(void)
{
    i2c_config_t cfg = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = I2C_SDA_PIN,
        .scl_io_num = I2C_SCL_PIN,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = I2C_FREQ_HZ,
    };

    ESP_ERROR_CHECK(i2c_param_config(I2C_PORT, &cfg));
    ESP_ERROR_CHECK(i2c_driver_install(I2C_PORT, cfg.mode, 0, 0, 0));
}

i2c_port_t io_i2c_get_port(void)
{
    return I2C_PORT;
}

esp_err_t io_i2c_write_reg(uint8_t addr, uint8_t reg, uint8_t data)
{
    uint8_t buf[2] = { reg, data };
    return i2c_master_write_to_device(I2C_PORT, addr, buf, 2, I2C_TIMEOUT_TICKS);
}
esp_err_t io_i2c_write_reg16(uint8_t addr, uint8_t reg, uint16_t value)
{
    uint8_t buf[3] = {
        reg,
        (uint8_t)(value >> 8),
        (uint8_t)(value & 0xFF)
    };

    return i2c_master_write_to_device(
        I2C_PORT, addr, buf, sizeof(buf),
        I2C_TIMEOUT_TICKS
    );
}
esp_err_t io_i2c_read_reg(uint8_t addr, uint8_t reg, uint8_t *data)
{
    return i2c_master_write_read_device(
        I2C_PORT, addr, &reg, 1, data, 1, I2C_TIMEOUT_TICKS
    );
}

esp_err_t io_i2c_read_reg16(uint8_t addr, uint8_t reg, uint16_t *value)
{
    uint8_t buf[2];
    esp_err_t err = i2c_master_write_read_device(
        I2C_PORT, addr, &reg, 1, buf, 2, I2C_TIMEOUT_TICKS
    );
    if (err == ESP_OK) {
        *value = (buf[0] << 8) | buf[1];
    }
    return err;
}
