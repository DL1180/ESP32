//The Raspberry Pi will see the ESP32-S3 as /dev/ttyACM0
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

// ---- Protocol constants ----
#define COMMS_START_BYTE         0xAA
#define COMMS_TYPE_CMD           0x01  // Pi -> ESP32
#define COMMS_TYPE_STATUS        0x02  // ESP32 -> Pi

// Must match the version sent by the Pi.
#define COMMS_PROTOCOL_VERSION   1
#define COMMS_TYPE_MOTOR_TEST 0x03
#define CMD_ENABLE_MOTORS (1U << 0)
#define CMD_RESET_STOP    (1U << 1)

// True if a disable/reset or invalid command arrived since the last check.
bool comms_take_stop_request(void);

esp_err_t comms_send_motor_test(
    int16_t linear_mmps,
    int16_t angular_milliradps,
    int16_t motor1,
    int16_t motor2,
    uint8_t status_flags
);

// ---- Connection selection ----
typedef enum {
    COMMS_LINK_USB = 0,
    COMMS_LINK_UART
} comms_link_t;

// ---- Pi -> ESP32 command payload ----
typedef struct __attribute__((packed)) {
    uint8_t version;
    uint8_t mode;
    uint8_t flags;
    int16_t linear_mmps;
    int16_t angular_milliradps;
} pi_cmd_t;

// ---- ESP32 -> Pi status payload ----
typedef struct __attribute__((packed)) {
    uint8_t version;
    uint8_t mode;
    uint8_t safety_flags;
    uint8_t fault_flags;

    uint16_t batt_mv;
    int16_t batt_ma;
    uint8_t batt_soc;
    uint8_t batt_flags;

    uint16_t us_front_mm;
    uint16_t us_rear_mm;
    uint16_t us_left_mm;
    uint16_t us_right_mm;

    uint8_t rail_flags;
} esp_status_t;

// ---- Public API ----

// Initialize one connection at startup.
// Runtime switching is not supported by this module.
esp_err_t comms_init(comms_link_t link);

// Process incoming bytes and continue pending status transmission.
// Call frequently from the same task that uses the other functions.
void comms_poll(void);

// Return a new command only if it has not expired.
bool comms_get_latest_cmd(pi_cmd_t *out);

// True before the first accepted command or after the timeout.
bool comms_is_timed_out(void);

// Configure the command timeout. Zero is rejected.
// Choose this based on the Pi command rate and stopping requirements.
esp_err_t comms_set_timeout(uint32_t timeout_ms);

// Queue one status packet.
// ESP_OK means queued, not confirmed received by the Pi.
// ESP_ERR_NO_MEM means the previous packet is still pending.
esp_err_t comms_send_status(const esp_status_t *status);

// Full status: all eight sensors, battery and motor driver readings.
#define COMMS_TYPE_FULL_STATUS 0x04
#define COMMS_INVALID_DISTANCE UINT16_MAX
typedef struct __attribute__((packed)) {
    uint8_t version, mode, safety_flags, fault_flags;
    uint16_t input_bits;
    uint16_t distance_mm[8];
    uint16_t age_ms[8];
    uint16_t drive_mv, logic_mv;
    uint8_t battery_flags, drive_soc, saber_valid;
    int16_t saber_value[5];
} full_status_t;

esp_err_t comms_send_full_status(const full_status_t *status);
