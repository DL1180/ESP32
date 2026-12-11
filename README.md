# ESP32 Wheelchair Firmware

The XIAO ESP32-S3 handles the wheelchair's low-level control. It reads the sensors and switches, checks safety, sends motor commands to the Sabertooth and reports system status to the Raspberry Pi 5.

## Current limitations and improvements needed

The modules are implemented, but the firmware is not yet validated for passenger use. Nonzero motor output and battery ADC measurements are disabled by default.

| Module | What is missing or needs improvement |
|---|---|
| `drive_control` | Measure wheel spacing, motor direction and wheel speed at a known power command. Motor control is open-loop; there is no encoder feedback or closed-loop speed control. |
| `io_sabertooth` | Verify serial configuration, motor mapping, feedback, current limits and independent driver timeout in DEScribe. |
| `io_outputs` | Confirm charger-enable wiring for the assembled PCB. Brake control and contactor control are not implemented. |
| `io_battery` | Verify ADC input voltages and divider ratios. Battery percentage (SOC) is not implemented; low-voltage warnings are not battery protection. |
| `battery_led.c` | Verify LED order, colors and charger indications on the PCB. |
| `io_ultrasonic_old` | Test all eight sensors, their positions, echo voltage levels, crosstalk and actual scan timing. No echo or invalid readings block movement. A GPIO/I2C failure requires reinitialization. |
| `io_inputs`, `io_shiftreg`, `io_modeswitch` | Verify switch polarity, joystick neutral, shift-register bit order and disconnected-input behavior. |
| `safety` | Validate stopping distances and sensor coverage. Add direction-aware obstacle handling if needed. An independent hardware E-stop and braking system must be verified. |
| `comms` | Verify that the Pi/ROS software sends commands continuously, handles stop/reset and decodes the full status packet. |
| `main.c` | Assisted mode currently behaves like manual mode. All modes depend on a fresh Pi enable command; standalone manual operation is not implemented. |

Keep nonzero motor output disabled until calibration, independent stopping hardware and the driver timeout are verified. Check the ADC input voltages physically before applying battery power; disabling ADC reads does not protect the chip from overvoltage.

## Hardware components

These are the main components in the intended ESP32 hardware setup.

| Component | Purpose |
|---|---|
| Seeed XIAO ESP32-S3 | Low-level controller for sensors, switches, safety and motors. |
| Raspberry Pi 5 | Runs the navigation software and user interface; exchanges commands and status with the ESP32. |
| 8 × HC-SR04 | Measure distances to nearby obstacles. |
| 8 × ultrasonic interface PCBs | Connect the sensors to the Mainboard and provide ECHO level conversion. |
| MCP23008 | I2C GPIO expander providing eight ultrasonic TRIG outputs. |
| 74HC151 | 8-to-1 multiplexer selecting one ultrasonic ECHO signal. |
| 2 × 74HC165 | Read 16 digital inputs using three ESP32 pins. |
| 74HC14 | Inverts the joystick contact signals before the shift register. |
| Joystick | Provides forward, reverse, left and right requests. |
| Mode selector | Selects manual, assisted or autonomous operation. |
| Deadman switch | Press-to-stop input. |
| Sabertooth 2x32 | Dual motor driver; also reports voltage, current and temperature. |
| 2 × 24 V, 300 W, 100 RPM gearmotors | Drive the left and right wheels. |
| 24 V drive battery supply | Powers the motor driver and motors. |
| Logic battery | Supplies the low-voltage control circuitry. |
| ADS1115 | Measures drive and logic battery voltages through resistor dividers. |
| MCP73871 | Logic battery charger; provides charging status signals. |
| 2 × WS2812 LEDs | Indicate drive and logic battery status. |
| Mainboard PCB | Connects the ESP32, interface chips, switches and external devices. |

LiDAR, RealSense and the touchscreen are on the Raspberry Pi side; they are not directly controlled by this firmware. The brake, contactor and independent E-stop hardware are outside the implemented ESP32 control path.

## Connections

