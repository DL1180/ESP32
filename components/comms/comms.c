#include "comms.h"
#include "comms_interface.h"
#include "esp_timer.h"

#include <stddef.h>
#include <string.h>

#define COMMS_RX_BUF_SIZE          256

// Starting value for bench testing; tune for your control system.
#define COMMS_DEFAULT_TIMEOUT_MS   500

// Discard an incomplete packet after a gap this long.
#define COMMS_RX_TIMEOUT_MS        100

// Keep the amount of RX work bounded per poll.
#define COMMS_RX_CHUNKS_PER_POLL   4

// Confirm that both payloads fit in the one-byte length field.
_Static_assert(sizeof(pi_cmd_t) == 7,
               "Pi command layout changed");

_Static_assert(sizeof(esp_status_t) == 19,
               "ESP status layout changed");

// ---- Selected connection ----
static comms_link_t s_link = COMMS_LINK_USB;
static bool s_initialized = false;

// ---- RX state machine ----
typedef enum {
    RX_WAIT_START = 0,
    RX_WAIT_TYPE,
    RX_WAIT_LEN,
    RX_WAIT_PAYLOAD,
    RX_WAIT_CHK
} rx_state_t;

static rx_state_t s_rx_state = RX_WAIT_START;
static uint8_t s_rx_type = 0;
static uint8_t s_rx_len = 0;
static uint8_t s_rx_buf[COMMS_RX_BUF_SIZE];
static uint8_t s_rx_index = 0;
static uint8_t s_rx_chk = 0;
static int64_t s_rx_last_byte_us = 0;

// ---- Latest command from Pi ----
static pi_cmd_t s_latest_cmd;
static bool s_cmd_valid = false;
static bool s_cmd_new = false;
static bool s_stop_request = false;
static int64_t s_last_cmd_us = 0;

static uint32_t s_timeout_ms = COMMS_DEFAULT_TIMEOUT_MS;

// ---- Pending status packet ----
_Static_assert(sizeof(full_status_t) == 55, "Full status layout changed");
static uint8_t s_tx_frame[3 + sizeof(full_status_t) + 1];
static size_t s_tx_len = 0;
static size_t s_tx_offset = 0;

// ---- Transport helpers ----

static int comms_read_bytes(uint8_t *data, size_t len)
{
    if (s_link == COMMS_LINK_USB) {
        return comms_usb_read(data, len);
    }

    return comms_uart_read(data, len);
}

static int comms_write_bytes(const uint8_t *data, size_t len)
{
    if (s_link == COMMS_LINK_USB) {
        return comms_usb_write(data, len);
    }

    return comms_uart_write(data, len);
}

// ---- Packet helpers ----

static uint8_t comms_calc_chk(const uint8_t *data, size_t len)
{
    uint8_t chk = 0;

    for (size_t i = 0; i < len; i++) {
        chk ^= data[i];
    }

    return chk;
}

static void comms_reset_rx(void)
{
    s_rx_state = RX_WAIT_START;
    s_rx_type = 0;
    s_rx_len = 0;
    s_rx_index = 0;
    s_rx_chk = 0;
}

static void comms_flush_tx(void)
{
    if (s_tx_len == 0) {
        return;
    }

    size_t remaining = s_tx_len - s_tx_offset;

    int n = comms_write_bytes(
        &s_tx_frame[s_tx_offset],
        remaining
    );

    if (n <= 0) {
        // Keep the pending bytes for the next poll.
        return;
    }

    s_tx_offset += (size_t)n;

    if (s_tx_offset >= s_tx_len) {
        s_tx_len = 0;
        s_tx_offset = 0;
    }
}

