//The Raspberry Pi will see the ESP32-S3 as /dev/ttyACM0
#pragma once

#include <stdint.h>
#include <stdbool.h>

// ---- Protocol constants ----
#define COMMS_START_BYTE   0xAA

#define COMMS_TYPE_CMD     0x01  // Pi -> ESP32
#define COMMS_TYPE_STATUS  0x02  // ESP32 -> Pi

// ---- Pi -> ESP32 command payload ----
typedef struct __attribute__((packed)) {
    uint8_t  version;            // protocol version
    uint8_t  mode;               // 0=idle,1=manual,2=auto,3=fault, etc.
    uint8_t  flags;              // bit0=motors_enable, bit1=clear_faults, etc.
    int16_t  linear_mmps;        // forward/backward velocity
    int16_t  angular_milliradps; // turn rate
} pi_cmd_t;

// ---- ESP32 -> Pi status payload ----
typedef struct __attribute__((packed)) {
    uint8_t  version;
    uint8_t  mode;           // current mode
    uint8_t  safety_flags;   // bit0=deadman_ok, bit1=estop_latched, ...
    uint8_t  fault_flags;    // driver/sensor faults

    uint16_t batt_mv;
    int16_t  batt_ma;
    uint8_t  batt_soc;
    uint8_t  batt_flags;     // low, critical, charging, etc.

    uint16_t us_front_mm;
    uint16_t us_rear_mm;
    uint16_t us_left_mm;
    uint16_t us_right_mm;

    uint8_t  rail_flags;     // 5V/12V/logic OK bits
} esp_status_t;

// ---- Public API ----

// Initialize USB-CDC-backed UART0 and internal state
void comms_init(void);

// Call this frequently from a task/loop to process incoming bytes
void comms_poll(void);

// Returns true if a *new* command from Pi has been parsed since last call
bool comms_get_latest_cmd(pi_cmd_t *out);

// Send a status packet to the Pi (non-blocking write to USB CDC)
void comms_send_status(const esp_status_t *status);
