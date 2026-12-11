# ESP32 Wheelchair

The ESP32 reads the sensors and switches, communicates with the Sabertooth and sends data to the Raspberry Pi.

**Current build: stationary testing only.** Both motor commands stay at zero. Keep the hardware E-stop active and motion physically inhibited.

[GPIO connections, sensor mapping and Pi packet format](docs/wiring-and-packets.md)

## main.c

```mermaid
flowchart TD
    A[Initialize modules] --> B[Read Pi commands and switches]
    B --> C[Send zero motor commands when due]
    C --> D[Update ultrasonic and Sabertooth readings]
    D --> E[Check safety and reset request]
    E --> F[Read battery if enabled and due]
    F --> G[Send status if due]
    G --> H[Task delay]
    H --> B
```

The main loop calls the other modules. It requests a 5 ms delay between iterations, sends zero motor commands about every 20 ms and sends status to the Pi about every 100 ms. Battery updates, when enabled, are scheduled once per second. Actual timing depends on I2C, UART and task scheduling.

## io_ultrasonic.c

```mermaid
flowchart LR
    ESP[ESP32] -->|I2C| MCP[MCP23008]
    MCP -->|8 TRIG lines| US[8 HC-SR04 sensors]
    US -->|8 ECHO lines| MUX[74HC151]
    ESP -->|S0 S1 S2| MUX
    MUX -->|Selected ECHO| ESP
```

The MCP23008 gives us eight TRIG outputs. The 74HC151 multiplexer lets us read eight ECHO signals through one ESP32 input. Each sensor connects through its own US board.

### Timing

![Sequential ultrasonic measurements](docs/ultrasonic-scan.svg)

All eight sensors transmit at 40 kHz. We don't need to change their frequency because we trigger them at different times. If two sensors fire together, one can pick up the other's sound (crosstalk). The mux selects the ECHO signal, but it cannot stop sound from reaching another sensor.

| Setting | Value |
|---|---:|
| TRIG pulse | At least 10 µs |
| Echo timeout | 30 ms |
| Wait after TRIG LOW | At least 65 ms |
| Full scan | At least 520 ms |
| New readings per sensor | At most ~1.9 Hz |
| Pi status rate | About 10 Hz |

A full scan takes at least 8 × 65 = 520 ms, plus I2C and task delays. The Pi gets the latest saved readings every 100 ms, not eight new measurements every 100 ms.

### How the code measures distance

![TRIG and ECHO pulse timing](docs/ultrasonic-echo.svg)

1. Select the sensor's ECHO channel on the mux.
2. Use the MCP23008 to send a TRIG pulse. The code holds it HIGH for at least 10 µs; I2C adds time.
3. `echo_isr()` records the rising and falling edges of ECHO.
4. Calculate the distance and save it with a timestamp.
5. Wait until the next trigger time, then move to the next sensor.

```c
int64_t width_us = fall_us - rise_us;
float distance_m = width_us * 0.0001715f;
```

Sound travels at about 343 m/s. We divide by two because it travels to the object and back. For example, a 5,830 µs echo is about 1 m.

`io_ultrasonic_update()` advances the measurement without busy-waiting for the echo. `io_ultrasonic_get()` returns the last saved reading. The previous valid reading is kept while a new measurement is in progress.

Readings outside 0.02–4 m, failed echoes and readings at least 1 second old are invalid. An I2C trigger error invalidates all eight readings and stops triggering until the bus is fixed and the module is restarted. No echo does not mean the path is clear.

Check the 74HC151 enable pin (pin 7 must be LOW), ECHO voltage conversion and connector wiring. Test crosstalk with all eight sensors installed. All eight use the same timing and safety rules; their physical locations will be needed for ROS transforms and direction-specific avoidance.

## io_i2c.c

Sets up SDA (GPIO5) and SCL (GPIO6) at 400 kHz. The MCP23008 is at address 0x20 and the ADS1115 is at 0x4B. Both chips share the bus. Use external pull-ups to 3.3 V. The read/write functions use a timeout of about 10 ms (at least one tick).

## io_shiftreg.c

Two 74HC165 shift registers let us read 16 inputs using three ESP32 pins. The code loads the switch states, then clocks them into a 16-bit value.

## io_inputs.c

Reads the shift registers once per loop and separates the joystick, deadman and Sabertooth fault inputs. The code treats LOW deadman and LOW fault as stop signals. Verify the switch polarity on the hardware.

## io_modeswitch.c

Checks which mode contact is LOW: manual (0), assisted (1) or autonomous (2). If none or more than one is selected, it returns invalid (3). The modes are reported to the Pi; manual and assisted driving are not implemented yet.

## io_deadman.c

The original helper reads the deadman switch. Main now uses `io_inputs.c` so it doesn't need to read the shift registers twice. The hardware E-stop must work independently of the ESP32.

## io_sabertooth.c

```mermaid
flowchart LR
    ESP[ESP32 UART1] -->|GPIO43 TX to S1| SB[Sabertooth 2x32]
    SB -.->|S2 to GPIO44 RX| ESP
    SB --> M1[Motor 1]
    SB --> M2[Motor 2]
    SB -->|ERR| SR[Shift register]
```

