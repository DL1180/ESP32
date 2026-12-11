#include "io_sabertooth.h"

#include <stddef.h>
#include "sabertooth_internal.h"

#define SABERTOOTH_TX_GPIO    43
#define SABERTOOTH_RX_GPIO    44
#define SABERTOOTH_BAUD       9600
#define SABERTOOTH_ADDRESS    128

// Legacy packet serial commands
#define MOTOR_1_FORWARD       0
#define MOTOR_1_REVERSE       1
#define MOTOR_2_FORWARD       4
#define MOTOR_2_REVERSE       5

static void make_motor_packet(
    uint8_t packet[4],
    uint8_t forward_command,
    uint8_t reverse_command,
    int16_t output)
{
    packet[0] = SABERTOOTH_ADDRESS;
    packet[1] = output < 0 ? reverse_command : forward_command;
    packet[2] = (uint8_t)(output < 0 ? -output : output);
    packet[3] = (uint8_t)((packet[0] + packet[1] + packet[2]) & 0x7F);
}

esp_err_t io_sabertooth_init(void)
{
    if (uart_is_driver_installed(SABERTOOTH_UART)) {
        return ESP_ERR_INVALID_STATE;
    }

    const uart_config_t config = {
        .baud_rate = SABERTOOTH_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_param_config(SABERTOOTH_UART, &config);
    if (err != ESP_OK) {
        return err;
    }

    err = uart_set_pin(
        SABERTOOTH_UART,
        SABERTOOTH_TX_GPIO,
        SABERTOOTH_RX_GPIO,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE
    );
    if (err != ESP_OK) {
        return err;
    }

    // Allocate an RX buffer for the UART driver and disable TX buffering.
    err = uart_driver_install(SABERTOOTH_UART, 256, 0, 0, NULL, 0);
    if (err != ESP_OK) {
        return err;
    }

    sabertooth_feedback_reset();
    err = io_sabertooth_stop();
    if (err != ESP_OK) {
        uart_driver_delete(SABERTOOTH_UART);
    }

    return err;
}

esp_err_t io_sabertooth_set_motors(int16_t motor1, int16_t motor2)
{
    if (!uart_is_driver_installed(SABERTOOTH_UART)) {
        return ESP_ERR_INVALID_STATE;
    }

    if (motor1 < -127 || motor1 > 127 ||
        motor2 < -127 || motor2 > 127) {
        (void)io_sabertooth_stop();
        return ESP_ERR_INVALID_ARG;
    }

    // One four-byte packet per motor.
    uint8_t packets[8];
    make_motor_packet(&packets[0], MOTOR_1_FORWARD, MOTOR_1_REVERSE, motor1);
    make_motor_packet(&packets[4], MOTOR_2_FORWARD, MOTOR_2_REVERSE, motor2);

    int written = uart_write_bytes(SABERTOOTH_UART, packets, sizeof(packets));
    return written == (int)sizeof(packets) ? ESP_OK : ESP_FAIL;
}

esp_err_t io_sabertooth_stop(void)
{
    return io_sabertooth_set_motors(0, 0);
}
