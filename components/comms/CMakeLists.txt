idf_component_register(
    SRCS "comms_usb.c" "comms_uart.c" "comms.c" 
    INCLUDE_DIRS "."
    REQUIRES driver esp_timer
)
