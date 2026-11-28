#include "comms_interface.h"
#include "driver/usb_serial_jtag.h"

#define COMMS_USB_RX_BUF_SIZE    256
#define COMMS_USB_TX_BUF_SIZE    256

esp_err_t comms_usb_init(void)
{
    usb_serial_jtag_driver_config_t cfg = {
        .rx_buffer_size = COMMS_USB_RX_BUF_SIZE,
        .tx_buffer_size = COMMS_USB_TX_BUF_SIZE,
    };

    return usb_serial_jtag_driver_install(&cfg);
}

int comms_usb_read(uint8_t *data, size_t len)
{
    // Return immediately if no bytes are available.
    return usb_serial_jtag_read_bytes(data, len, 0);
}

int comms_usb_write(const uint8_t *data, size_t len)
{
    // Return the number of bytes accepted without waiting.
    return usb_serial_jtag_write_bytes(data, len, 0);
}