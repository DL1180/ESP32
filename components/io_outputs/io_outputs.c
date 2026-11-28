#include "io_outputs.h"

esp_err_t io_outputs_init(bool initial_high)
{
    // Set the initial output level before enabling the output.
    esp_err_t err = gpio_set_level(
        OUTPUT_POWER_ENABLE_GPIO,
        initial_high ? 1 : 0
    );

    if (err != ESP_OK) {
        return err;
    }

    return gpio_set_direction(
        OUTPUT_POWER_ENABLE_GPIO,
        GPIO_MODE_OUTPUT
    );
}

esp_err_t io_outputs_set_power_level(bool high)
{
    return gpio_set_level(
        OUTPUT_POWER_ENABLE_GPIO,
        high ? 1 : 0
    );
}