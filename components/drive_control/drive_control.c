#include "drive_control.h"
#include "drive_config.h"

bool drive_control_ready(void)
{
    return ENABLE_MOTOR_OUTPUT == 1 && WHEEL_SPACING_MM > 0 &&
        LEFT_SPEED_AT_LIMIT_MMPS > 0 && RIGHT_SPEED_AT_LIMIT_MMPS > 0 &&
        MOTOR_OUTPUT_LIMIT > 0 && MOTOR_OUTPUT_LIMIT <= 127 &&
        (MOTOR1_IS_LEFT == 0 || MOTOR1_IS_LEFT == 1) &&
        (MOTOR1_FORWARD_SIGN == 1 || MOTOR1_FORWARD_SIGN == -1) &&
        (MOTOR2_FORWARD_SIGN == 1 || MOTOR2_FORWARD_SIGN == -1) &&
        JOYSTICK_SPEED_MMPS > 0 && JOYSTICK_SPEED_MMPS <= 32767 &&
        JOYSTICK_TURN_MRADPS > 0 && JOYSTICK_TURN_MRADPS <= 32767 &&
        MAX_LINEAR_MMPS > 0 && MAX_LINEAR_MMPS <= 32767 &&
        MAX_ANGULAR_MRADPS > 0 && MAX_ANGULAR_MRADPS <= 32767 &&
        JOYSTICK_SPEED_MMPS <= MAX_LINEAR_MMPS &&
        JOYSTICK_TURN_MRADPS <= MAX_ANGULAR_MRADPS;
}

static float magnitude(float x)
{
    return x < 0 ? -x : x;
}

static int16_t round_output(float x)
{
    if (x > MOTOR_OUTPUT_LIMIT) x = MOTOR_OUTPUT_LIMIT;
    if (x < -MOTOR_OUTPUT_LIMIT) x = -MOTOR_OUTPUT_LIMIT;
    return (int16_t)(x >= 0 ? x + 0.5f : x - 0.5f);
}

void drive_calculate(int16_t linear_mmps, int16_t angular_mradps,
                     int16_t *motor1, int16_t *motor2)
{
    *motor1 = 0;
    *motor2 = 0;
    if (!drive_control_ready()) return;

    // Bound the requested body velocities in every mode.
    if (linear_mmps > MAX_LINEAR_MMPS) linear_mmps = MAX_LINEAR_MMPS;
    if (linear_mmps < -MAX_LINEAR_MMPS) linear_mmps = -MAX_LINEAR_MMPS;
    if (angular_mradps > MAX_ANGULAR_MRADPS) angular_mradps = MAX_ANGULAR_MRADPS;
    if (angular_mradps < -MAX_ANGULAR_MRADPS) angular_mradps = -MAX_ANGULAR_MRADPS;

    // Positive angular velocity turns left. Convert milliradians/s to radians/s.
    float turn = (float)angular_mradps * WHEEL_SPACING_MM / 2000.0f;
    float left_mmps = linear_mmps - turn;
    float right_mmps = linear_mmps + turn;

    // Open-loop speed-to-power estimate from measured wheel speeds.
    float left = left_mmps * MOTOR_OUTPUT_LIMIT /
        (LEFT_SPEED_AT_LIMIT_MMPS > 0 ? LEFT_SPEED_AT_LIMIT_MMPS : 1);
    float right = right_mmps * MOTOR_OUTPUT_LIMIT /
        (RIGHT_SPEED_AT_LIMIT_MMPS > 0 ? RIGHT_SPEED_AT_LIMIT_MMPS : 1);

    // Scale both together so limiting power does not change the requested turn.
    float peak = magnitude(left) > magnitude(right) ? magnitude(left) : magnitude(right);
    if (peak > MOTOR_OUTPUT_LIMIT) {
        left *= MOTOR_OUTPUT_LIMIT / peak;
        right *= MOTOR_OUTPUT_LIMIT / peak;
    }

    *motor1 = MOTOR1_FORWARD_SIGN * round_output(MOTOR1_IS_LEFT ? left : right);
    *motor2 = MOTOR2_FORWARD_SIGN * round_output(MOTOR1_IS_LEFT ? right : left);
}
