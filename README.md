# G-1000DXC Rotator Controller

An ESP32-based remote controller for the Yaesu G-1000DXC antenna rotator, with GS-232A emulation over TCP, web interface, and Arduino Nano as position sensor.

**Author:** HB9HKA  
**License:** MIT  
**Status:** Working / Field tested

---

## Features

- **GS-232A protocol** over TCP port 23 — compatible with PSTRotator, Ham Radio Deluxe, Hamlib, rotctld
- **Web UI** on port 80 — compass display, manual control, presets, accessible from any browser including smartphone
- **mDNS** — reachable as `http://rotore.local` and `telnet rotore.local 23` without fixed IP
- **Remote power control** — dedicated relay to switch the G-1000DXC controller on/off remotely
- **WiFiManager** — first boot creates a setup AP, credentials stored in flash
- **WiFi watchdog** — automatic reconnection every 30s
- **Safety relay stop** — forced stop after 60s of continuous rotation
- **Inertia compensation** — configurable overshoot offset to stop precisely on target
- **South zone handling** — forced CCW when near 180° pointing to North, avoiding direction ambiguity
- **Arduino Nano as ADC sensor** — solves ESP32 ADC nonlinearity at low voltages; communicates via SoftwareSerial UART

---

## Hardware Required

| Component | Notes |
|---|---|
| ESP32 WROOM DevKit | Any 30-pin variant with 4MB flash |
| Arduino Nano | ATmega328P, 5V version |
| 3× relay module | 5V coil, active LOW (CW, CCW); active HIGH (power) — or adjust defines |
| Resistor 2.2KΩ | Level shifter: Nano TX (5V) → ESP32 RX (3.3V) |
| Resistor 3.3KΩ | Level shifter voltage divider to GND |
| Voltage divider 15KΩ/10KΩ | Scales Yaesu pot output (~0–4.8V) to Nano ADC range (0–5V) |
| Jumper wires | |
| 5V power supply | For ESP32 + Nano; separate from Yaesu supply |

---

## Wiring Overview

See [`hardware/wiring.md`](hardware/wiring.md) for the full wiring diagram and connection details.

| ESP32 GPIO | Function |
|---|---|
| GPIO 12 | Relay CCW (active LOW) |
| GPIO 13 | Relay CW (active LOW) |
| GPIO 14 | Relay power G-1000DXC (active HIGH) |
| GPIO 16 | UART2 RX ← Nano D10 (via level shifter) |
| GPIO 17 | UART2 TX → Nano D11 (reserved, unused) |
| GND | Common ground with Nano and Yaesu controller |

| Nano Pin | Function |
|---|---|
| A7 | Potentiometer input (via 15K/10K divider) |
| D10 | SoftwareSerial TX → ESP32 GPIO16 |
| D11 | SoftwareSerial RX ← ESP32 GPIO17 (reserved) |

---

## Yaesu G-1000DXC External Control Port (Mini-DIN 6-pin)

| Pin | Function | Notes |
|---|---|---|
| 1 | Rotate CW | Pull to GND via relay |
| 2 | Rotate CCW | Pull to GND via relay |
| 3 | Speed control | 0–5V, not used in this project |
| 4 | Position output | 0–4.8V from internal potentiometer |
| 5 | GND | Common ground |
| 6 | N/C | |

---

## Calibration

See [`docs/calibration.md`](docs/calibration.md) for the full calibration procedure.

Current calibrated values (HB9HKA installation):

| Position | Nano ADC RAW |
|---|---|
| 0° North | 13 |
| 360° North | 923 |
| 400° (software limit) | 1019 |

---

## GS-232A Commands

| Command | Description | Response |
|---|---|---|
| `C2` | Request current azimuth | `AZ=xxx.x\r\n` |
| `Mxxx` | Go to azimuth xxx (0–400) | none |
| `A` / `Q` / `S` | Stop rotation | none |
| `PON` | Power on G-1000DXC | `POWER=ON\r\n` |
| `POFF` | Power off G-1000DXC | `POWER=OFF\r\n` |
| `PS` | Query power state | `POWER=ON\r\n` or `POWER=OFF\r\n` |

---

## PSTRotator Configuration

1. Open PSTRotator
2. Menu **Setup → Rotator**
3. Type: **GS-232A**
4. Mode: **TCP Client**
5. Host: `rotore.local` (or IP address)
6. Port: **23**

---

## First Boot — WiFi Setup

1. Power on the ESP32
2. Connect to the WiFi network **"RotorG1000-Setup"** from phone or PC
3. A configuration page opens automatically
4. Select your WiFi network, enter the password, save
5. ESP32 reboots and connects — IP and mDNS address printed on Serial Monitor at 115200 baud

To reset WiFi credentials: hold GPIO0 (BOOT button) low during boot.

---

## Project Structure

```
g1000dxc-controller/
├── README.md
├── LICENSE
├── firmware/
│   ├── esp32/
│   │   └── g1000dxc_rotator.ino
│   └── nano/
│       └── nano_sensor.ino
├── hardware/
│   └── wiring.md
└── docs/
    └── calibration.md
```

---

## Dependencies

Install via Arduino IDE Library Manager:

- **WiFiManager** by tzapu (≥ 2.0) — for ESP32 sketch only
- All other libraries are part of the ESP32 Arduino core or Arduino standard library

---

## Contributing

Issues and pull requests are welcome. If you adapt this project for a different rotator or add features, please open a PR or share your fork — particularly interested in:

- Support for elevation rotators (G-5500)
- ADS1115 external ADC variant (higher accuracy, no Nano required)
- OTA firmware update support

---

## License

MIT License — see [`LICENSE`](LICENSE) file.  
Free to use, modify and distribute with attribution.
