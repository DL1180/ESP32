# ESP32 Wheelchair

The XIAO ESP32-S3 reads the sensors and switches, communicates with the Sabertooth 2x32 and sends data to the Raspberry Pi 5.

Motor calculations and command sending are implemented. Nonzero output is locked until the measured values in `components/drive_control/drive_config.h` are filled in and the hardware safety checks are complete.

[Full pin connections, sensor mapping and serial packet format](docs/wiring-and-packets.md)

## main.c

Initializes the modules, reads the Pi commands and switches, updates the ultrasonic readings, checks safety and sends status back to the Pi.

The loop requests a 5 ms delay. Motor commands are sent when they change and refreshed about every 20 ms. Status is sent about every 100 ms (10 Hz). Actual timing depends on the I2C, UART and task delays.

## io_ultrasonic.c and ultrasonic_echo.c

`io_ultrasonic.c` selects each sensor and triggers it in sequence. `ultrasonic_echo.c` records the HIGH/LOW timing using a GPIO interrupt. The public functions and the safety-related timeouts are unchanged.


| Component | Function |
|---|---|
| 8 HC-SR04 sensors | Measure distance to nearby objects. |
| MCP23008 | Provides eight TRIG outputs through I2C (address 0x20). |
| 74HC151 | Selects one of the eight ECHO signals. |
| Ultrasonic PCB | Connects the sensor and provides ECHO level conversion. |

| Signal | ESP32 GPIO |
|---|---|
| ECHO | 4 |
| S0, S1, S2 (mux select) | 7, 8, 9 |
| SDA, SCL | 5, 6 |

