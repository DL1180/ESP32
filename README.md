# ESP32 Wheelchair

The ESP32 reads the wheelchair sensors and switches, communicates with the Sabertooth, and sends status to the Raspberry Pi.

**Current build: stationary testing only.** Motor commands are always zero. Keep the hardware E-stop active and motion physically inhibited.

## 1. Connections

| Function | ESP32 GPIO |
|---|---|
| Shift register data / clock / load | 1 / 2 / 3 |
| Ultrasonic ECHO | 4 |
| I2C SDA / SCL | 5 / 6 |
| Mux S0 / S1 / S2 | 7 / 8 / 9 |
| Charger enable (PCB revision dependent) | 10 |
| Sabertooth TX / RX | 43 / 44 |
| Pi backup UART TX / RX | 40 / 39 |
| Battery LEDs | 38 |

Each ultrasonic sensor connects through its own US board. Match signals, not connector pin numbers.

| Signal | Mainboard pin | US board pin |
|---|---:|---:|
| GND | 1 | 5 |
| 3.3 V | 2 | 4 |
| TRIG | 3 | 2 |
| ECHO | 4 | 3 |
| 5 V | 5 | 1 |

Before testing: check the PCB revision, cables, supply voltages and ECHO level conversion. The 74HC151 enable pin (7) must be LOW; use its non-inverted output.

## 2. main.c — how the code runs

```mermaid
flowchart TD
    A[Start ESP32 and initialize modules] --> B[Read Pi commands and switches]
    B --> C[Send zero motor commands when due]
    C --> D[Update Sabertooth and ultrasonic readings]
    D --> E[Check safety and reset request]
    E --> F[Update battery if enabled and due]
    F --> G[Send status if 100 ms has passed]
    G --> H[Task delay]
    H --> B
```

| Code / setting | What it does |
|---|---|
| `app_main()` | Initializes the modules and runs the main loop. |
| `comms_poll()` | Receives Pi commands and continues pending transmissions. |
| `io_inputs_read()` | Reads the switches and fault inputs once per loop. |
| `io_ultrasonic_update()` | Advances the current sensor measurement. |
| `safety_check()` | Checks the latest readings and stop conditions. |
| `comms_send_full_status()` | Sends all eight readings and other status data. |
| `PI_LINK` | USB by default; change to `COMMS_LINK_UART` for backup UART. |

| Timing | Setting |
|---|---:|
| Requested task delay | 5 ms (rounded to at least one FreeRTOS tick) |
| Zero motor command interval | 20 ms |
| Pi status interval | 100 ms |
| Pi command timeout | 250 ms |
| Battery update interval, if enabled | 1 s |

These are software settings, not guaranteed real-time deadlines. I2C, UART and task scheduling can add delay.

## 3. io_ultrasonic.c — eight sensors

### Hardware

```mermaid
flowchart LR
    ESP[ESP32] -->|I2C| MCP[MCP23008]
    MCP -->|8 TRIG lines| US[8 HC-SR04 sensors]
    US -->|8 ECHO lines| MUX[74HC151 multiplexer]
    ESP -->|S0 S1 S2| MUX
    MUX -->|Selected ECHO| ESP
```

| Component | Purpose |
|---|---|
| HC-SR04 × 8 | Sends ultrasound and returns an ECHO pulse. |
| MCP23008 | Gives the ESP32 eight TRIG outputs through I2C. |
| 74HC151 | Selects one of eight ECHO signals for GPIO4. |
| US board | Connects each sensor and provides ECHO level conversion; verify electrically. |

| Sensor | MCP23008 output | Mux channel | S2 S1 S0 |
|---|---|---:|---|
| US1 | GP7 | 3 | 011 |
| US2 | GP6 | 2 | 010 |
| US3 | GP5 | 1 | 001 |
| US4 | GP4 | 0 | 000 |
| US5 | GP3 | 7 | 111 |
| US6 | GP2 | 6 | 110 |
| US7 | GP1 | 5 | 101 |
| US8 | GP0 | 4 | 100 |

### Sensor timing

