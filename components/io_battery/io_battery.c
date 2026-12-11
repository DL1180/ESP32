#include "io_battery.h"
#include "io_i2c.h"
#include "io_shiftreg.h"
#include "battery_led.h"
#include "esp_timer.h"

#define ADS1115_CONVERSION_REG 0x00
#define ADS1115_CONFIG_REG     0x01
// Single shot, 128 SPS, PGA +/-4.096 V, 125 uV/count.
#define ADS1115_AIN0_CONFIG    0xC383
#define ADS1115_AIN1_CONFIG    0xD383
#define ADC_WAIT_US            15000LL
#define ADC_TIMEOUT_US        100000LL
#define BATTERY_INTERVAL_US  1000000LL
#define BATTERY_MAX_AGE_US   3000000LL

// Provisional warning levels only, NOT battery protection or SOC limits.
// Verify against the actual batteries and measured voltage under load.
#define DRIVE_LOW_MV   24000
#define DRIVE_CLEAR_MV 24500
#define LOGIC_LOW_MV    3400
#define LOGIC_CLEAR_MV  3500

static battery_status_t status;
static enum { IDLE, WAIT_LOGIC, READ_LOGIC, START_DRIVE,
              WAIT_DRIVE, READ_DRIVE } adc_state;
static int64_t next_sample, ready_at, deadline, measured_at;
static uint16_t pending_logic_mv;
static bool drive_low_latched, logic_low_latched;

static void update_charger(uint16_t bits)
{
    bool pg = !(bits & (1U << SR_PG));
    bool s1 = !(bits & (1U << SR_STAT1));
    bool s2 = !(bits & (1U << SR_STAT2));

    // MCP73871 Table 5-1; open-drain outputs require pull-ups.
    status.charger_present = pg;
    status.charging = pg && s1 && !s2;
    status.charge_complete = pg && !s1 && s2;
    status.charger_fault = pg && s1 && s2;
    status.charger_low = !pg && s1 && !s2;
    status.charger_valid = pg || !s2;
}

static void invalidate_adc(bool fault)
{
    status.voltages_valid = false;
    status.drive_mv = status.logic_mv = 0;
    status.drive_low = status.logic_low = false;
    status.adc_fault = fault;
}

static void adc_failed(void)
{
    invalidate_adc(true);
    adc_state = IDLE;
    next_sample = esp_timer_get_time() + BATTERY_INTERVAL_US;
}

static void start_conversion(uint16_t config, int next_state)
{
    if (io_i2c_write_reg16(I2C_ADDR_SOC_MON, ADS1115_CONFIG_REG,
                           config) != ESP_OK) {
        adc_failed();
        return;
    }
    int64_t now = esp_timer_get_time();
    ready_at = now + ADC_WAIT_US;
    deadline = now + ADC_TIMEOUT_US;
    adc_state = next_state;
}

static void check_conversion(uint16_t expected, int next_state)
{
    uint16_t config;
    if (io_i2c_read_reg16(I2C_ADDR_SOC_MON, ADS1115_CONFIG_REG,
                          &config) != ESP_OK ||
        (config & 0x7FFF) != (expected & 0x7FFF)) {
        adc_failed();
        return;
    }
    // OS bit HIGH means the single-shot conversion is finished.
    if (config & 0x8000) adc_state = next_state;
}

static bool read_voltage(uint16_t top, uint16_t bottom, uint16_t *mv)
{
    uint16_t raw;
    if (io_i2c_read_reg16(I2C_ADDR_SOC_MON, ADS1115_CONVERSION_REG,
                          &raw) != ESP_OK) return false;
    int16_t code = (int16_t)raw;
    // Reject negative or above nominal 3.3 V input readings.
    // This is a data check, not protection against physical overvoltage.
    if (code < 0 || code > 26400) return false;
    // 125 uV/count = 1/8 mV/count; reverse the voltage divider.
    uint32_t numerator = (uint32_t)code * (top + bottom);
    uint32_t denominator = 8U * bottom;
    *mv = (uint16_t)((numerator + denominator / 2) / denominator);
    return true;
}

