#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "comms.h"
#include "io_inputs.h"
#include "io_shiftreg.h"
#include "io_sabertooth.h"

// Leave at 0 for the first USB and telemetry test.
#define ALLOW_BENCH_MOTION        0

// Set to the measured straight-line wheel speed at BENCH_OUTPUT_LIMIT.
// Zero keeps motion disabled until you supply a measured value.
#define BENCH_SPEED_AT_LIMIT_MMPS 0
#define BENCH_OUTPUT_LIMIT       15

// Set each sign after verifying which direction is physically forward.
#define MOTOR1_FORWARD_SIGN       1
#define MOTOR2_FORWARD_SIGN       1

// These bits must match the Pi sender.
#define CMD_ENABLE_MOTORS         (1U << 0)
#define CMD_RESET_STOP            (1U << 1)

#define COMMAND_TIMEOUT_MS        250
#define TELEMETRY_INTERVAL_US     100000LL

static int16_t bench_output(int16_t linear_mmps)
{
#if ALLOW_BENCH_MOTION && BENCH_SPEED_AT_LIMIT_MMPS > 0
    int32_t speed = linear_mmps;

    if (speed > BENCH_SPEED_AT_LIMIT_MMPS) {
        speed = BENCH_SPEED_AT_LIMIT_MMPS;
    } else if (speed < -BENCH_SPEED_AT_LIMIT_MMPS) {
        speed = -BENCH_SPEED_AT_LIMIT_MMPS;
    }

    return (int16_t)(speed * BENCH_OUTPUT_LIMIT / BENCH_SPEED_AT_LIMIT_MMPS);
#else
    (void)linear_mmps;
    return 0;
#endif
}

void app_main(void)
{
    io_shiftreg_init();
    ESP_ERROR_CHECK(io_sabertooth_init());
    ESP_ERROR_CHECK(comms_init(COMMS_LINK_USB));
    ESP_ERROR_CHECK(comms_set_timeout(COMMAND_TIMEOUT_MS));

    bool stop_latched = true;
    bool reset_was_high = true;
    pi_cmd_t latest = {0};
    int64_t next_telemetry_us = 0;

    while (true) {
        comms_poll();
        io_inputs_t inputs = io_inputs_read();

        pi_cmd_t cmd;
        bool fresh = comms_get_latest_cmd(&cmd);
        bool timed_out = comms_is_timed_out();

        if (fresh) {
            latest = cmd;
        }

        bool stop_input = inputs.deadman_pressed || inputs.sabertooth_fault;
        int16_t motor1 = 0;
        int16_t motor2 = 0;

        if (stop_input || timed_out) {
            stop_latched = true;
        }

        if (fresh) {
            bool reset_high = (cmd.flags & CMD_RESET_STOP) != 0;
            bool enabled = (cmd.flags & CMD_ENABLE_MOTORS) != 0;
            bool neutral = cmd.linear_mmps == 0 && cmd.angular_milliradps == 0;
            bool reset_edge = reset_high && !reset_was_high;
            reset_was_high = reset_high;

            if (reset_edge && neutral && !enabled && !stop_input && !timed_out) {
                stop_latched = false;
            }

            if (!stop_latched && !timed_out && enabled && !reset_high &&
                cmd.angular_milliradps == 0) {
                int16_t output = bench_output(cmd.linear_mmps);
                motor1 = MOTOR1_FORWARD_SIGN * output;
                motor2 = MOTOR2_FORWARD_SIGN * output;
            }
        } else if (!stop_latched && !timed_out) {
            // Hold the last live command between packets.
            if ((latest.flags & CMD_ENABLE_MOTORS) &&
                !(latest.flags & CMD_RESET_STOP) &&
                latest.angular_milliradps == 0) {
                int16_t output = bench_output(latest.linear_mmps);
                motor1 = MOTOR1_FORWARD_SIGN * output;
                motor2 = MOTOR2_FORWARD_SIGN * output;
            }
        }

        esp_err_t tx_err = io_sabertooth_set_motors(motor1, motor2);
        if (tx_err != ESP_OK) {
            stop_latched = true;
            (void)io_sabertooth_stop();
        }

        int64_t now_us = esp_timer_get_time();
        if (now_us >= next_telemetry_us) {
            uint8_t status_flags =
                (stop_latched           ? (1U << 0) : 0) |
                (timed_out              ? (1U << 1) : 0) |
                (inputs.deadman_pressed ? (1U << 2) : 0) |
                (inputs.sabertooth_fault ? (1U << 3) : 0) |
                (tx_err == ESP_OK       ? (1U << 4) : 0);

            (void)comms_send_motor_test(
                latest.linear_mmps, latest.angular_milliradps,
                motor1, motor2, status_flags
            );
            next_telemetry_us = now_us + TELEMETRY_INTERVAL_US;
        }

        TickType_t ticks = pdMS_TO_TICKS(20);
        vTaskDelay(ticks > 0 ? ticks : 1);
    }
}