![Eight ultrasonic sensors firing sequentially, with separate Pi status timing](docs/ultrasonic-scan.svg)

| Timing | Value | Purpose |
|---|---:|---|
| Sound frequency | 40 kHz | Fixed by each HC-SR04. |
| TRIG HIGH | At least 10 µs | Starts a measurement; I2C makes the actual pulse longer. |
| Echo timeout | 30 ms | Maximum time from trigger attempt start to a completed echo. |
| Wait after TRIG LOW | At least 65 ms | Reduces interference before the next sensor fires. |
| Full scan | At least 520 ms | 8 × 65 ms, plus overhead. |
| New readings per sensor | At most ~1.9 Hz | 1 / 0.520 s. |
| Pi status rate | About 10 Hz | Sends the latest saved readings, even if some have not changed. |

**Crosstalk:** If two sensors transmit together, one may detect the other sensor's sound. The code separates the measurements in time instead of changing the 40 kHz sound frequency. The multiplexer selects the electrical ECHO signal; it does not prevent acoustic interference. Test the timing with all eight sensors installed.

### Measuring distance

![TRIG and ECHO pulse timing](docs/ultrasonic-echo.svg)

| Step | What the code does |
|---|---|
| 1. Select | `mux_channel[]` selects the ECHO input using S0, S1 and S2. |
| 2. Trigger | MCP23008 sets only the selected sensor's TRIG HIGH, then LOW. |
| 3. Capture | `echo_isr()` records the rising and falling ECHO edges. |
| 4. Calculate | Subtracts the two timestamps to find the pulse width. |
| 5. Save | Stores the distance, timestamp and validity in `readings[]`. |
| 6. Repeat | Waits for the next trigger time, then advances to the next sensor. |

```c
int64_t width_us = fall_us - rise_us;
float distance_m = width_us * 0.0001715f;
```

Sound travels at approximately 343 m/s. Divide by two because it travels to the object and back. Example: a 5,830 µs pulse is about 1 m.

### Functions and invalid readings

| Function | Purpose |
|---|---|
| `io_ultrasonic_init()` | Sets up the expander, mux GPIOs and ECHO interrupt. |
| `io_ultrasonic_update()` | Selects, triggers and processes one sensor at a time without busy-waiting for the echo. |
| `echo_isr()` | Records edge times even between main-loop calls. |
| `io_ultrasonic_get()` | Returns the latest saved distance, validity and timestamp. |

| Situation | Result |
|---|---|
| Valid echo between 0.02 and 4 m | Save the new reading. |
| New measurement in progress | Keep the previous reading if still valid and fresh. |
| No completed echo by 30 ms, stuck HIGH or out of range | Mark the reading invalid. |
| Reading is 1 s old or more | Mark it invalid. |
| I2C trigger write fails | Stop triggering; invalidate all eight readings. |

No echo is not proof that the path is clear. All eight sensors use the same rules. Sensor locations are needed later for ROS transforms and direction-specific avoidance.

## 4. I2C and input modules

| File | Components | How the code works |
|---|---|---|
| `io_i2c.c` | MCP23008, ADS1115 | Initializes the bus and reads/writes chip registers. |
| `io_shiftreg.c` | Two 74HC165s | Loads 16 parallel inputs and clocks them into the ESP32 using three pins. |
| `io_inputs.c` | Shift registers, switches, ERR | Reads the chain once and separates deadman, fault and joystick signals. |
| `io_modeswitch.c` | Mode switch | Checks that exactly one active-low mode contact is selected. |
| `io_deadman.c` | Deadman switch | Original helper; main uses `io_inputs.c` instead to avoid reading twice. |

| I2C setting | Value |
|---|---|
| SDA / SCL | GPIO5 / GPIO6 |
| Bus speed | 400 kHz |
| MCP23008 address | 0x20 |
| ADS1115 address | 0x4B |
| Transaction timeout | ~10 ms, at least one tick |

Use external pull-ups to 3.3 V. Fix the bus and restart if ultrasonic triggering stops after an I2C error.

| Mode value | Meaning |
|---:|---|
| 0 | Manual |
| 1 | Assisted |
| 2 | Autonomous |
| 3 | Invalid |

