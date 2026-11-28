// GPIO 10 activates the 5V1A power supply from the Sabertooth as a charger PIN 20
// GPIO 43,44 are TX/RX for the Sabertooth primary serial ports (motors) PIN 7, 8
// GPIO 41,42 are TX/RX for the Sabertooth secondary serial ports (brakes) PIN 18,19
// 
#pragma once

#include "driver/gpio.h"

// Power-supply enable
#define OUTPUT_POWER_ENABLE_GPIO  GPIO_NUM_10

// Primary Sabertooth serial connection
#define SABERTOOTH_PRIMARY_TX_GPIO  GPIO_NUM_43
#define SABERTOOTH_PRIMARY_RX_GPIO  GPIO_NUM_44

// Secondary serial connection
#define SABERTOOTH_SECONDARY_TX_GPIO  GPIO_NUM_42
#define SABERTOOTH_SECONDARY_RX_GPIO  GPIO_NUM_41
#include <stdbool.h>
#include "esp_err.h"

esp_err_t io_outputs_init(bool initial_high);
esp_err_t io_outputs_set_power_level(bool high);