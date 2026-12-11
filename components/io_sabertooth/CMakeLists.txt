idf_component_register(
    SRCS "io_sabertooth.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_driver_uart esp_timer
)