| ESP32 connection | Connected component / signal |
|---|---|
| USB-C data | Raspberry Pi USB; normally `/dev/ttyACM0` on the Pi |
| GPIO1 | 74HC165 Q7 (serial data) |
| GPIO2 | 74HC165 CP (clock) |
| GPIO3 | 74HC165 PL (parallel load) |
| GPIO4 | 74HC151 selected ECHO output |
| GPIO5 / GPIO6 | I2C SDA / SCL to MCP23008 and ADS1115 |
| GPIO7 / GPIO8 / GPIO9 | 74HC151 S0 / S1 / S2 |
| GPIO10 | Charger enable on applicable PCB revision (unused by main) |
| GPIO38 | WS2812 LED data |
| GPIO43 / GPIO44 | Sabertooth motor serial TX / RX |
| GPIO42 / GPIO41 | Secondary serial TX / RX reserved for brakes (not implemented) |

- The Pi uses USB only; its Mainboard UART connector is unused.
- The I2C devices share SDA and SCL, with pull-ups to 3.3 V.
- Verify common ground, signal voltage levels and the XIAO power arrangement before connecting the boards.

[Detailed wiring, connector pinout and serial packet format](docs/wiring-and-packets.md)

## Firmware modules

### 1. `src/main.c`

Coordinates all active modules. It decides when motor commands may be sent and collects the data reported to the Pi.

- Initializes the hardware and communication modules.
- Calls `comms` to receive Pi commands, `io_inputs` to read switches and `io_modeswitch` to determine the mode.
- Updates `io_ultrasonic_old` and calls `safety` before allowing movement.
- Calls `drive_control` to calculate motor commands and `io_sabertooth` to send them.
- Updates `io_battery`, battery LEDs and Sabertooth feedback, then sends status through `comms`.

Motor commands are refreshed about every 20 ms and status about every 100 ms (10 Hz). The loop requests a 5 ms delay, rounded to at least one FreeRTOS tick (10 ms in the current configuration); I2C and UART operations add time.

### 2. `comms/`

**File:** `comms.c` — handles USB communication between the ESP32 and Pi.

**Uses:** XIAO native USB Serial/JTAG, USB data cable and ESP32 timer.

- Receives mode, enable/reset flags and requested linear/angular velocity.
- Checks packet length, version and XOR checksum. A 250 ms command timeout causes a latched stop in `main.c`.
- Sends all eight distances, switch states, battery readings, driver feedback and safety flags to the Pi.
- Packet 01 is the command, 04 is full status, and 03 reports requested velocity and last accepted motor commands when the buffer permits. Packet 02 is retained for compatibility.

**Called by:** `main.c`. No other hardware module is called directly.

