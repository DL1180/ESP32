idf_component_register(
    SRCS "battery_led.c" "io_battery.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES io_i2c io_shiftreg esp_timer
)
