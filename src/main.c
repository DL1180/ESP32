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
#include "io_sabertooth.h"
#include "safety.h"

#define PI_LINK COMMS_LINK_USB
#define COMMAND_TIMEOUT_MS 250
#define STATUS_INTERVAL_US 100000LL
#define BATTERY_INTERVAL_US 1000000LL
// Check the ADC input voltages before enabling this.
#define READ_BATTERY_ADC 0

void app_main(void)
{
    // Stationary test: no nonzero motor commands.
    bool motor_ok = io_sabertooth_init() == ESP_OK;
    io_shiftreg_init();
    ESP_ERROR_CHECK(comms_init(PI_LINK));
    ESP_ERROR_CHECK(comms_set_timeout(COMMAND_TIMEOUT_MS));
    io_i2c_init();
    bool ultrasonic_ok = io_ultrasonic_init() == ESP_OK;
    io_battery_init();

    int64_t next_status = 0, next_battery = 0, next_stop = 0;
    bool stop_latched = true, reset_was_high = true;

    while (1) {
        comms_poll();
        io_inputs_t inputs = io_inputs_read();
        io_modeswitch_update(inputs.raw_bits);
        wheelchair_mode_t mode = io_modeswitch_get();

        // Repeat zero commands without flooding the motor UART.
        int64_t now = esp_timer_get_time();
        if (now >= next_stop) {
            if (io_sabertooth_stop() != ESP_OK) motor_ok = false;
            next_stop = now + 20000;
        }
        io_sabertooth_poll();
        if (ultrasonic_ok) io_ultrasonic_update();

        ultrasonic_reading_t us[ULTRASONIC_SENSOR_COUNT] = {0};
        for (int i = 0; i < ULTRASONIC_SENSOR_COUNT; i++)
            io_ultrasonic_get(i, &us[i]);

        uint8_t flags = safety_check(us,
            inputs.deadman_pressed || inputs.sabertooth_fault,
            comms_is_timed_out(), mode != MODE_INVALID);
        if (flags || !motor_ok) stop_latched = true;

        pi_cmd_t cmd;
        if (comms_get_latest_cmd(&cmd)) {
            bool reset = (cmd.flags & 2U) != 0;
            bool neutral = cmd.linear_mmps == 0 && cmd.angular_milliradps == 0;
            if (reset && !reset_was_high && neutral && !(cmd.flags & 1U)
                && !flags && motor_ok && cmd.mode == (uint8_t)mode)
                stop_latched = false;
            reset_was_high = reset;
        }

        now = esp_timer_get_time();
        // ADC conversions can delay this loop; disabled for the first test.
        if (READ_BATTERY_ADC && now >= next_battery) {
            io_battery_update(inputs.raw_bits);
            next_battery = now + BATTERY_INTERVAL_US;
        }
        if (now >= next_status) {
            battery_status_t battery = io_battery_get();
            sabertooth_readings_t saber = io_sabertooth_get();
            full_status_t status = {0};
            status.mode = (uint8_t)mode;
            status.input_bits = inputs.raw_bits;
            status.safety_flags = flags | SAFETY_INHIBITED |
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
            next_status = now + STATUS_INTERVAL_US;
        }
        TickType_t ticks = pdMS_TO_TICKS(5);
        vTaskDelay(ticks > 0 ? ticks : 1);
    }
}