static void comms_handle_packet(
    uint8_t type,
    const uint8_t *payload,
    uint8_t len)
{
    if (type != COMMS_TYPE_CMD ||
        len != sizeof(pi_cmd_t)) {
        return;
    }

    pi_cmd_t cmd;
    memcpy(&cmd, payload, sizeof(cmd));

    // Reject invalid commands and remember stop requests even in a batch.
    if (cmd.version != COMMS_PROTOCOL_VERSION || cmd.mode > 2 ||
        (cmd.flags & ~(CMD_ENABLE_MOTORS | CMD_RESET_STOP))) {
        s_stop_request = true;
        s_cmd_valid = false;
        s_cmd_new = false;
        return;
    }
    if (!(cmd.flags & CMD_ENABLE_MOTORS) || (cmd.flags & CMD_RESET_STOP))
        s_stop_request = true;

    // Mode, flags, and velocity limits must still be
    // validated by the control/safety layer.
    s_latest_cmd = cmd;
    s_cmd_valid = true;
    s_cmd_new = true;
    s_last_cmd_us = esp_timer_get_time();
}

static void comms_process_byte(uint8_t b)
{
    switch (s_rx_state) {
    case RX_WAIT_START:
        if (b == COMMS_START_BYTE) {
            s_rx_state = RX_WAIT_TYPE;
            s_rx_chk = b;
        }
        break;

    case RX_WAIT_TYPE:
        s_rx_type = b;
        s_rx_chk ^= b;
        s_rx_state = RX_WAIT_LEN;
        break;

    case RX_WAIT_LEN:
        s_rx_len = b;
        s_rx_chk ^= b;

        // Only command packets are accepted from the Pi.
        if (s_rx_type != COMMS_TYPE_CMD ||
            s_rx_len != sizeof(pi_cmd_t)) {
            comms_reset_rx();
        } else {
            s_rx_index = 0;
            s_rx_state = RX_WAIT_PAYLOAD;
        }
        break;

    case RX_WAIT_PAYLOAD:
        s_rx_buf[s_rx_index++] = b;
        s_rx_chk ^= b;

        if (s_rx_index >= s_rx_len) {
            s_rx_state = RX_WAIT_CHK;
        }
        break;

    case RX_WAIT_CHK: {
        bool checksum_ok = (b == s_rx_chk);

        if (checksum_ok) {
            comms_handle_packet(
                s_rx_type,
                s_rx_buf,
                s_rx_len
            );
        }

        comms_reset_rx();

        // A failed checksum byte might actually be the
        // start of the next packet after a missing byte.
        if (!checksum_ok && b == COMMS_START_BYTE) {
            s_rx_state = RX_WAIT_TYPE;
            s_rx_chk = b;
        }
        break;
    }

    default:
        comms_reset_rx();
        break;
    }
}

// ---- Public API implementation ----

esp_err_t comms_init(comms_link_t link)
{
    if (link != COMMS_LINK_USB &&
        link != COMMS_LINK_UART) {
        return ESP_ERR_INVALID_ARG;
    }

    if (s_initialized) {
        // Repeating the same initialization is harmless.
        // Changing connection requires restarting.
        return (link == s_link)
            ? ESP_OK
            : ESP_ERR_INVALID_STATE;
    }

    esp_err_t err;

    if (link == COMMS_LINK_USB) {
        err = comms_usb_init();
    } else {
        err = comms_uart_init();
    }

    if (err != ESP_OK) {
        return err;
    }

    s_link = link;
    comms_reset_rx();

    memset(&s_latest_cmd, 0, sizeof(s_latest_cmd));
    s_cmd_valid = false;
    s_cmd_new = false;
    s_last_cmd_us = 0;
    s_stop_request = false;
    s_rx_last_byte_us = 0;

    s_tx_len = 0;
    s_tx_offset = 0;

    s_initialized = true;
    return ESP_OK;
}

void comms_poll(void)
{
    if (!s_initialized) {
        return;
    }

    int64_t now_us = esp_timer_get_time();

    if (s_rx_state != RX_WAIT_START &&
        now_us - s_rx_last_byte_us >=
            (int64_t)COMMS_RX_TIMEOUT_MS * 1000) {
        comms_reset_rx();
    }

    uint8_t buf[64];

    for (int chunk = 0;
         chunk < COMMS_RX_CHUNKS_PER_POLL;
         chunk++) {
        int n = comms_read_bytes(buf, sizeof(buf));

        if (n <= 0) {
            break;
        }

        for (int i = 0; i < n; i++) {
            s_rx_last_byte_us = esp_timer_get_time();
            comms_process_byte(buf[i]);
        }
    }

    // Never deliver an expired command as a new command.
    if (comms_is_timed_out()) {
        s_cmd_new = false;
    }

    comms_flush_tx();
}

