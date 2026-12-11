#include "io_sabertooth.h"
#include "sabertooth_internal.h"
#include "esp_timer.h"
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#define QUERY_INTERVAL_US 100000LL
#define REPLY_TIMEOUT_US  100000LL
#define MAX_READING_AGE_US 2000000LL

// Order must match the five values in the existing Pi status packet.
static const char *const queries[] = {
    "M1: getb\r\n", "M1: getc\r\n", "M2: getc\r\n",
    "M1: gett\r\n", "M2: gett\r\n"
};
static const char *const prefixes[] = {"M1:B", "M1:C", "M2:C", "M1:T", "M2:T"};
static sabertooth_readings_t readings;
static int64_t measured_us[5], next_query_us, deadline_us;
static unsigned query_index;
static bool waiting, overflow;
static char line[48];
static size_t used;

void sabertooth_feedback_reset(void)
{
    readings = (sabertooth_readings_t){0};
    memset(measured_us, 0, sizeof(measured_us));
    next_query_us = deadline_us = 0;
    query_index = 0;
    waiting = overflow = false;
    used = 0;
}

static bool parse_reply(void)
{
    // Accept the documented prefix and a signed decimal integer only.
    size_t n = used;
    if (n && line[n - 1] == '\r') n--;
    if (overflow || n <= 4 || memcmp(line, prefixes[query_index], 4))
        return false;

    size_t i = 4;
    bool negative = line[i] == '-';
    if (negative || line[i] == '+') i++;
    if (i == n) return false;
    int32_t value = 0;
    for (; i < n; i++) {
        if (line[i] < '0' || line[i] > '9') return false;
        value = value * 10 + (line[i] - '0');
        if (value > (negative ? 32768 : 32767)) return false;
    }
    if (negative) value = -value;
    // Do not hide a possible overvoltage by rejecting high voltage reports.
    if (query_index == 0 && value < 0) return false;
    readings.value[query_index] = (int16_t)value;
    readings.valid_mask |= (uint8_t)(1U << query_index);
    measured_us[query_index] = esp_timer_get_time();
    return true;
}

static void finish_query(int64_t now, bool valid)
{
    if (!valid) readings.valid_mask &= (uint8_t)~(1U << query_index);
    waiting = overflow = false;
    used = 0;
    query_index = (query_index + 1) % 5;
    next_query_us = now + QUERY_INTERVAL_US;
}

void io_sabertooth_poll(void)
{
    if (!uart_is_driver_installed(SABERTOOTH_UART)) return;
    int64_t now = esp_timer_get_time();
    if (waiting && now >= deadline_us) finish_query(now, false);

    // Bounded, nonblocking RX. A reply can arrive over several calls.
    uint8_t buf[64];
    int count = uart_read_bytes(SABERTOOTH_UART, buf, sizeof(buf), 0);
    if (count < 0 && waiting) finish_query(now, false);
    for (int i = 0; i < count && waiting; i++) {
        if (buf[i] == '\n') {
            if (parse_reply()) finish_query(esp_timer_get_time(), true);
            used = 0;
            overflow = false;
        } else if (used < sizeof(line)) {
            line[used++] = (char)buf[i];
        } else {
            overflow = true;
        }
    }

    if (!waiting && now >= next_query_us) {
        const char *q = queries[query_index];
        size_t len = strlen(q);
        if (uart_flush_input(SABERTOOTH_UART) == ESP_OK &&
            uart_write_bytes(SABERTOOTH_UART, q, len) == (int)len) {
            waiting = true;
            deadline_us = esp_timer_get_time() + REPLY_TIMEOUT_US;
        } else {
            finish_query(esp_timer_get_time(), false);
        }
    }
}

sabertooth_readings_t io_sabertooth_get(void)
{
    if (!uart_is_driver_installed(SABERTOOTH_UART))
        return (sabertooth_readings_t){0};
    sabertooth_readings_t result = readings;
    int64_t now = esp_timer_get_time();
    for (int i = 0; i < 5; i++) {
        if (now - measured_us[i] >= MAX_READING_AGE_US)
            result.valid_mask &= (uint8_t)~(1U << i);
        if (!(result.valid_mask & (1U << i))) result.value[i] = 0;
    }
    return result;
}
