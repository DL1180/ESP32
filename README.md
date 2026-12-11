# ESP32 Wheelchair

The ESP32 reads the eight ultrasonic sensors, switches and battery information, talks to the Sabertooth, and sends data to the Raspberry Pi.

**This version is for stationary testing.** Motor commands are always zero. Keep the hardware E-stop active and motor motion physically inhibited. The code still needs a build and hardware test.

## Connections

| Function | ESP32 GPIO |
|---|---|
| Shift register data, clock, load | 1, 2, 3 |
| Ultrasonic ECHO | 4 |
| I2C SDA, SCL | 5, 6 |
| Mux S0, S1, S2 | 7, 8, 9 |
| Charger enable (depends on PCB revision) | 10 |
| Sabertooth TX, RX | 43, 44 |
| Pi backup UART TX, RX | 40, 39 |
| Battery LEDs | 38 |

The ESP32 mounts on the mainboard. Each sensor connects through its own US board. Match the signals, not the pin numbers:

| Mainboard pin | US board pin | Signal |
|---|---|---|
| 1 | 5 | GND |
| 2 | 4 | 3.3 V |
| 3 | 2 | TRIG |
| 4 | 3 | ECHO |
| 5 | 1 | 5 V |

Check the actual PCB revision, cable continuity, supply voltages and ECHO level conversion. The 74HC151 enable pin (7) must be LOW. Use its non-inverted output.

## What each file does

### main.c
Starts the modules, reads the sensors and inputs, checks for stop conditions and sends status to the Pi about every 100 ms (10 Hz). USB is the default. Change PI_LINK to COMMS_LINK_UART for the backup connection. The loop requests a 5 ms delay, rounded to at least one FreeRTOS tick. Actual timing depends on I2C and UART work. This is not a guaranteed safety deadline.

### io_ultrasonic.c
Reads all eight HC-SR04 sensors. The MCP23008 gives us eight TRIG outputs using I2C. The 74HC151 multiplexer lets us read eight ECHO signals using one ESP32 input and three select pins.

| Sensor | MCP23008 | Mux channel |
|---|---|---|
| US1 | GP7 | 3 |
| US2 | GP6 | 2 |
| US3 | GP5 | 1 |
| US4 | GP4 | 0 |
| US5 | GP3 | 7 |
| US6 | GP2 | 6 |
| US7 | GP1 | 5 |
| US8 | GP0 | 4 |

**Why not change the frequency?** Each HC-SR04 produces its own 40 kHz sound. We control when it fires, not the sound frequency. If two fire together, one can hear the other's echo (crosstalk). We trigger one at a time and leave at least 65 ms after each trigger ends before the next one. The mux only selects the electrical ECHO signal; it does not block sound.

A full scan takes at least 520 ms, or about 1.9 new readings per second per sensor at best. The 10 Hz status update can repeat readings. Test crosstalk in the actual hallway.

Distance (m) = echo time (microseconds) x 0.0001715. An interrupt records the echo edges. The timeout is 30 ms and the accepted range is 0.02–4 m. Keep the previous reading during the next measurement. Failed or 1-second-old readings are invalid. No echo does not mean the path is clear.

All eight sensors use the same timing and safety rules. Their physical locations are needed for ROS transforms and direction-specific avoidance later, not for measuring distance.

### io_i2c.c
SDA and SCL let the ESP32 talk to several chips using two wires. MCP23008 address: 0x20. ADS1115 address: 0x4B. Bus speed: 400 kHz. Use external pull-ups to 3.3 V. Transactions time out after about 10 ms (at least one tick). If an ultrasonic I2C write fails, the module stops triggering and marks all readings invalid. Fix the bus and restart.

### io_shiftreg.c
Two 74HC165 shift registers turn 16 input signals into serial data using three ESP32 pins. These inputs include the mode switch, joystick, deadman, charger and Sabertooth fault.

### io_inputs.c
Reads the shift registers once and separates the useful inputs. LOW deadman and LOW Sabertooth fault are treated as stop signals. Check the actual switch polarity before motion.

### io_modeswitch.c
Decodes manual (0), assisted (1), autonomous (2), or invalid (3). Exactly one active-low mode contact should be selected. This version reports the mode; manual and assisted driving are not implemented.

### io_deadman.c
Original helper reads the deadman switch. The main loop uses io_inputs.c instead, so it does not read the shift registers twice. The Pi timeout is handled by comms.c. The hardware E-stop must work independently.

### io_sabertooth.c
The Sabertooth 2x32 controls both motors. UART1 uses 9600 baud, 8N1, address 128. ESP32 TX (GPIO43) goes to S1. S2 goes to RX (GPIO44) through verified 3.3 V level conversion. Connect the grounds. Match the baud rate and serial settings in DEScribe.

Motor commands still use the original four-byte packet: address, command, power (0–127), checksum. Commands 0/1 are M1 forward/reverse; 4/5 are M2 forward/reverse. A bad output request sends zero instead of keeping the old command. A successful UART write does not prove that the motor stopped.

The new readback code uses the 2x32's plain-text queries. It sends one request, checks the reply, then moves to the next request. It does not wait for a reply inside the control loop.

