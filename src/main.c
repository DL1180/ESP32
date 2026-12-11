#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "comms.h"
#include "io_inputs.h"
#include "io_shiftreg.h"
#include "io_modeswitch.h"
#include "io_i2c.h"
#include "io_ultrasonic.h"
#include "io_battery.h"
#include "battery_led.h"
#include "io_sabertooth.h"
#include "safety.h"
#include "drive_control.h"
#include "drive_config.h"

#define COMMAND_TIMEOUT_MS 250
#define STATUS_INTERVAL_US 100000LL
// Verify the physical ADC input voltages before enabling measurements.
#define READ_BATTERY_ADC 0

void app_main(void)
{
    // Motor output is locked until drive_config.h has verified calibration.
    bool motor_ok = io_sabertooth_init() == ESP_OK;
    io_shiftreg_init();
    ESP_ERROR_CHECK(comms_init());
    ESP_ERROR_CHECK(comms_set_timeout(COMMAND_TIMEOUT_MS));
    io_i2c_init();
    bool ultrasonic_ok = io_ultrasonic_init() == ESP_OK;
    io_battery_init();
    bool battery_led_ok = battery_led_init() == ESP_OK;

    int64_t next_status = 0, next_motor = 0;
    bool stop_latched = true, reset_was_high = true;
    pi_cmd_t latest = {0};
    wheelchair_mode_t previous_mode = MODE_INVALID;
    int16_t sent_motor1 = 0, sent_motor2 = 0;
    bool drive_ready = drive_control_ready();

    while (1) {
        // Check timeout before accepting new data, so a reconnect cannot
        // silently resume an old movement.
        if (comms_is_timed_out()) stop_latched = true;
        comms_poll();
        bool stop_request = comms_take_stop_request();
        pi_cmd_t cmd;
        bool fresh = comms_get_latest_cmd(&cmd);
        if (fresh) latest = cmd;

        io_inputs_t inputs = io_inputs_read();
        io_modeswitch_update(inputs.raw_bits);
        wheelchair_mode_t mode = io_modeswitch_get();
        if (mode != previous_mode) stop_latched = true;
        previous_mode = mode;

        if (ultrasonic_ok) io_ultrasonic_update();
        ultrasonic_ok = io_ultrasonic_is_ready();

        ultrasonic_reading_t us[ULTRASONIC_SENSOR_COUNT] = {0};
        for (int i = 0; i < ULTRASONIC_SENSOR_COUNT; i++)
            io_ultrasonic_get(i, &us[i]);

        bool timed_out = comms_is_timed_out();
        bool enabled = (latest.flags & CMD_ENABLE_MOTORS) != 0;
        bool reset = (latest.flags & CMD_RESET_STOP) != 0;
        bool mode_matches = latest.mode == (uint8_t)mode;
        uint8_t flags = safety_check(us,
            inputs.deadman_pressed || inputs.sabertooth_fault ||
            inputs.joystick_conflict,
            timed_out, mode != MODE_INVALID && mode_matches);

        if (flags || !motor_ok || !ultrasonic_ok || !drive_ready)
            stop_latched = true;
        // An explicit disable latches STOP. A neutral reset is separate.
        // Also retain a stop if a later enable arrives in the same poll.
        if ((!enabled && !reset) || (stop_request && enabled))
            stop_latched = true;

        if (fresh) {
            bool neutral = latest.linear_mmps == 0 && latest.angular_milliradps == 0;
            if (reset && !reset_was_high && neutral && !enabled &&
                inputs.joystick_raw == 0 && !flags && motor_ok &&
                ultrasonic_ok && drive_ready)
                stop_latched = false;
            reset_was_high = reset;
        }

        int16_t linear = 0, angular = 0;
        int16_t motor1 = 0, motor2 = 0;
        if (drive_ready && motor_ok && ultrasonic_ok && !stop_latched &&
            !flags && enabled && !reset && !stop_request) {
            if (mode == MODE_MANUAL || mode == MODE_ASSISTED) {
                linear = inputs.joystick_linear * JOYSTICK_SPEED_MMPS;
                angular = inputs.joystick_turn * JOYSTICK_TURN_MRADPS;
            } else if (mode == MODE_AUTONOMOUS) {
                linear = latest.linear_mmps;
                angular = latest.angular_milliradps;
            }
            drive_calculate(linear, angular, &motor1, &motor2);
        }

        // Send immediately on a change (especially stop); refresh every 20 ms.
        int64_t now = esp_timer_get_time();
        if (now >= next_motor || motor1 != sent_motor1 || motor2 != sent_motor2) {
            if (io_sabertooth_set_motors(motor1, motor2) == ESP_OK) {
                sent_motor1 = motor1;
                sent_motor2 = motor2;
            } else {
                motor_ok = false;
                stop_latched = true;
                // Last successful command is not proof of actual motor output.
                if (io_sabertooth_stop() == ESP_OK)
                    sent_motor1 = sent_motor2 = 0;
            }
            next_motor = now + 20000;
        }
        // Do not send diagnostic queries after a motor UART failure.
        if (motor_ok) io_sabertooth_poll();

        // Decode charger pins every loop; advance ADC conversion when enabled.
        io_battery_update(inputs.raw_bits, READ_BATTERY_ADC);
        now = esp_timer_get_time();
        if (now >= next_status) {
            if (battery_led_ok) (void)io_battery_update_leds();
            battery_status_t battery = io_battery_get();
            sabertooth_readings_t saber = motor_ok ? io_sabertooth_get() :
                (sabertooth_readings_t){0};
            full_status_t status = {0};
            status.mode = (uint8_t)mode;
            status.input_bits = inputs.raw_bits;
            status.safety_flags = flags | (!drive_ready ? SAFETY_INHIBITED : 0) |
                (stop_latched ? SAFETY_LATCHED : 0);
            status.fault_flags = (!motor_ok ? 1U : 0) |
                (inputs.sabertooth_fault ? 2U : 0) |
                (!ultrasonic_ok ? 4U : 0);
            for (int i = 0; i < ULTRASONIC_SENSOR_COUNT; i++) {
                io_ultrasonic_get(i, &us[i]);
                status.distance_mm[i] = us[i].valid ?
                    (uint16_t)(us[i].distance_m * 1000.0f + 0.5f) :
                    COMMS_INVALID_DISTANCE;
                status.age_ms[i] = us[i].valid ?
                    (uint16_t)((esp_timer_get_time() - us[i].measured_us) / 1000) :
                    UINT16_MAX;
            }
            status.drive_mv = battery.drive_mv;
            status.logic_mv = battery.logic_mv;
            status.drive_soc = battery.drive_soc;
            status.battery_flags = (battery.voltages_valid ? 1U : 0) |
                (battery.charger_present ? 2U : 0) |
                (battery.charging ? 4U : 0) |
                (battery.charge_complete ? 8U : 0) |
                (battery.charger_fault ? 16U : 0);
            status.saber_valid = saber.valid_mask;
            for (int i = 0; i < 5; i++) status.saber_value[i] = saber.value[i];
            (void)comms_send_full_status(&status);
            // Existing type 03 packet: requested velocity and last successful UART command.
            (void)comms_send_motor_test(linear, angular, sent_motor1, sent_motor2,
                (stop_latched ? 1U : 0) | (timed_out ? 2U : 0) |
                (inputs.deadman_pressed ? 4U : 0) |
                (inputs.sabertooth_fault ? 8U : 0) | (motor_ok ? 16U : 0));
            next_status = now + STATUS_INTERVAL_US;
        }
        TickType_t ticks = pdMS_TO_TICKS(5);
        vTaskDelay(ticks > 0 ? ticks : 1);
    }
}
