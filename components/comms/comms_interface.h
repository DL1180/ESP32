#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

// ---- Native USB Serial/JTAG ----
esp_err_t comms_usb_init(void);
int comms_usb_read(uint8_t *data, size_t len);
int comms_usb_write(const uint8_t *data, size_t len);

// ---- Wired UART to Pi ----
esp_err_t comms_uart_init(void);
int comms_uart_read(uint8_t *data, size_t len);
int comms_uart_write(const uint8_t *data, size_t len);