#include "io_sabertooth.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "esp_timer.h"
#include "driver/uart.h"

#define SABERTOOTH_UART       UART_NUM_1
#define SABERTOOTH_TX_GPIO    43
#define SABERTOOTH_RX_GPIO    44
// Enable after checking S2 wiring and safe RX voltage.
#define SABERTOOTH_READBACK   0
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
        SABERTOOTH_READBACK ? SABERTOOTH_RX_GPIO : UART_PIN_NO_CHANGE,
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

// Ask for one measurement at a time. Do not wait for a reply.
static const char *queries[] = {
    "M1: getb\r\n", "M1: getc\r\n", "M2: getc\r\n",
    "M1: gett\r\n", "M2: gett\r\n"
};
static const char *prefixes[] = {"M1:B", "M1:C", "M2:C", "M1:T", "M2:T"};
static sabertooth_readings_t readings;
static int64_t measured_us[5], next_query_us, deadline_us;
static unsigned query_index;
static bool waiting, overflow;
static char line[48];
static size_t used;

static bool parse_reply(void)
{
    char compact[48];
    size_t n = 0;
    for (size_t i = 0; i < used; i++) {
        if (line[i] != ' ' && line[i] != '\r') compact[n++] = line[i];
    }
    compact[n] = '\0';
    if (overflow || strncmp(compact, prefixes[query_index], 4) != 0)
        return false;
    char *end;
    long value = strtol(compact + 4, &end, 10);
    if (end == compact + 4 || *end || value < -32768 || value > 32767)
        return false;
    if (query_index == 0 && (value < 0 || value > 336)) return false;
    readings.value[query_index] = (int16_t)value;
    readings.valid_mask |= (uint8_t)(1U << query_index);
    measured_us[query_index] = esp_timer_get_time();
    return true;
}

static void finish_query(int64_t now)
{
    waiting = false;
    query_index = (query_index + 1) % 5;
    next_query_us = now + 100000;
    used = 0;
    overflow = false;
}

void io_sabertooth_poll(void)
{
    if (!SABERTOOTH_READBACK || !uart_is_driver_installed(SABERTOOTH_UART))
        return;
    int64_t now = esp_timer_get_time();
    if (waiting && now >= deadline_us) {
        readings.valid_mask &= (uint8_t)~(1U << query_index);
        finish_query(now);
    }
    uint8_t buf[64];
    int count = uart_read_bytes(SABERTOOTH_UART, buf, sizeof(buf), 0);
    for (int i = 0; i < count && waiting; i++) {
        if (buf[i] == '\n') {
            if (parse_reply()) finish_query(now);
            used = 0;
            overflow = false;
        } else if (used < sizeof(line) - 1) {
            line[used++] = (char)buf[i];
        } else {
            overflow = true;
        }
    }
    if (!waiting && now >= next_query_us) {
        uart_flush_input(SABERTOOTH_UART);
        const char *q = queries[query_index];
        if (uart_write_bytes(SABERTOOTH_UART, q, strlen(q)) == (int)strlen(q)) {
            waiting = true;
            deadline_us = esp_timer_get_time() + 100000;
        } else {
            readings.valid_mask &= (uint8_t)~(1U << query_index);
            finish_query(now);
        }
    }
}

sabertooth_readings_t io_sabertooth_get(void)
{
    sabertooth_readings_t result = readings;
    int64_t now = esp_timer_get_time();
    for (int i = 0; i < 5; i++) {
        if (now - measured_us[i] >= 2000000)
            result.valid_mask &= (uint8_t)~(1U << i);
    }
    return result;
}