The MCP23008 triggers one sensor at a time. GP7 connects to US1, GP6 to US2, and so on down to GP0 for US8. The mux selects the corresponding ECHO signal. See the [sensor mapping](docs/wiring-and-packets.md#ultrasonic-mapping) for the channel numbers.

### Frequency and timing

Each HC-SR04 generates its own 40 kHz sound burst. We don't need different frequencies because we trigger the sensors one at a time, with a 65 ms wait after each trigger to reduce crosstalk. The [HC-SR04 datasheet](https://cdn.sparkfun.com/datasheets/Sensors/Proximity/HCSR04.pdf) recommends more than 60 ms between measurements. The mux selects the electrical signal, not the sound, so crosstalk still needs to be checked on the wheelchair.

| Setting | Value |
|---|---:|
| TRIG HIGH | At least 10 µs |
| Echo timeout | 30 ms |
| Wait after TRIG LOW | At least 65 ms |
| Full scan (8 × 65 ms, plus overhead) | At least 520 ms |
| Sampling rate per sensor | At most ~1.9 Hz |
| Pi status rate | About 10 Hz |

The Pi receives the latest saved readings from all eight sensors every 100 ms. This does not mean that every sensor takes a new measurement at 10 Hz.

### Distance calculation

`io_ultrasonic_init()` configures the expander, mux and ECHO interrupt. `io_ultrasonic_update()` selects the next sensor, sends its trigger and processes the echo. The interrupt records when ECHO goes HIGH and LOW.

```c
int64_t width_us = fall_us - rise_us;
float distance_m = width_us * 0.0001715f;
```

The calculation uses the speed of sound (343 m/s), divided by two because sound travels to the object and back. The distance and timestamp are saved for each sensor. `io_ultrasonic_get()` returns the latest reading.

The code keeps the previous valid reading while waiting for a new echo. Failed echoes, distances outside 0.02–4 m and readings at least 1 second old are invalid. A mux GPIO, echo interrupt setup or I2C trigger error stops measurements and invalidates all eight readings until reinitialization. No echo does not mean the path is clear.

Check that the 74HC151 enable pin (pin 7) is LOW, that its non-inverted output is used, and that the ECHO voltage and connector wiring are correct.

## io_i2c.c

Sets up the shared I2C bus for the MCP23008 and ADS1115. The read/write functions access their registers with a timeout of about 10 ms (at least one FreeRTOS tick).

| Setting | Value |
|---|---|
| SDA | GPIO5 |
| SCL | GPIO6 |
| Bus speed | 400 kHz |
| MCP23008 address | 0x20 |
| ADS1115 address | 0x4B |

Both chips share the same two wires, with external pull-ups to 3.3 V.

## io_shiftreg.c

Uses two 74HC165 shift registers to read 16 digital inputs using only three ESP32 pins. The code pulls PL LOW to load the inputs, then reads Q7 and pulses CP to shift each bit into a 16-bit value.

| Signal | ESP32 GPIO |
|---|---|
| Q7 (serial data) | 1 |
| CP (clock) | 2 |
| PL (parallel load) | 3 |

| Bits | Inputs |
|---|---|
| 0–3 | Joystick: up, left, down, right |
| 4 | VBUS active |
| 5–7 | Unused |
| 8–10 | Manual, assisted, autonomous |
| 11 | Deadman switch |
| 12–14 | Charger PG, STAT1, STAT2 |
| 15 | Sabertooth fault |

## io_inputs.c

Calls `io_shiftreg_read()` once per loop and separates the joystick, deadman and Sabertooth fault inputs. The joystick bits are decoded into forward/reverse and left/right requests. The PCB inverter means a grounded direction contact should read HIGH; verify this on the assembled board. Opposite directions trigger a stop. LOW deadman and LOW Sabertooth fault are treated as stop signals; verify the actual hardware polarity.

The user presses the deadman to stop. LOW on bit 11 is treated as STOP and releasing it does not clear the stop latch. The deadman is read in io_inputs.c; no separate deadman module is needed. Verify the switch polarity, external bias and disconnected state. The hardware E-stop must work independently of the ESP32.

## io_modeswitch.c

Reads bits 8–10 from the shift registers to determine the selected mode. Exactly one mode contact should be LOW.

| Value | Mode |
|---|---|
| 0 | Manual |
| 1 | Assisted |
| 2 | Autonomous |
| 3 | Invalid |

Manual and assisted use the joystick; autonomous uses Pi velocity commands. For now all modes require a fresh Pi enable command and use the same conservative obstacle checks. Assisted mode has no additional steering assistance yet.

## io_sabertooth.c

The Sabertooth 2x32 controls both motors using packet serial communication.

| Setting | Value |
|---|---|
| UART | UART1, 9600 baud, 8N1 |
| TX | GPIO43 to S1 |
| RX | GPIO44 from S2 |
| Address | 128 |
| Motor command range | -127 to 127 |

TX and RX are configured by default. Before connecting, verify common ground, S2 serial output voltage and the Mainboard RX wiring. Confirm the driver is in the correct serial mode with the required command sets enabled.

### Motor commands

`io_sabertooth_init()` sets up UART and sends zero to both motors. `io_sabertooth_set_motors()` sends one four-byte packet per motor.

| Byte | Function |
|---|---|
| 0 | Sabertooth address |
| 1 | Motor and direction: 0/1 for M1, 4/5 for M2 |
| 2 | Power level (0–127) |
| 3 | Checksum: sum of the first three bytes AND 0x7F |

Positive commands select forward, negative commands select reverse, and zero requests zero output. These are power commands, not measured speed. `io_sabertooth_stop()` calls `io_sabertooth_set_motors(0, 0)`. Invalid motor commands also request zero output.

The original motor packet code is unchanged. Main sends the calculated motor commands only when enabled and safe. Wheel direction, speed calibration, braking and the driver's independent timeout still need verification. Sending a packet successfully does not prove the motors stopped.

## drive_control.c

Located in `components/drive_control/` with its header and configuration. `main.c` uses this component to calculate motor commands; `io_sabertooth.c` sends them.

Calculates the left and right wheel speeds from the requested linear and angular velocity:

- Left = linear - angular × wheel spacing / 2
- Right = linear + angular × wheel spacing / 2

Angular velocity is converted from milliradians/s to radians/s. Each wheel speed is converted to a Sabertooth power command using its measured speed at the configured power limit. Both commands are scaled together if either exceeds the limit. This is an open-loop estimate, not encoder feedback.

Set the measured wheel spacing, motor mapping, forward signs, speed at the power limit and joystick speed/turn rate in `components/drive_control/drive_config.h`. The power limit starts at 15 (from the original bench code); it is not a validated safe speed. The motors are two 24 V, 300 W, 100 RPM worm gearmotors. With assumed direct drive to 24-inch wheels, the ideal speed at command 15 is about 377 mm/s; this is not measured calibration.

| Parameter | Initial value |
|---|---|
| Wheel spacing | 550 mm (estimate) |
| Joystick linear / angular request | 100 mm/s / 200 mrad/s |
| Maximum linear / angular request | 200 mm/s / 400 mrad/s |
| Motor 1 | Left (proposed wiring) |
| Speed at power limit and forward signs | Unset; measure and verify |

The velocity limits bound requests, not actual speed. Motor output remains disabled. Do not enable until the independent E-stop, brake circuit, driver timeout, switch wiring and sensor coverage have been verified. No passenger during bench testing.

## sabertooth_feedback.c

`io_sabertooth_poll()` requests one measurement at a time and reads replies without waiting for a complete response. The reply timeout is 100 ms, with another 100 ms between queries. UART writes still take time. `io_sabertooth_get()` returns the saved readings; missing, failed or at least 2-second-old values are marked invalid. Main stops sending diagnostic queries after a motor UART failure.

| Query | Measurement |
|---|---|
| M1: getb | Battery voltage (0.1 V units) |
| M1: getc | Motor 1 current (0.1 A units) |
| M2: getc | Motor 2 current (0.1 A units) |
| M1: gett | Driver temperature for M1 (°C) |
| M2: gett | Driver temperature for M2 (°C) |

Motor current is not battery current, and driver temperature is not motor temperature. Feedback is enabled by default; the parser expects documented plain-text replies without an extra checksum. These values are monitoring data, not wheel speed feedback or automatic current/temperature protection. In DEScribe verify packet/plain-text serial mode, address 128, 9600 baud and both command sets. The combined legacy motor commands and plain-text queries, independent finite driver timeout, battery protection, current limit and brake behavior must be verified on the bench before enabling nonzero motor output.

[Sabertooth 2x32 manual](https://www.dimensionengineering.com/datasheets/Sabertooth2x32.pdf)

## io_battery.c

Uses the ADS1115 ADC to measure battery voltage and the MCP73871 charger status pins to report charging information.

| ADS1115 input | Battery | Divider (top / bottom) |
|---|---|---|
| AIN0 | Logic | 100k / 330k |
| AIN1 | Drive | 100k / 13k |

io_battery_update() reads PG, STAT1 and STAT2 from the shift register every loop, even with ADC measurements disabled. ADC conversions are started and checked in later iterations rather than waiting in the control loop. Both voltages are updated together about once per second. Failed readings or readings older than 3 seconds are invalidated.

| Battery | Low warning | Clear warning |
|---|---:|---:|
| Drive | 24.0 V | 24.5 V |
| Logic | 3.4 V | 3.5 V |

These are provisional voltage warnings, not protection cutoffs. Separate thresholds prevent LED flicker. The MCP73871 low-battery indication is decoded when supported by the installed variant.

ADC measurements remain disabled in main. Check the ADC supply and input limits first: the drive divider gives about 3.36 V at 29.2 V, and the logic divider gives about 3.22 V at 4.2 V. Disabling measurements does not electrically protect the ADC. Verify charger status pull-ups, voltage levels and resistor tolerances. Battery percentage remains unknown (255); voltage alone is not a calibrated SOC measurement.

## battery_led.c

Controls two WS2812 LEDs using GPIO38, one for the drive battery and one for the logic battery. Main initializes the LEDs and updates them about every 100 ms. io_battery_update_leds() chooses green for normal, amber for low, blue for logic charging, red for fault and off for unknown. With ADC measurements disabled, the drive LED stays off; the logic LED uses charger status. Verify physical LED order and status signals.

## io_outputs.c

Controls GPIO10 for charger enable on one PCB revision. Not enabled until the assembled PCB revision is confirmed. This pin is not a brake output.

## safety.c

Checks the ultrasonic readings, deadman, Sabertooth fault, mode and Pi command timeout.

| Condition | Response |
|---|---|
| Any valid distance ≤ 2 m | Set obstacle flag |
| All eight valid and ≥ 2.2 m | Clear obstacle flag |
| Between thresholds | Keep previous obstacle flag |
| Invalid reading | Block clearance |
| Deadman, Sabertooth fault or conflicting joystick directions | Stop input flag |
| No valid Pi command for 250 ms | Timeout flag |
| Invalid mode | Mode flag |

The obstacle flag starts set. The distances are provisional, not validated stopping distances. Main latches a stop when any safety flag is set or the motor UART fails. A reset requires a new reset edge, zero speed, motor enable OFF, neutral joystick, matching mode, valid calibration and no active faults. A separate enable command is required after reset. Changing modes, a timeout, pressing the deadman or receiving an explicit disable command latches a stop. After a neutral reset with enable OFF, send a separate enable command with reset OFF; another plain disable requires a new reset.

## comms.c

Uses native USB Serial/JTAG for communication with the Raspberry Pi, normally through `/dev/ttyACM0`. Connect the XIAO USB-C port to a Pi USB port with a data cable. No separate Pi TX/RX wires are needed. The Sabertooth still uses UART1.

Uses one shared packet-sending function and a fixed-length command receiver. Checks packet length, version and XOR checksum. The existing packet types and payloads are unchanged. If no valid command arrives for 250 ms, the motor stop is latched. Do not mix text logs with binary packets.

The ESP32 sends status packet type 04 about every 100 ms. It contains all eight distances, reading ages, switch states, battery and Sabertooth information, and safety flags. Distances are stored in meters in the ultrasonic module and sent as integer millimeters in the packet. The Pi parser needs to support type 04. The existing type 03 motor-test packet also reports requested velocity and the last motor commands accepted by the UART (not measured speed). It is sent when the serial buffer permits.

See the [packet format](docs/wiring-and-packets.md#pi-packet-format).

