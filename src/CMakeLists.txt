idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES comms io_inputs io_shiftreg io_modeswitch io_i2c
        io_ultrasonic_old io_battery io_sabertooth safety drive_control esp_timer
)
