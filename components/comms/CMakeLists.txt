idf_component_register(
    SRCS
        "comms.c"
        "comms_usb.c"
        "comms_uart.c"
    INCLUDE_DIRS "."
    REQUIRES
        esp_driver_uart
        esp_driver_usb_serial_jtag
        esp_timer
)
