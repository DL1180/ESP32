# Wiring and serial reference

## GPIO and connectors

| Function | ESP32 GPIO |
|---|---|
| Shift register data / clock / load | 1 / 2 / 3 |
| Ultrasonic ECHO | 4 |
| I2C SDA / SCL | 5 / 6 |
| Mux S0 / S1 / S2 | 7 / 8 / 9 |
| Charger enable (PCB revision dependent) | 10 |
| Sabertooth TX / RX | 43 / 44 |
| Battery LEDs | 38 |

The Pi connects only through the XIAO USB-C data port. The mainboard To_RPi UART connector is unused by this firmware; GPIO40/39 are not configured for Pi communication. Check the assembled board's power arrangement before connecting USB to an externally powered XIAO.

Each ultrasonic sensor connects through its own US board. Match signals, not connector pin numbers.

| Signal | Mainboard pin | US board pin |
|---|---:|---:|
| GND | 1 | 5 |
| 3.3 V | 2 | 4 |
| TRIG | 3 | 2 |
| ECHO | 4 | 3 |
| 5 V | 5 | 1 |

Before testing: check the PCB revision, cables, supply voltages and ECHO level conversion. The 74HC151 enable pin (7) must be LOW; use its non-inverted output.

## Ultrasonic mapping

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

## Pi packet format

```text
AA | Type | Payload length | Payload | XOR checksum
```

Checksum includes AA and every preceding byte. Multi-byte fields are little-endian. Version 1.

| Type | Direction | Payload |
|---|---|---|
| 01 | Pi → ESP32 | 7 bytes: version, mode, flags, int16 linear mm/s, int16 angular millirad/s. |
| 04 | ESP32 → Pi | 55 bytes: full status below. |

Command flags: bit 0 = motor enable, bit 1 = reset. Flags 0 (disable) latch a stop. To reset, first send a neutral disable with reset LOW, then a neutral reset (flags 2) with matching mode and no faults. After the reset is acknowledged by the cleared latch, send a separate enable (flags 1). Another plain disable requires a new reset. Type 02 remains available. Main sends type 04 and attempts type 03 (10 bytes: version, requested linear/angular velocity, last successful UART M1/M2 commands as four int16 values, flags). Type 03 flags: latched, timeout, deadman, driver fault, UART OK (bits 0–4). These commands are not motor speed feedback.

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
| Battery flags bits 0–4 | ADC valid, charger present, charging, complete, fault. Charger flags update even with ADC disabled. Low-battery and ADC-fault states are internal to the ESP32 LED logic; no new packet fields. |
| SOC = 255 | Unknown. |
| Sabertooth valid bits 0–4 | Match the five Sabertooth values in order. |
| Safety bits 0–6 | Obstacle, invalid sensor, stop input, timeout, invalid mode, latched stop, motor inhibited. |
| Fault bits 0–2 | Motor UART error, Sabertooth fault input, ultrasonic initialization or runtime GPIO/I2C failure. |

The Pi/ROS parser must support type 04 before the app can use the new readings.
