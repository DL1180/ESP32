#include "ultrasonic_echo.h"
#include "driver/gpio.h"
#include <stddef.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#define ECHO_GPIO GPIO_NUM_4

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static volatile bool capturing, rising, complete;
static volatile int64_t rise_time, fall_time;
static bool service_ready, handler_added;

static void echo_edge(void *unused)
{
    (void)unused;
    int level = gpio_get_level(ECHO_GPIO);
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL_ISR(&lock);
    if (capturing) {
        if (level && !rising) {
            rise_time = now;
            rising = true;
        } else if (!level && rising) {
            fall_time = now;
            complete = true;
            capturing = false;
        }
    }
    portEXIT_CRITICAL_ISR(&lock);
}

void ultrasonic_echo_stop(void)
{
    gpio_intr_disable(ECHO_GPIO);
    portENTER_CRITICAL(&lock);
    capturing = false;
    portEXIT_CRITICAL(&lock);
}

esp_err_t ultrasonic_echo_init(void)
{
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << ECHO_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&config);
    if (err != ESP_OK) return err;

    if (!service_ready) {
        err = gpio_install_isr_service(0);
        // ESP_ERR_INVALID_STATE means another module owns the service.
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
        service_ready = true;
    }
    if (!handler_added) {
        err = gpio_isr_handler_add(ECHO_GPIO, echo_edge, NULL);
        if (err != ESP_OK) return err;
        handler_added = true;
    }
    err = gpio_set_intr_type(ECHO_GPIO, GPIO_INTR_ANYEDGE);
    if (err != ESP_OK) return err;
    ultrasonic_echo_stop();
    return ESP_OK;
}

esp_err_t ultrasonic_echo_start(void)
{
    // Called only after selecting the mux and confirming ECHO is LOW.
    ultrasonic_echo_stop();
    portENTER_CRITICAL(&lock);
    rise_time = fall_time = 0;
    rising = complete = false;
    capturing = true;
    portEXIT_CRITICAL(&lock);
    esp_err_t err = gpio_intr_enable(ECHO_GPIO);
    if (err != ESP_OK) ultrasonic_echo_stop();
    return err;
}

bool ultrasonic_echo_result(int64_t *rise_us, int64_t *fall_us)
{
    if (!rise_us || !fall_us) return false;
    portENTER_CRITICAL(&lock);
    bool ready = complete;
    *rise_us = rise_time;
    *fall_us = fall_time;
    portEXIT_CRITICAL(&lock);
    return ready;
}