| Request | Example reply | Meaning |
|---|---|---|
| M1: getb | M1:B273 | 27.3 V |
| M1: getc | M1:C-14 | -1.4 A |
| M2: getc | M2:C-10 | -1.0 A |
| M1: gett | M1:T27 | 27 C |
| M2: gett | M2:T28 | 28 C |

These are examples, not live data. Negative current can indicate regeneration. Motor current is not battery current or charge percentage. The temperatures are for the driver output transistors, not the motors themselves. Replies expire after 2 seconds.

Readback is OFF initially. Set SABERTOOTH_READBACK to 1 after checking S2 wiring, voltage conversion and plain-text support in DEScribe. Queries use CR/LF and expect replies without an extra checksum. Compare the readings with DEScribe while motion is independently inhibited. Configure and test the driver's independent timeout and braking before movement.

[Sabertooth 2x32 manual](https://www.dimensionengineering.com/datasheets/Sabertooth2x32.pdf), sections on serial mode and extended get commands.

### io_battery.c
The ADS1115 reads the drive and logic battery voltages through voltage dividers. The MCP73871 charger gives PG, STAT1 and STAT2 signals. Battery percentage stays unknown (255) until a real SOC method is available.

READ_BATTERY_ADC is OFF initially. Check the ADC supply and dividers first: 100k/13k gives about 3.36 V at 29.2 V, and 100k/330k gives about 3.22 V at 4.2 V. Verify the actual input limits, resistor tolerances and charger status logic. ADC conversions add delay. Sabertooth voltage is a separate reading.

### battery_led.c
Controls two WS2812 LEDs on GPIO38. Colors indicate normal, low, charging or fault. Not enabled in main.c until the LED wiring and battery limits are checked.

### io_outputs.c
Controls GPIO10, used for charger power enable on one PCB revision. Not enabled until the assembled revision is confirmed. Not a brake output.

### safety.c
Checks all eight sensors, stop inputs, Pi timeout and mode. Any invalid sensor blocks clearance. Test thresholds: stop at 2.0 m or closer; clear only when all eight are at least 2.2 m. These are not validated stopping distances. A stop stays latched until the Pi sends a new reset edge with zero speed, motor enable off, matching mode and no active faults. Even after reset, this test build cannot command movement.

### comms.c
Receives Pi commands and sends status. Checks start byte, type, length, version and XOR checksum. Reports a timeout after 250 ms without a valid command. Old command and status functions are preserved. The new main sends full status type 04 with all eight sensors. Update the Pi/ROS parser before using this data in the app.

### comms_usb.c
USB Serial/JTAG connection to the Pi, usually /dev/ttyACM0. Do not mix text logs with the binary packets.

### comms_uart.c
Backup Pi connection using UART2 at 115200 baud. GPIO40 TX to Pi RX, GPIO39 RX to Pi TX, common ground. Select one link at startup.

## Pi data format

Frame: AA, type, payload length, payload, XOR of all preceding bytes including AA. Multi-byte values are little-endian.

Command type 01 (7 bytes): version, mode, flags (bit 0 enable, bit 1 reset), int16 linear mm/s, int16 angular millirad/s. Version 1.

Full status type 04 (55 bytes):

| Field | Type |
|---|---|
| Version, mode, safety flags, fault flags | 4 uint8 |
| Raw input bits | uint16 |
| US1–US8 distances | 8 uint16 mm |
| US1–US8 ages | 8 uint16 ms |
| Drive and logic voltage | 2 uint16 mV |
| Battery flags, drive SOC, Sabertooth valid mask | 3 uint8 |
| Sabertooth voltage, M1/M2 current, M1/M2 temperature | 5 int16 (0.1 V, 0.1 A, 0.1 A, C, C) |

Distance and age 65535 = invalid. Divide valid distances by 1000 for meters. Battery flags bits 0–4: ADC valid, charger present, charging, complete, fault (charger flags unavailable with ADC disabled). SOC 255 = unknown. Sabertooth valid bits 0–4 match the five values. Safety bits 0–6: obstacle, invalid sensor, stop input, timeout, invalid mode, latched stop, motor inhibited. Fault bits 0–2: motor UART error, Sabertooth fault input, ultrasonic initialization failure.

## Test

```bash
pio run
pio run -t upload
python3 tools/read_status.py /dev/ttyACM0
```

Install pyserial in a Python virtual environment if needed. Close other serial monitors first. The script is read-only, so the Pi timeout flag is expected.

1. Keep motion independently inhibited. Check power, mux enable, ECHO voltage and cables.
2. Test one sensor, then add the other seven. Check that each reading matches its physical sensor.
3. Check timing, crosstalk and invalid readings.
4. Verify switch polarity, battery inputs and Sabertooth readback.
5. Verify E-stop, brakes, driver timeout and wheel calibration before any motion testing.

The previous motor test is saved in reference/main_motor_test.c. Motion calibration, braking, manual/assisted driving, final obstacle rules and Pi/app changes are not part of this stationary test. Build and hardware tests are still pending.
