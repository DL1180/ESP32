#include "comms.h"
#include "driver/usb_serial_jtag.h"
#include "esp_timer.h"
#include <stddef.h>
#include <string.h>

#define USB_BUFFER_SIZE 256
#define RX_TIMEOUT_US 100000LL
#define RX_CHUNKS_PER_POLL 4
#define COMMAND_FRAME_SIZE (sizeof(pi_cmd_t) + 4)

_Static_assert(sizeof(pi_cmd_t) == 7, "Command layout changed");
_Static_assert(sizeof(esp_status_t) == 19, "Legacy status layout changed");
_Static_assert(sizeof(full_status_t) == 55, "Full status layout changed");

static bool initialized, cmd_valid, cmd_new, stop_request;
static pi_cmd_t latest_cmd;
static uint32_t timeout_ms = 500; // main sets 250 ms
static int64_t last_cmd_us, last_byte_us;
static uint8_t rx[COMMAND_FRAME_SIZE];
static size_t rx_used;
static uint8_t tx[sizeof(full_status_t) + 4];
static size_t tx_len, tx_offset;

static uint8_t checksum(const uint8_t *data, size_t len)
{
    uint8_t value = 0;
    for (size_t i = 0; i < len; i++) value ^= data[i];
    return value;
}

static void flush_tx(void)
{
    if (!tx_len) return;
    int n = usb_serial_jtag_write_bytes(tx + tx_offset, tx_len - tx_offset, 0);
    if (n <= 0) return;
    tx_offset += (size_t)n;
    if (tx_offset >= tx_len) tx_len = tx_offset = 0;
}

// All outgoing packets share the same header, version and checksum.
static esp_err_t send_packet(uint8_t type, const void *payload, size_t len)
{
    if (!payload || !len || len > sizeof(tx) - 4) return ESP_ERR_INVALID_ARG;
    if (!initialized) return ESP_ERR_INVALID_STATE;
    flush_tx();
    if (tx_len) return ESP_ERR_NO_MEM; // Preserve a partially sent packet.
    tx[0] = COMMS_START_BYTE;
    tx[1] = type;
    tx[2] = (uint8_t)len;
    memcpy(tx + 3, payload, len);
    tx[3] = COMMS_PROTOCOL_VERSION;
    tx[3 + len] = checksum(tx, 3 + len);
    tx_len = len + 4;
    tx_offset = 0;
    flush_tx();
    return ESP_OK;
}

static void accept_command(void)
{
    pi_cmd_t cmd;
    memcpy(&cmd, rx + 3, sizeof(cmd));
    if (cmd.version != COMMS_PROTOCOL_VERSION || cmd.mode > 2 ||
        (cmd.flags & ~(CMD_ENABLE_MOTORS | CMD_RESET_STOP))) {
        stop_request = true;
        cmd_valid = cmd_new = false;
        return;
    }
    // Remember a stop even if another command follows in the same poll.
    if (!(cmd.flags & CMD_ENABLE_MOTORS) || (cmd.flags & CMD_RESET_STOP))
        stop_request = true;
    latest_cmd = cmd;
    cmd_valid = cmd_new = true;
    last_cmd_us = esp_timer_get_time();
}

// Only one fixed-length command packet is accepted from the Pi.
static void receive_byte(uint8_t b)
{
    if (!rx_used && b != COMMS_START_BYTE) return;
    rx[rx_used++] = b;
    if (rx_used == 3 && (rx[1] != COMMS_TYPE_CMD || rx[2] != sizeof(pi_cmd_t))) {
        // Preserve a possible new start byte inside a malformed header.
        if (rx[1] == COMMS_START_BYTE && b == COMMS_TYPE_CMD) {
            rx[0] = COMMS_START_BYTE;
            rx[1] = COMMS_TYPE_CMD;
            rx_used = 2;
        } else {
            rx_used = 0;
            if (b == COMMS_START_BYTE) rx[rx_used++] = b;
        }
    } else if (rx_used == sizeof(rx)) {
        bool valid = checksum(rx, sizeof(rx) - 1) == b;
        if (valid) accept_command();
        rx_used = 0;
        // A failed checksum byte may be the start of the next frame.
        if (!valid && b == COMMS_START_BYTE) rx[rx_used++] = b;
    }
}

esp_err_t comms_init(void)
{
    if (initialized) return ESP_OK;
    usb_serial_jtag_driver_config_t cfg = {
        .rx_buffer_size = USB_BUFFER_SIZE,
        .tx_buffer_size = USB_BUFFER_SIZE,
    };
    esp_err_t err = usb_serial_jtag_driver_install(&cfg);
    if (err != ESP_OK) return err;
    initialized = true;
    return ESP_OK;
}

void comms_poll(void)
{
    if (!initialized) return;
    if (rx_used && esp_timer_get_time() - last_byte_us >= RX_TIMEOUT_US)
        rx_used = 0;
    uint8_t buf[64];
    // Bound work per poll so serial traffic cannot monopolize the loop.
    for (int chunk = 0; chunk < RX_CHUNKS_PER_POLL; chunk++) {
        int n = usb_serial_jtag_read_bytes(buf, sizeof(buf), 0);
        if (n <= 0) break;
        for (int i = 0; i < n; i++) {
            last_byte_us = esp_timer_get_time();
            receive_byte(buf[i]);
        }
    }
    if (comms_is_timed_out()) cmd_new = false;
    flush_tx();
}

bool comms_is_timed_out(void)
{
    return !initialized || !cmd_valid ||
        esp_timer_get_time() - last_cmd_us >= (int64_t)timeout_ms * 1000;
}

esp_err_t comms_set_timeout(uint32_t ms)
{
    if (!ms) return ESP_ERR_INVALID_ARG;
    timeout_ms = ms;
    return ESP_OK;
}

bool comms_get_latest_cmd(pi_cmd_t *out)
{
    if (!out || !cmd_new || comms_is_timed_out()) return false;
    *out = latest_cmd;
    cmd_new = false;
    return true;
}

bool comms_take_stop_request(void)
{
    bool stop = stop_request;
    stop_request = false;
    return stop;
}

// Retain the old API for compatibility; active main uses type 04 and 03.
esp_err_t comms_send_status(const esp_status_t *status)
{
    return send_packet(COMMS_TYPE_STATUS, status, sizeof(*status));
}

esp_err_t comms_send_full_status(const full_status_t *status)
{
    return send_packet(COMMS_TYPE_FULL_STATUS, status, sizeof(*status));
}

esp_err_t comms_send_motor_test(int16_t linear_mmps, int16_t angular_milliradps,
                               int16_t motor1, int16_t motor2, uint8_t flags)
{
    const int16_t values[] = {linear_mmps, angular_milliradps, motor1, motor2};
    uint8_t payload[10] = {COMMS_PROTOCOL_VERSION};
    for (size_t i = 0; i < 4; i++) {
        uint16_t value = (uint16_t)values[i];
        payload[1 + 2*i] = (uint8_t)value;
        payload[2 + 2*i] = (uint8_t)(value >> 8);
    }
    payload[9] = flags;
    return send_packet(COMMS_TYPE_MOTOR_TEST, payload, sizeof(payload));
}
