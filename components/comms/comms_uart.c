#include "comms_interface.h"
#include "driver/uart.h"

#define COMMS_UART_PORT          UART_NUM_2
#define COMMS_UART_BAUD          115200

// PCB To_RPi connector:
// Pin 1 = JGND
// Pin 2 = TX2 -> ESP32 GPIO40
// Pin 3 = RX2 -> ESP32 GPIO39
#define COMMS_UART_TX_PIN        40
#define COMMS_UART_RX_PIN        39

#define COMMS_UART_RX_BUF_SIZE   256

esp_err_t comms_uart_init(void)
{
    // Prevent taking over an already-installed UART.
    if (uart_is_driver_installed(COMMS_UART_PORT)) {
        return ESP_ERR_INVALID_STATE;
    }

    uart_config_t cfg = {
        .baud_rate = COMMS_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_param_config(COMMS_UART_PORT, &cfg);
    if (err != ESP_OK) {
        return err;
    }

    err = uart_set_pin(
        COMMS_UART_PORT,
        COMMS_UART_TX_PIN,
        COMMS_UART_RX_PIN,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE
    );
    if (err != ESP_OK) {
        return err;
    }

    // TX ring buffer is disabled because uart_tx_chars()
    // writes only what fits in the hardware FIFO.
    return uart_driver_install(
        COMMS_UART_PORT,
        COMMS_UART_RX_BUF_SIZE,
        0,
        0, NULL, 0
    );
}

int comms_uart_read(uint8_t *data, size_t len)
{
    return uart_read_bytes(COMMS_UART_PORT, data, len, 0);
}

int comms_uart_write(const uint8_t *data, size_t len)
{
    // Does not wait for the entire frame to transmit.
    // comms.c retains any bytes that do not fit yet.
    return uart_tx_chars(
        COMMS_UART_PORT,
        (const char *)data,
        len
    );
}