[Packet fields and units](docs/wiring-and-packets.md#pi-packet-format)

### 3. `io_i2c/`

**File:** `io_i2c.c` — initializes the shared I2C bus and provides register read/write functions.

| Device | Address |
|---|---|
| MCP23008 GPIO expander | `0x20` |
| ADS1115 ADC | `0x4B` |

- GPIO5 = SDA; GPIO6 = SCL; I2C0 at 400 kHz.
- Supports 8-bit and 16-bit register values, with an approximately 10 ms transaction timeout.

**Called by:** `main.c` for initialization, `io_ultrasonic_old` for TRIG outputs and `io_battery` for voltage measurements.

### 4. `io_ultrasonic_old/`

**Files:** `io_ultrasonic.c` and `ultrasonic_echo.c` — measure distance using all eight HC-SR04 sensors, one at a time.

**Uses:** HC-SR04 sensors, MCP23008, 74HC151, ultrasonic PCBs and GPIO4/7/8/9.

- `io_ultrasonic.c` calls `io_i2c` to trigger a sensor through the MCP23008, and selects its ECHO signal using the mux.
- `ultrasonic_echo.c` records the ECHO rising and falling times using a GPIO interrupt. The distance is calculated from the pulse width: distance = pulse time × speed of sound / 2.
- Each sensor produces a 40 kHz sound burst. Sensors are triggered separately, with at least 65 ms between triggers to reduce crosstalk.
- ECHO timeout: 30 ms. Valid distance: 0.02–4 m. Readings at least 1 second old are invalid.
- A complete eight-sensor scan takes at least 520 ms (at most about 1.9 Hz per sensor). The Pi receives the latest saved readings at about 10 Hz.

| Sensor | TRIG (MCP23008) | ECHO mux channel |
|---|---|---:|
| US1 | GP7 | 3 |
| US2 | GP6 | 2 |
| US3 | GP5 | 1 |
| US4 | GP4 | 0 |
| US5 | GP3 | 7 |
| US6 | GP2 | 6 |
| US7 | GP1 | 5 |
| US8 | GP0 | 4 |

**Called by:** `main.c`. The saved distances and validity flags are passed to `safety` and sent to the Pi through `comms`.

**Wiring:** The 74HC151 enable pin (7) must be LOW and its non-inverted output must be used. Verify ECHO level conversion before connecting the ESP32. Match the Mainboard and sensor PCB signals, not connector pin numbers. [Connector wiring](docs/wiring-and-packets.md#gpio-and-connectors).

### 5. `io_shiftreg/`

**File:** `io_shiftreg.c` — reads two daisy-chained 74HC165 shift registers as a single 16-bit value.

**Uses:** GPIO1 (Q7), GPIO2 (CP), GPIO3 (PL).

| Bits | Inputs |
|---|---|
| 0–3 | Joystick: up, left, down, right |
| 4 | VBUS active |
| 5–7 | Unused |
| 8–10 | Manual, assisted, autonomous |
| 11 | Deadman |
| 12–14 | Charger PG, STAT1, STAT2 |
| 15 | Sabertooth fault |

The PL signal loads the inputs and CP clocks them out through Q7. Verify the shift registers' clock-inhibit pins are LOW.

**Called by:** `main.c` for initialization and `io_inputs` for one reading per loop. The same saved bits are passed to the mode and battery modules.

### 6. `io_inputs/`

**File:** `io_inputs.c` — decodes the joystick, deadman and motor driver fault from the shift-register reading.

**Uses:** Joystick, 74HC14 inverter, deadman switch and Sabertooth fault output.

- Calls `io_shiftreg_read()` once to obtain all 16 bits.
- Joystick HIGH = pressed; all four LOW = neutral. Opposite directions are treated as a conflict.
- Deadman and Sabertooth fault are active LOW. Pressing the deadman stops movement; releasing it does not clear the stop latch.

**Called by:** `main.c`, which passes the decoded inputs to `safety` and uses the joystick for motor calculations. No separate deadman module is needed.

### 7. `io_modeswitch/`

**File:** `io_modeswitch.c` — determines the selected operating mode using bits 8–10 from the shift-register reading supplied by `main.c`.

| Mode | Operation |
|---|---|
| 0 — Manual | Joystick control |
| 1 — Assisted | Joystick control; additional assistance not yet implemented |
| 2 — Autonomous | Pi linear/angular velocity commands |
| 3 — Invalid | Movement blocked |

Exactly one mode contact must be LOW. All three operating modes currently require a fresh Pi enable command and the same obstacle checks.

**Called by:** `main.c`. Uses the bit definitions in `io_shiftreg.h` without reading the hardware again.

### 8. `safety/`

**File:** `safety.c` — checks whether sensor readings, stop inputs, communication and operating mode allow movement.

- Obstacle flag is set if any valid distance is 2 m or less; it clears only when all eight valid distances are at least 2.2 m. These are provisional thresholds.
- Missing, stale or out-of-range readings block movement.
- Deadman, driver fault, conflicting joystick directions, Pi timeout and invalid/mismatched mode set safety flags.

**Uses:** The ultrasonic reading structure from `io_ultrasonic.h`; all readings and input states are supplied by `main.c`.

**Called by:** `main.c`, which handles the stop latch and motor output. `safety.c` does not send motor commands itself.

A mode change, safety fault or explicit Pi disable latches a stop. To resume, the Pi must send a neutral disable followed by a neutral reset with enable OFF, matching mode and no active faults; the joystick must also be neutral and calibration valid. After the latch clears, a separate enable command is required.

### 9. `drive_control/`

**Files:** `drive_control.c`, `drive_config.h` — calculate left/right motor commands using differential drive.

**Uses:** Wheel spacing, requested linear/angular velocity, measured wheel-speed calibration and motor direction settings.

- Left wheel = linear velocity − angular velocity × wheel spacing / 2.
- Right wheel = linear velocity + angular velocity × wheel spacing / 2.
- Converts wheel speeds to signed motor power commands and limits both together when necessary. Angular velocity is converted from mrad/s to rad/s for the calculation.

| Setting in `drive_config.h` | Current value |
|---|---|
| Motor output enabled | No |
| Wheel spacing | 550 mm (estimate) |
| Motor power limit | 15 out of 127 (provisional) |
| Joystick linear / angular request | 100 mm/s / 200 mrad/s |
| Maximum linear / angular request | 200 mm/s / 400 mrad/s |
| M1 assignment | Left (unverified) |
| Wheel-speed calibration and forward signs | Unset |

**Called by:** `main.c`, which supplies joystick or Pi velocity requests and passes the calculated commands to `io_sabertooth`. This module does not communicate with the driver directly. The speed limits apply to requests, not measured wheel speed.

### 10. `io_sabertooth/`

**File:** `io_sabertooth.c` — sends motor power commands to the Sabertooth 2x32.

**Uses:** UART1, GPIO43 TX → S1, GPIO44 RX ← S2, common ground, 9600 baud (8N1), address 128.

- Initializes UART and requests zero output from both motors.
- Sends one four-byte packet per motor: address, direction command, power level and checksum.
- Accepts signed commands from −127 to +127. Invalid commands request zero output.
- `io_sabertooth_stop()` sends zero to both motors; this is not proof of braking or physical stopping.

**Called by:** `main.c`. Calls `sabertooth_feedback_reset()` during initialization.

**File:** `sabertooth_feedback.c` — requests measurements using the same UART.

| Query | Measurement |
|---|---|
| `M1: getb` | Battery voltage (0.1 V) |
| `M1: getc`, `M2: getc` | Motor currents (0.1 A) |
| `M1: gett`, `M2: gett` | Driver temperatures (°C) |

- Queries one value at a time, with a 100 ms reply timeout and 100 ms between queries. Values at least 2 seconds old are invalid.
- Feedback is enabled by default, but is for monitoring only; it does not measure wheel speed or implement current/temperature protection.

**Called by:** `main.c` through `io_sabertooth_poll()` and `io_sabertooth_get()`. Confirm the packet/plain-text serial settings and reply format in DEScribe. [Sabertooth manual](https://www.dimensionengineering.com/datasheets/Sabertooth2x32.pdf).

### 11. `io_battery/`

**File:** `io_battery.c` — reads battery voltages and interprets the logic charger status.

**Uses:** ADS1115, MCP73871, resistor dividers and charger status bits from the 74HC165.

| ADC input | Battery | Divider (top / bottom) |
|---|---|---|
| AIN0 | Logic | 100 kΩ / 330 kΩ |
| AIN1 | Drive | 100 kΩ / 13 kΩ |

- Calls `io_i2c` to configure and read the ADC. Conversions are checked across loop iterations, without waiting for a conversion to finish.
- Updates both voltages about once per second when enabled. Failed readings or readings at least 3 seconds old are invalid.
- Decodes PG, STAT1 and STAT2 (active LOW) from the shift-register bits supplied by `main.c`, even when ADC reads are disabled.
- Low-voltage warnings: drive 24.0 V (clear at 24.5 V); logic 3.4 V (clear at 3.5 V). These are provisional warnings, not protection cutoffs.
- Battery SOC is unknown (255). The charger low-battery indication depends on the installed MCP73871 variant.

**Called by:** `main.c`. Calls `battery_led_update()` to display battery status.

**Important:** The drive divider produces about 3.36 V at 29.2 V; the logic divider produces about 3.22 V at 4.2 V. Verify ADC supply/input limits, resistor tolerances and charger status pull-up levels before connecting power. ADC measurements remain disabled.

**File:** `battery_led.c` — controls two WS2812 LEDs using GPIO38 and the ESP-IDF LED strip driver.

| Color | Meaning |
|---|---|
| Green | Normal / logic charge complete |
| Amber | Low battery |
| Blue | Logic battery charging |
| Red | Fault |
| Off | Unknown |

LED 0 represents the drive battery; LED 1 represents the logic battery. With ADC disabled, the drive LED stays off and the logic LED uses charger status.

**Called by:** `main.c` for initialization and `io_battery.c` for color updates about every 100 ms.

### 12. `io_outputs/`

**File:** `io_outputs.c` — configures GPIO10 and changes its output level for charger enable on the applicable PCB revision.

**Uses:** GPIO10 and the charger-enable circuit. The header also defines the primary and secondary Sabertooth serial pins.

**Called by:** No active module. `main.c` does not initialize this output; confirm the assembled PCB revision before integrating it. It is not a motor brake or contactor output.
