idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES comms io_inputs io_shiftreg io_sabertooth esp_timer
)