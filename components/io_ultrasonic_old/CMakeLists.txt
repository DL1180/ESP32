idf_component_register(
    SRCS "io_ultrasonic.c"
    INCLUDE_DIRS "."
    REQUIRES io_i2c driver esp_timer
)
