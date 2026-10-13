#include "comms.h"
#include "driver/uart.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "comms";

#define COMMS_UART_PORT      UART_NUM_0   // USB-CDC / Serial JTAG
#define COMMS_UART_BAUD      115200
#define COMMS_RX_BUF_SIZE    256
#define COMMS_TX_BUF_SIZE    256

// ---- RX state machine ----
typedef enum {
    RX_WAIT_START = 0,
    RX_WAIT_TYPE,
    RX_WAIT_LEN,
    RX_WAIT_PAYLOAD,
    RX_WAIT_CHK
} rx_state_t;

static rx_state_t  s_rx_state      = RX_WAIT_START;
static uint8_t     s_rx_type       = 0;
static uint8_t     s_rx_len        = 0;
static uint8_t     s_rx_buf[COMMS_RX_BUF_SIZE];
static uint8_t     s_rx_index      = 0;
static uint8_t     s_rx_chk        = 0;

// ---- Latest command from Pi ----
static pi_cmd_t    s_latest_cmd;
static bool        s_cmd_valid     = false;
static uint32_t    s_cmd_seq       = 0;
static uint32_t    s_cmd_seq_seen  = 0;

// ---- Helpers ----

static uint8_t comms_calc_chk(const uint8_t *data, uint8_t len)
{
    uint8_t chk = 0;
    for (int i = 0; i < len; i++) {
        chk ^= data[i];
    }
    return chk;
}

static void comms_handle_packet(uint8_t type, const uint8_t *payload, uint8_t len)
{
    if (type == COMMS_TYPE_CMD) {
        if (len != sizeof(pi_cmd_t)) {
            ESP_LOGW(TAG, "CMD len mismatch: got %u, expected %u", len, (unsigned)sizeof(pi_cmd_t));
            return;
        }
        memcpy(&s_latest_cmd, payload, sizeof(pi_cmd_t));
        s_cmd_valid = true;
        s_cmd_seq++;
    } else {
        // Unknown type for now
        ESP_LOGW(TAG, "Unknown packet type: 0x%02X", type);
    }
}

static void comms_process_byte(uint8_t b)
{
    switch (s_rx_state) {
    case RX_WAIT_START:
        if (b == COMMS_START_BYTE) {
            s_rx_state = RX_WAIT_TYPE;
            s_rx_chk   = b;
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
        if (s_rx_len == 0 || s_rx_len > COMMS_RX_BUF_SIZE) {
            // invalid length, reset
            s_rx_state = RX_WAIT_START;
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

    case RX_WAIT_CHK:
        if (b == s_rx_chk) {
            // valid packet
            comms_handle_packet(s_rx_type, s_rx_buf, s_rx_len);
        } else {
            ESP_LOGW(TAG, "Checksum error");
        }
        s_rx_state = RX_WAIT_START;
        break;

    default:
        s_rx_state = RX_WAIT_START;
        break;
    }
}

// ---- Public API implementation ----

void comms_init(void)
{
    uart_config_t cfg = {
        .baud_rate = COMMS_UART_BAUD,   // ignored by USB-CDC but required
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE
    };

    ESP_ERROR_CHECK(uart_driver_install(COMMS_UART_PORT,
                                        COMMS_RX_BUF_SIZE,
                                        COMMS_TX_BUF_SIZE,
                                        0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(COMMS_UART_PORT, &cfg));

    // No uart_set_pin() needed for USB-CDC

    s_rx_state = RX_WAIT_START;
    s_cmd_valid = false;
    s_cmd_seq = 0;
    s_cmd_seq_seen = 0;

    ESP_LOGI(TAG, "comms initialized on USB-CDC (UART0)");
}

void comms_poll(void)
{
    uint8_t buf[64];
    int n = uart_read_bytes(COMMS_UART_PORT, buf, sizeof(buf), 0);
    if (n <= 0) return;

    for (int i = 0; i < n; i++) {
        comms_process_byte(buf[i]);
    }
}

bool comms_get_latest_cmd(pi_cmd_t *out)
{
    if (!s_cmd_valid) return false;
    if (s_cmd_seq == s_cmd_seq_seen) return false;

    if (out) {
        *out = s_latest_cmd;
    }
    s_cmd_seq_seen = s_cmd_seq;
    return true;
}

void comms_send_status(const esp_status_t *status)
{
    if (!status) return;

    uint8_t payload[sizeof(esp_status_t)];
    memcpy(payload, status, sizeof(esp_status_t));

    uint8_t len = sizeof(esp_status_t);
    uint8_t frame[3 + sizeof(esp_status_t) + 1]; // start + type + len + payload + chk
    uint8_t idx = 0;

    frame[idx++] = COMMS_START_BYTE;
    frame[idx++] = COMMS_TYPE_STATUS;
    frame[idx++] = len;

    memcpy(&frame[idx], payload, len);
    idx += len;

    uint8_t chk = comms_calc_chk(frame, idx);
    frame[idx++] = chk;

    uart_write_bytes(COMMS_UART_PORT, (const char *)frame, idx);
}
