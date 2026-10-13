#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

// Component headers 

#include "io_i2c.h"
#include "io_shiftreg.h"
#include "io_deadman.h"
#include "io_modeswitch.h"
#include "io_ultrasonic.h"
#include "io_sabertooth.h"
#include "comms.h"
#include "safety.h"

static const char *TAG = "MAIN";

//===========================================================
// Initialization
//===========================================================
static void init_system(void) {
    ESP_LOGI(TAG, "Initializing components...");

    // Input modules
    io_shiftreg_init();
    io_deadman_init();
    io_modeswitch_init();

    // Direct sensors
    io_ultrasonic_init();

    // Motor driver
    io_sabertooth_init();

    //Commmunication with Raspberry Pi
    comms_init();

    // Safety systems
    safety_init();

    ESP_LOGI(TAG, "Initialization complete.");
}

static void control_task(void *arg)
{
    const TickType_t period = pdMS_TO_TICKS(5); // 200 Hz control loop
    TickType_t last_wake = xTaskGetTickCount();

    while (1) {
        // --- Read Inputs --- 
        uint16_t bits = io_shiftreg_read();
        bool deadman = deadman_read();
        mode_t mode = io_modeswitch_get();

        // --- Read sensors --- 
        ultrasonic_update();
        ultrasonic_data_t us = ultrasonic_get_data();

        // --- Safety Logic ---
        safety_state_t safe = safety_evaluate(deadman, mode, joystick, &us);

        // --- Communicate with Pi ---
        comms_send_state(bits, deadman, mode, &us, safe);
        comms_receive_commands(); //non-blocking receive

        // --- Apply motor commands (Sabertooth) ---
        safety_apply_motor_output(safe);

        vTaskDelayUntil(&last_wake, period);
    }   
}

// ===========================================================
// Main entry point
// ===========================================================

void app_main()
{
    ESP_LOGI(TAG, "Wheelchair Control System Starting...");

    init_system();
    // Create the main control task loop
    xTaskCreate(control_task, "control_task", 4096, NULL, 5, NULL, 1);
    // The control task will run indefinitely, so we don't need to do anything else here.
    // If we wanted to, we could create additional tasks here for other functions (e.g., diagnostics, logging, etc.)
    // We specify that it will run on Core 1 to keep the main control loop separate from any Wi-Fi or Bluetooth tasks that might run on Core 0.
    // Note: The stack size of 4096 bytes is a starting point and may need to be adjusted based on the actual memory usage of the control task.
    // The priority of 5 is chosen to ensure that the control task has sufficient priority to run reliably, but this may also need to be adjusted based on the overall task scheduling in the system.
    // app_main returns, but FreeRTOS will keep running the control task indefinitely.

    comms_init();

    while (1) {
        // Process incoming bytes from Pi
        comms_poll();

        // Check for new command
        pi_cmd_t cmd;
        if (comms_get_latest_cmd(&cmd)) {
            // Apply mode, flags, and velocity to your Sabertooth control
        }

        // Periodically send status (e.g., every 20 ms)
        static uint32_t last_ms = 0;
        uint32_t now_ms = (xTaskGetTickCount() * 1000) / configTICK_RATE_HZ;
        if (now_ms - last_ms >= 20) {
            last_ms = now_ms;

            esp_status_t st = {0};
            st.version      = 1;
            // fill from battery monitor, deadman, ultrasonic, rails, etc.

            comms_send_status(&st);
        }

        vTaskDelay(pdMS_TO_TICKS(1));
    }
}
