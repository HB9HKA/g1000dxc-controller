# Wiring Guide

## Overview

The system uses three components wired together:

```
Yaesu G-1000DXC
  Mini-DIN port
       │
       ├─ Pin 1 (CW)  ──────────────── Relay CW  ── ESP32 GPIO13
       ├─ Pin 2 (CCW) ──────────────── Relay CCW ── ESP32 GPIO12
       ├─ Pin 4 (position) ─┐
       └─ Pin 5 (GND) ──────┼──────── Common GND
                            │
                     15KΩ/10KΩ divider
                            │
                         Nano A7

Nano D10 (TX) ── 2.2KΩ ──┬── ESP32 GPIO16 (RX)
                          │
                        3.3KΩ
                          │
                         GND

Power relay ── ESP32 GPIO14 ── controls Yaesu controller mains
```

---

## Level Shifter: Nano TX → ESP32 RX

The Nano outputs 5V logic on D10. The ESP32 GPIO16 is 3.3V tolerant maximum.
A simple resistive voltage divider protects the ESP32:

```
Nano D10 (5V) ── 2.2KΩ ──┬── ESP32 GPIO16
                          │
                        3.3KΩ
                          │
                         GND
```

Output voltage at ESP32 pin: 5V × 3.3/(2.2+3.3) = **3.0V** ✓

---

## Position Sensor: Potentiometer Divider

The G-1000DXC outputs 0–4.8V from its internal potentiometer on Mini-DIN pin 4.
The Nano ADC accepts 0–5V maximum. A 15KΩ/10KΩ divider scales the signal:

```
Mini-DIN Pin 4 (0–4.8V) ── 15KΩ ──┬── Nano A7
                                   │
                                  10KΩ
                                   │
                                  GND (Mini-DIN Pin 5)
```

Maximum voltage at Nano A7: 4.8V × 10/(15+10) = **1.92V**

> **Note:** Due to the potentiometer's mechanical dead zone at the low end,
> the ADC does not reach 0 at 0° North. Calibration corrects for this offset.
> See [`docs/calibration.md`](../docs/calibration.md).

---

## Relay Modules

### CW and CCW Relays (GPIO12, GPIO13)
- Active **LOW** — relay energizes when GPIO is LOW
- Normally Open (N.O.) contact connects Mini-DIN pin 1 or 2 to GND
- This signals the Yaesu controller to rotate CW or CCW

### Power Relay (GPIO14)
- Active **HIGH** — relay energizes when GPIO is HIGH (inverted logic module)
- Switches mains power to the Yaesu G-1000DXC controller unit
- On ESP32 boot, GPIO14 initializes LOW → relay off → Yaesu controller off

> **Safety note:** If your power relay module uses active LOW logic like the
> CW/CCW relays, swap `POWER_RELAY_ON` and `POWER_RELAY_OFF` defines in the firmware.

---

## SoftwareSerial: Nano ↔ ESP32

| Nano Pin | ESP32 Pin | Direction | Notes |
|---|---|---|---|
| D10 (TX) | GPIO16 (RX) | Nano → ESP32 | Via 2.2K/3.3K level shifter |
| D11 (RX) | GPIO17 (TX) | ESP32 → Nano | Reserved, not currently used |
| GND | GND | — | Must be common ground |

Baud rate: **9600**  
Protocol: `R<integer>\n` — e.g. `R380\n` sent every 100ms

---

## Power Supply

- ESP32 and Nano: powered from USB or regulated 5V supply
- Yaesu G-1000DXC: powered from its own mains supply via power relay
- All GNDs must be connected together (ESP32, Nano, Yaesu Mini-DIN pin 5)
