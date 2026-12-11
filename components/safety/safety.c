#include "safety.h"

uint8_t safety_check(const ultrasonic_reading_t readings[ULTRASONIC_SENSOR_COUNT],
                     bool stop_input, bool timeout, bool mode_valid)
{
    static bool obstacle = true;
    bool close = false, all_clear = true, invalid = false;
    for (int i = 0; i < ULTRASONIC_SENSOR_COUNT; i++) {
        if (!readings[i].valid ||
            !(readings[i].distance_m >= ULTRASONIC_MIN_DISTANCE_M &&
              readings[i].distance_m <= ULTRASONIC_MAX_DISTANCE_M)) {
            invalid = true;
            all_clear = false;
        } else {
            if (readings[i].distance_m <= STOP_DISTANCE_M) close = true;
            if (readings[i].distance_m < CLEAR_DISTANCE_M) all_clear = false;
        }
    }
    if (close) obstacle = true;
    else if (all_clear) obstacle = false;

    return (obstacle ? SAFETY_OBSTACLE : 0) |
           (invalid ? SAFETY_INVALID : 0) |
           (stop_input ? SAFETY_INPUT : 0) |
           (timeout ? SAFETY_TIMEOUT : 0) |
           (!mode_valid ? SAFETY_MODE : 0);
}