The current code reports the mode; it does not implement manual or assisted driving. LOW deadman and LOW Sabertooth fault are interpreted as stop signals. Verify the actual switch polarity. The hardware E-stop must work independently.

## 5. io_sabertooth.c — motor driver

```mermaid
flowchart LR
    ESP[ESP32 UART1] -->|TX GPIO43 to S1| SB[Sabertooth 2x32]
    SB -.->|S2 to RX GPIO44 - readback disabled| ESP
    SB --> M1[Motor 1]
    SB --> M2[Motor 2]
    SB -->|ERR| SR[Shift register]
```

| Setting | Value |
|---|---|
| UART | UART1, 9600 baud, 8N1 |
| Legacy packet address | 128 |
| Output range | -127 to +127 |
| Readback | OFF by default |

Connect common ground. Verify S2 voltage conversion to 3.3 V and match serial settings in DEScribe.

### Sending motor commands

| Byte | Purpose |
|---:|---|
| 1 | Address (128) |
| 2 | Command (0/1 for M1 forward/reverse, 4/5 for M2) |
| 3 | Power level (0–127) |
| 4 | Checksum: sum of first three bytes AND 0x7F |

| Function | What it does |
|---|---|
| `io_sabertooth_init()` | Sets up UART and sends zero to both motors. |
| `make_motor_packet()` | Builds the four-byte command. |
| `io_sabertooth_set_motors()` | Sends one packet per motor; an invalid output request sends zero. |
| `io_sabertooth_stop()` | Requests zero motor output. |

A successful UART write does not prove that the motors stopped. Verify the driver's independent timeout and braking hardware before motion.

### Reading information from the driver

| Request | Example reply | Interpreted value |
|---|---|---|
| M1: getb | M1:B273 | 27.3 V |
| M1: getc | M1:C-14 | -1.4 A |
| M2: getc | M2:C-10 | -1.0 A |
| M1: gett | M1:T27 | 27 °C |
| M2: gett | M2:T28 | 28 °C |

These are examples, not live data. Temperature refers to the driver output transistors, not the motors. Negative current can indicate regeneration; motor current is not battery current or SOC.

| Code | What it does |
|---|---|
| `io_sabertooth_poll()` | Sends one query at a time and checks for replies without waiting for them. |
| `parse_reply()` | Checks the reply prefix and numeric value. |
| `finish_query()` | Advances to the next request after a reply or timeout. |
| `io_sabertooth_get()` | Returns saved values and marks readings 2 s old or more invalid. |

Enable `SABERTOOTH_READBACK` only after checking S2 wiring, voltage conversion and plain-text support. The code uses CR/LF and expects replies without an extra checksum. Compare results with DEScribe while motion is independently inhibited.

