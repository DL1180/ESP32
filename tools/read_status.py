"""Read full status packets from the ESP32."""
import struct
import sys
import serial

FORMAT = struct.Struct("<4BH8H8H2H3B5h")
assert FORMAT.size == 55

def checksum(data):
    result = 0
    for byte in data:
        result ^= byte
    return result

def main():
    port = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
    with serial.Serial(port, 115200, timeout=1) as ser:
        while True:
            if ser.read(1) != b"\xaa":
                continue
            header = ser.read(2)
            if len(header) != 2:
                continue
            packet = ser.read(header[1] + 1)
            if len(packet) != header[1] + 1:
                continue
            if checksum(b"\xaa" + header + packet[:-1]) != packet[-1]:
                continue
            if header != bytes((4, FORMAT.size)):
                continue
            v = FORMAT.unpack(packet[:-1])
            if v[0] != 1:
                continue
            sensors = " ".join(
                f"US{i+1}: {d/1000:.3f} m ({v[13+i]} ms)"
                if d != 65535 else f"US{i+1}: INVALID"
                for i, d in enumerate(v[5:13])
            )
            battery = f"drive={v[21]/1000:.2f} V logic={v[22]/1000:.2f} V" if v[23] & 1 else "ADC unavailable"
            names = ("battery V", "M1 A", "M2 A", "M1 C", "M2 C")
            saber = " ".join(f"{name}={v[26+i]/(10 if i<3 else 1):.1f}" if v[25] & (1<<i) else f"{name}=NA" for i,name in enumerate(names))
            print(f"{sensors} | {battery} | {saber} | safety=0x{v[2]:02x} fault=0x{v[3]:02x}", flush=True)

if __name__ == "__main__":
    main()
