//12 valid bits, 0-11,
#include "io_shiftreg.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"

#define PIN_PL   3   // Parallel load (active low)
#define PIN_CP   2   // Clock
#define PIN_Q7   1   // Serial data in (to ESP32)

/* Bitmap for shift register:
   0: Mode: Manual
   1: Mode: Assisted
   2: Mode: Full Auto
   3: Deadman Switch
   4: Power Good (MCP73871 PG pin, battery charging voltage is good)
   5: Status 1 (MCP73871 STAT1)
   6: Status 2 (MCP73871 STAT2)
   7: Sabertooth Fault (active low)
 
    ===========

   8: Joystick Up
   9: Joystick Left
   10: Joystick Down
   11: Joystick Right
   12: VBUS Active (5V available from USB-C)
   13: Available
   14: Available
   15: Available
   
   */


static uint16_t last_value = 0;

void io_shiftreg_init(void)
{
    gpio_config_t out_cfg = {
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = (1ULL << PIN_PL) | (1ULL << PIN_CP),
        .pull_down_en = 0,
        .pull_up_en = 0,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&out_cfg);

    gpio_config_t in_cfg = {
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = (1ULL << PIN_Q7),
        .pull_down_en = 0,
        .pull_up_en = 0,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&in_cfg);

    // Idle states
    gpio_set_level(PIN_PL, 1);
    gpio_set_level(PIN_CP, 0);
}

static inline void pulse_clock(void)
{
    gpio_set_level(PIN_CP, 1);
    esp_rom_delay_us(1);
    gpio_set_level(PIN_CP, 0);
    esp_rom_delay_us(1);
}

uint16_t io_shiftreg_read(void)
{
    uint16_t value = 0;

    // Latch parallel inputs into both 165s
    gpio_set_level(PIN_PL, 0);
    esp_rom_delay_us(1);
    gpio_set_level(PIN_PL, 1);
    esp_rom_delay_us(1);

    // Shift out 16 bits MSB-first
    for (int i = 0; i < 16; i++) {
        value <<= 1;
        int bit = gpio_get_level(PIN_Q7);
        value |= (bit & 1);
        pulse_clock();
    }

    last_value = value;
    return value;
}

uint16_t io_shiftreg_get_cached(void)
{
    return last_value;
}

static inline bool get_bit(uint16_t v, int bit)
{
    return (v >> bit) & 1;
}

bool shiftreg_deadman(void)
{
    return get_bit(last_value, SR_DEADMAN);
}
bool shiftreg_mode_manual(void)
{
    return get_bit(last_value, SR_MODE_MANUAL);
}

bool shiftreg_mode_assisted(void)
{
    return get_bit(last_value, SR_MODE_ASSISTED);
}

bool shiftreg_mode_fullauto(void)
{
    return get_bit(last_value, SR_MODE_FULLAUTO);
}

bool shiftreg_pg(void)
{
    return get_bit(last_value, SR_PG);
}

bool shiftreg_stat1(void)
{
    return get_bit(last_value, SR_STAT1);
}

bool shiftreg_stat2(void)
{
    return get_bit(last_value, SR_STAT2);
}

bool shiftreg_sabertooth_fault(void)
{
    return get_bit(last_value, SR_SABERTOOTH_FAULT);
}

bool shiftreg_vbus_active(void)
{
    return get_bit(last_value, SR_VBUS_ACTIVE);
}

uint8_t shiftreg_get_joystick(void)
{
    return (last_value >> 8) & 0xFF;
}
