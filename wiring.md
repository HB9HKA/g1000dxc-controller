# Wiring Guide

## Overview

The system uses three components wired together:

```
Yaesu G-1000DXC
  Mini-DIN port
       │
       ├─ Pin 1 (CW)  ──────────────────── Relay CW  ── ESP32 GPIO13
       ├─ Pin 2 (CCW) ──────────────────── Relay CCW ── ESP32 GPIO12
       ├─ Pin 4 (position, 0–4.8V) ──────────────────── Nano A7 (direct)
       └─ Pin 5 (GND) ──────────────────── Common GND

Nano D10 (TX, 5V) ── Level shifter HV1→LV1 ── ESP32 GPIO16 (RX, 3.3V)
Nano D11 (RX, 5V) ── Level shifter HV2→LV2 ── ESP32 GPIO17 (TX, 3.3V)
Nano 5V  ────────────────────────────────────── Level shifter HV
ESP32 3.3V ──────────────────────────────────── Level shifter LV

Power relay ── ESP32 GPIO14 ── controls Yaesu controller mains
```

---

## Level Shifter: Nano TX → ESP32 RX

The Nano outputs 5V logic on D10/D11. The ESP32 GPIO pins are 3.3V tolerant maximum.
A bidirectional logic level shifter module (BSS138-based, commonly available on AliExpress)
handles the translation cleanly in both directions.

```
Nano 5V  ──── HV (module high-voltage rail)
ESP32 3.3V ── LV (module low-voltage rail)
GND ────────── GND (both sides)

Nano D10 (TX) ─── HV1    LV1 ─── ESP32 GPIO16 (RX)
Nano D11 (RX) ─── HV2    LV2 ─── ESP32 GPIO17 (TX)
```

These modules typically have pinout: `HV | HV1 | HV2 | GND` on the high side
and `LV | LV1 | LV2 | GND` on the low side.

---

## Position Sensor: Direct Connection to Nano A7

The G-1000DXC outputs 0–4.8V from its internal potentiometer on Mini-DIN pin 4.
The Nano ADC reference voltage is 5V, so the input range 0–4.8V fits within the
ADC range without any voltage divider.

```
Mini-DIN Pin 4 (0–4.8V) ──────── Nano A7
Mini-DIN Pin 5 (GND)    ──────── Nano GND
```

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