bool comms_is_timed_out(void)
{
    if (!s_initialized || !s_cmd_valid) {
        return true;
    }

    int64_t age_us = esp_timer_get_time() - s_last_cmd_us;

    return age_us >= (int64_t)s_timeout_ms * 1000;
}

esp_err_t comms_set_timeout(uint32_t timeout_ms)
{
    if (timeout_ms == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    s_timeout_ms = timeout_ms;
    return ESP_OK;
}

bool comms_get_latest_cmd(pi_cmd_t *out)
{
    if (!out || !s_cmd_new || comms_is_timed_out()) {
        return false;
    }

    *out = s_latest_cmd;
    s_cmd_new = false;
    return true;
}

esp_err_t comms_send_status(const esp_status_t *status)
{
    if (!status) {
        return ESP_ERR_INVALID_ARG;
    }

    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    comms_flush_tx();

    if (s_tx_len != 0) {
        // Do not overwrite a partially transmitted packet.
        return ESP_ERR_NO_MEM;
    }

    esp_status_t payload = *status;
    payload.version = COMMS_PROTOCOL_VERSION;

    uint8_t len = (uint8_t)sizeof(payload);
    size_t idx = 0;

    s_tx_frame[idx++] = COMMS_START_BYTE;
    s_tx_frame[idx++] = COMMS_TYPE_STATUS;
    s_tx_frame[idx++] = len;

    memcpy(&s_tx_frame[idx], &payload, len);
    idx += len;

    uint8_t chk = comms_calc_chk(s_tx_frame, idx);
    s_tx_frame[idx++] = chk;

    s_tx_len = idx;
    s_tx_offset = 0;

    comms_flush_tx();
    return ESP_OK;
}
esp_err_t comms_send_motor_test(
    int16_t linear_mmps,
    int16_t angular_milliradps,
    int16_t motor1,
    int16_t motor2,
    uint8_t status_flags)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    comms_flush_tx();
    if (s_tx_len != 0) {
        return ESP_ERR_NO_MEM;
    }

    const int16_t values[] = {
        linear_mmps, angular_milliradps, motor1, motor2
    };

    size_t idx = 0;
    s_tx_frame[idx++] = COMMS_START_BYTE;
    s_tx_frame[idx++] = COMMS_TYPE_MOTOR_TEST;
    s_tx_frame[idx++] = 10;  // Version + four int16 values + flags
    s_tx_frame[idx++] = COMMS_PROTOCOL_VERSION;

    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
        uint16_t value = (uint16_t)values[i];
        s_tx_frame[idx++] = (uint8_t)(value & 0xFF);
        s_tx_frame[idx++] = (uint8_t)(value >> 8);
    }

    s_tx_frame[idx++] = status_flags;
    uint8_t checksum = comms_calc_chk(s_tx_frame, idx);
    s_tx_frame[idx++] = checksum;

    s_tx_len = idx;
    s_tx_offset = 0;
    comms_flush_tx();
    return ESP_OK;
}

esp_err_t comms_send_full_status(const full_status_t *status)
{
    if (!status) return ESP_ERR_INVALID_ARG;
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    comms_flush_tx();
    if (s_tx_len != 0) return ESP_ERR_NO_MEM;

    full_status_t payload = *status;
    payload.version = COMMS_PROTOCOL_VERSION;
    s_tx_frame[0] = COMMS_START_BYTE;
    s_tx_frame[1] = COMMS_TYPE_FULL_STATUS;
    s_tx_frame[2] = sizeof(payload);
    memcpy(s_tx_frame + 3, &payload, sizeof(payload));
    s_tx_len = 3 + sizeof(payload);
    s_tx_frame[s_tx_len] = comms_calc_chk(s_tx_frame, s_tx_len);
    s_tx_len++;
    s_tx_offset = 0;
    comms_flush_tx();
    return ESP_OK;
}


bool comms_take_stop_request(void)
{
    bool stop = s_stop_request;
    s_stop_request = false;
    return stop;
}