static void save_voltages(uint16_t drive_mv)
{
    status.logic_mv = pending_logic_mv;
    status.drive_mv = drive_mv;
    // Hysteresis prevents flickering when voltage is near the threshold.
    drive_low_latched = drive_low_latched ? drive_mv < DRIVE_CLEAR_MV
                                         : drive_mv <= DRIVE_LOW_MV;
    logic_low_latched = logic_low_latched ? pending_logic_mv < LOGIC_CLEAR_MV
                                         : pending_logic_mv <= LOGIC_LOW_MV;
    status.drive_low = drive_low_latched;
    status.logic_low = logic_low_latched;
    status.voltages_valid = true;
    status.adc_fault = false;
    measured_at = esp_timer_get_time();
    next_sample = measured_at + BATTERY_INTERVAL_US;
    adc_state = IDLE;
}

void io_battery_init(void)
{
    status = (battery_status_t){
        .logic_soc = BATTERY_SOC_UNKNOWN,
        .drive_soc = BATTERY_SOC_UNKNOWN,
    };
    adc_state = IDLE;
    next_sample = ready_at = deadline = measured_at = 0;
    pending_logic_mv = 0;
    drive_low_latched = logic_low_latched = false;
}

void io_battery_update(uint16_t shift_bits, bool adc_enabled)
{
    update_charger(shift_bits);
    if (!adc_enabled) {
        invalidate_adc(false);
        adc_state = IDLE;
        next_sample = 0;
        return;
    }

    int64_t now = esp_timer_get_time();
    if (status.voltages_valid && now - measured_at >= BATTERY_MAX_AGE_US)
        invalidate_adc(true);

    // One I2C transaction per call; no conversion delay in the control loop.
    if (adc_state != IDLE && now >= deadline) {
        adc_failed();
        return;
    }
    switch (adc_state) {
    case IDLE:
        if (now >= next_sample) start_conversion(ADS1115_AIN0_CONFIG, WAIT_LOGIC);
        break;
    case WAIT_LOGIC:
        if (now >= ready_at) check_conversion(ADS1115_AIN0_CONFIG, READ_LOGIC);
        break;
    case READ_LOGIC:
        if (read_voltage(100, 330, &pending_logic_mv)) adc_state = START_DRIVE;
        else adc_failed();
        break;
    case START_DRIVE:
        start_conversion(ADS1115_AIN1_CONFIG, WAIT_DRIVE);
        break;
    case WAIT_DRIVE:
        if (now >= ready_at) check_conversion(ADS1115_AIN1_CONFIG, READ_DRIVE);
        break;
    case READ_DRIVE: {
        uint16_t drive_mv;
        if (read_voltage(100, 13, &drive_mv)) save_voltages(drive_mv);
        else adc_failed();
        break;
    }
    }
}

battery_status_t io_battery_get(void)
{
    if (status.voltages_valid &&
        esp_timer_get_time() - measured_at >= BATTERY_MAX_AGE_US)
        invalidate_adc(true);
    return status;
}

esp_err_t io_battery_update_leds(void)
{
    battery_status_t b = io_battery_get();
    battery_led_state_t drive = BATTERY_LED_OFF, logic = BATTERY_LED_OFF;

    if (b.adc_fault) drive = BATTERY_LED_FAULT;
    else if (b.voltages_valid)
        drive = b.drive_low ? BATTERY_LED_LOW : BATTERY_LED_NORMAL;

    if (b.charger_fault || !b.charger_valid || b.adc_fault)
        logic = BATTERY_LED_FAULT;
    else if (b.charging) logic = BATTERY_LED_CHARGING;
    else if (b.charger_low || b.logic_low) logic = BATTERY_LED_LOW;
    else if (b.charge_complete || b.voltages_valid) logic = BATTERY_LED_NORMAL;

    return battery_led_update(drive, logic);
}