UART1 is set to 9600 baud, 8N1, with Sabertooth address 128. TX sends motor commands; RX is intended for readback and is currently disabled. Connect common ground and verify S2 voltage conversion to 3.3 V.

### Motor commands

`io_sabertooth_init()` sets up UART and sends zero to both motors. `io_sabertooth_set_motors()` accepts two values from -127 to 127. A positive value selects forward, a negative value selects reverse and zero requests zero output.

```c
packet[0] = SABERTOOTH_ADDRESS;
packet[1] = output < 0 ? reverse_command : forward_command;
packet[2] = (uint8_t)(output < 0 ? -output : output);
packet[3] = (uint8_t)((packet[0] + packet[1] + packet[2]) & 0x7F);
```

The four bytes are the address, command, power level and checksum. Commands 0/1 select M1 forward/reverse; 4/5 select M2 forward/reverse. The function sends one packet per motor. An invalid output request sends zero.

```c
io_sabertooth_stop(); // Calls io_sabertooth_set_motors(0, 0)
```

The current main only sends zero. The output values are power commands, not measured speed. Wheel direction, speed calibration, steering, brakes and the driver's independent timeout still need testing. A successful UART write does not prove the motors stopped.

### Readback

`io_sabertooth_poll()` requests one value at a time, checks the reply and moves to the next request after a reply or timeout. It doesn't wait for the reply inside the main loop.

| Query | Example reply | Value |
|---|---|---|
| M1: getb | M1:B273 | 27.3 V |
| M1: getc | M1:C-14 | -1.4 A |
| M2: getc | M2:C-10 | -1.0 A |
| M1: gett | M1:T27 | 27 °C |
| M2: gett | M2:T28 | 28 °C |

These are example replies, not measured data. The temperature is for the driver output transistors, not the motors. Motor current is not battery current or SOC; negative current can indicate regeneration.

`io_sabertooth_get()` returns the saved values and marks readings 2 seconds old or more invalid. Readback is OFF until we verify S2 wiring and plain-text support in DEScribe. The code expects CR/LF queries and replies without an extra checksum. Compare against DEScribe while motion is inhibited.

[Sabertooth 2x32 manual](https://www.dimensionengineering.com/datasheets/Sabertooth2x32.pdf)

## io_battery.c

The ADS1115 measures logic battery voltage on AIN0 and drive battery voltage on AIN1. The code converts the ADC readings back to battery voltage using the voltage divider ratios. It also reads PG, STAT1 and STAT2 from the MCP73871 charger through the shift registers.

ADC readings are disabled for now. Check the input limits and divider tolerances: the 100k/330k divider gives about 3.22 V at 4.2 V, and the 100k/13k divider gives about 3.36 V at 29.2 V. Verify charger status logic too. ADC conversions add delay. Battery SOC remains 255 (unknown) until a real SOC method is available.

## battery_led.c

Controls two WS2812 LEDs on GPIO38, one for each battery. Green = normal, amber = low, blue = charging, red = fault. Not enabled in main yet.

## io_outputs.c

Controls GPIO10, used for charger enable on one PCB revision. Not enabled until the board revision is confirmed. This is not a brake output.

## safety.c

Checks the eight distances, deadman, Sabertooth fault, mode and Pi connection.

- Obstacle flag: any valid reading at or below 2 m.
- Clear obstacle flag: all eight readings valid and at least 2.2 m.
- Between those distances, keep the previous obstacle flag. The flag starts set.
- Invalid readings, stop inputs, invalid mode or no valid Pi command for 250 ms prevent clearance.

The distances are test values, not validated stopping distances. Main latches a stop if any safety flag is set or the motor UART fails. Reset requires a new reset edge, zero speed, motor enable OFF, matching mode and no active faults. Reset does not enable motion in this build.

## comms.c

Receives Pi commands, checks their format and XOR checksum, tracks the command timeout and sends status. The new status packet (type 04) contains all eight distances and their ages, battery readings, Sabertooth readings and safety flags. Distances are in meters in the sensor module and integer millimeters in the packet. The Pi parser still needs to support type 04. See the [packet format](docs/wiring-and-packets.md#pi-packet-format).

## comms_usb.c

USB Serial/JTAG connection to the Pi, normally `/dev/ttyACM0`. Do not mix text logs with binary packets.

## comms_uart.c

Backup UART2 connection at 115200 baud. ESP32 GPIO40 TX connects to Pi RX; GPIO39 RX connects to Pi TX. Connect common ground. Change `PI_LINK` to `COMMS_LINK_UART` in main to use it instead of USB.

## Build and test

```bash
pio run
pio run -t upload
python3 tools/read_status.py /dev/ttyACM0
```

Install pyserial in a Python virtual environment if needed and close other serial monitors. The script only reads data, so a Pi timeout flag is expected.

Keep motion independently inhibited. Check power and wiring, test one ultrasonic sensor and then all eight, verify switch polarity, and compare battery and Sabertooth readings with instruments/DEScribe. Before motion, verify independent E-stop, brakes, driver timeout and wheel calibration.

The previous motor test is in `reference/main_motor_test.c`. Build and hardware tests are still pending.
