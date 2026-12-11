idf_component_register(
    SRCS "io_ultrasonic.c" "ultrasonic_echo.c"
    INCLUDE_DIRS "."
    REQUIRES
        io_i2c
        esp_driver_gpio
        esp_timer
        esp_rom
)
