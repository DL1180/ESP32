#pragma once

// Fill in measured values with the wheels off the ground.
// Keep disabled until the independent E-stop, brakes and driver timeout are tested.
#define ENABLE_MOTOR_OUTPUT 0
#define WHEEL_SPACING_MM 550 // Estimate; measure actual powered wheel track
#define MOTOR_OUTPUT_LIMIT 15
// 24 V, 300 W, 100 RPM output gearmotors; assuming direct 24-inch wheels,
// ideal speed at command 15 is about 377 mm/s. NOT measured calibration.
#define LEFT_SPEED_AT_LIMIT_MMPS 0
#define RIGHT_SPEED_AT_LIMIT_MMPS 0
#define MOTOR1_IS_LEFT 1 // Proposed wiring; verify actual channel
// Set to +1 or -1 after checking each wheel's forward direction.
#define MOTOR1_FORWARD_SIGN 0
#define MOTOR2_FORWARD_SIGN 0
#define JOYSTICK_SPEED_MMPS 100
#define JOYSTICK_TURN_MRADPS 200
// Provisional requested body-velocity limits, not measured speed limits.
#define MAX_LINEAR_MMPS 200
#define MAX_ANGULAR_MRADPS 400