[Sabertooth 2x32 manual](https://www.dimensionengineering.com/datasheets/Sabertooth2x32.pdf)

## 6. Battery and output modules

| File | Component | How the code works |
|---|---|---|
| `io_battery.c` | ADS1115 | Selects AIN0 and AIN1, reads ADC codes and converts them to battery voltages. |
| `io_battery.c` | MCP73871 | Decodes PG, STAT1 and STAT2 from the shift-register snapshot. |
| `battery_led.c` | Two WS2812 LEDs | Sets the drive and logic battery LED colors. |
| `io_outputs.c` | GPIO10 | Controls charger supply enable on one PCB revision; not a brake output. |

| ADC input | Battery | Divider (top / bottom) | Example ADC voltage |
|---|---|---|---|
| AIN0 | Logic | 100k / 330k | 3.22 V at 4.2 V |
| AIN1 | Drive | 100k / 13k | 3.36 V at 29.2 V |

`READ_BATTERY_ADC` is OFF initially. Verify ADC supply, input limits, resistor tolerances and charger status logic before enabling it. ADC conversions add delay. Battery SOC stays 255 (unknown) until a real SOC method is available.

| LED state | Color |
|---|---|
| Normal | Green |
| Low | Amber |
| Charging | Blue |
| Fault | Red |
| Off | Off |

LEDs and charger enable are not activated by main until wiring, thresholds and PCB revision are confirmed.

## 7. safety.c — stop conditions

| Condition | Software response |
|---|---|
| Any valid sensor ≤ 2.0 m | Obstacle flag. |
| All eight valid and ≥ 2.2 m | Clear obstacle flag. |
| Any invalid sensor | Block clearance. |
| Deadman or Sabertooth fault | Stop input flag. |
| No valid Pi command for 250 ms | Timeout flag. |
| Invalid mode | Mode fault flag. |

The distance thresholds are provisional test values, not validated stopping distances. The obstacle flag starts set. Between 2.0 and 2.2 m it keeps its previous state.

`main.c` latches a stop when any safety flag is set or motor UART fails. To clear the latch, the Pi must send a new reset edge with zero speed, motor enable OFF, matching mode and no active faults. Even after reset, this build sends only zero motor commands.

## 8. ESP32–Pi communication

| File | How the code works |
|---|---|
| `comms.c` | Receives commands, checks the frame and checksum, tracks timeout and sends status. |
| `comms_usb.c` | USB Serial/JTAG, normally /dev/ttyACM0. |
| `comms_uart.c` | Backup UART2, 115200 baud, GPIO40 TX / GPIO39 RX. |

Select one connection at startup. For UART, cross TX/RX and connect common ground. Do not mix text logs with the binary data.

### Packet format

```text
AA | Type | Payload length | Payload | XOR checksum
```

Checksum includes AA and every preceding byte. Multi-byte fields are little-endian. Version 1.

| Type | Direction | Payload |
|---|---|---|
| 01 | Pi → ESP32 | 7 bytes: version, mode, flags, int16 linear mm/s, int16 angular millirad/s. |
| 04 | ESP32 → Pi | 55 bytes: full status below. |

Command flags: bit 0 = motor enable, bit 1 = reset. Old type 02 and 03 functions remain available; the current main sends type 04.

| Full status field | Type |
|---|---|
| Version, mode, safety flags, fault flags | 4 uint8 |
| Raw input bits | uint16 |
| US1–US8 distances | 8 uint16 mm |
| US1–US8 ages | 8 uint16 ms |
| Drive and logic voltage | 2 uint16 mV |
| Battery flags, drive SOC, Sabertooth valid mask | 3 uint8 |
| Sabertooth voltage, M1/M2 current, M1/M2 temperature | 5 int16 (0.1 V, 0.1 A, 0.1 A, °C, °C) |

| Field | Meaning |
|---|---|
| Distance or age = 65535 | Invalid; divide valid distances by 1000 for meters. |
| Battery flags bits 0–4 | ADC valid, charger present, charging, complete, fault. Charger flags unavailable with ADC disabled. |
| SOC = 255 | Unknown. |
| Sabertooth valid bits 0–4 | Match the five Sabertooth values in order. |
| Safety bits 0–6 | Obstacle, invalid sensor, stop input, timeout, invalid mode, latched stop, motor inhibited. |
| Fault bits 0–2 | Motor UART error, Sabertooth fault input, ultrasonic initialization failure. |

The Pi/ROS parser must support type 04 before the app can use the new readings.

## 9. Build and test

```bash
pio run
pio run -t upload
python3 tools/read_status.py /dev/ttyACM0
```

Install pyserial in a Python virtual environment if needed. Close other serial monitors. The script is read-only, so a Pi timeout flag is expected.

| Test | Check |
|---|---|
| Power and wiring | Keep motion inhibited; verify rails, mux enable, ECHO voltage and cables. |
| Ultrasonics | Test one sensor, then all eight. Check mapping, timing, crosstalk and invalid readings. |
| Inputs | Check mode, deadman and fault polarity. |
| Battery and Sabertooth | Verify ADC limits, charger logic and readback against instruments/DEScribe. |
| Before motion | Verify independent E-stop, brakes, driver timeout and wheel calibration. |

Previous motor test: `reference/main_motor_test.c`. Motion calibration, braking, manual/assisted driving, final obstacle rules and Pi/app changes are not part of this stationary build. Build and hardware tests are still pending.
