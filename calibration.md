# Calibration Procedure

## Overview

Calibration maps the Arduino Nano's ADC raw values to azimuth degrees.
The Nano reads the G-1000DXC's internal potentiometer via a direct connection
to pin A7. The Yaesu potentiometer outputs 0–4.8V, which fits within the Nano's
5V ADC reference range without any voltage divider.

Three constants in `g1000dxc_rotator.ino` must reflect your physical installation:

```cpp
const int ADC_NANO_0   = 13;    // RAW @ 0° North
const int ADC_NANO_360 = 923;   // RAW @ 360° North
const int ADC_NANO_400 = 1019;  // RAW @ 400° software limit
```

---

## Why Calibration Is Needed

The G-1000DXC potentiometer does not output 0V at the mechanical 0° stop.
There is a small dead zone at the low end where the ADC reads near zero
but the antenna is already a few degrees off North.

Additionally, the ESP32's internal ADC has a nonlinear response below ~100mV,
which is why an Arduino Nano is used as the ADC frontend — its 10-bit ADC
is linear down to 0V.

---

## Equipment Needed

- PC or smartphone connected to the same WiFi network as the ESP32
- Serial Monitor (Arduino IDE, 115200 baud) — optional but useful
- A compass or known bearing reference to verify 0° North and 180° South

---

## Procedure

### Step 1 — Enable debug output

In `g1000dxc_rotator.ino`, ensure:
```cpp
const bool DEBUG_MODE = true;
```
Upload to ESP32. The Serial Monitor will print RAW and azimuth values every 2 seconds.

Alternatively, open `http://rotore.local/cal` in a browser — the page
auto-refreshes every 2 seconds and shows the current RAW value and calculated azimuth.

> **Note:** The `/cal` endpoint is available only when `DEBUG_MODE = true`.

### Step 2 — Find ADC_NANO_0 (0° North)

1. Rotate the antenna manually (using the Yaesu controller's manual buttons)
   to point exactly to **North (0°)** using a compass or known reference.
2. Note the RAW value shown in the Serial Monitor or `/cal` page.
3. Set `ADC_NANO_0` to this value.

> The RAW value at 0° North is typically small but non-zero due to the
> potentiometer dead zone. In the HB9HKA installation this is **13**.

### Step 3 — Find ADC_NANO_360 (360° North)

1. Rotate the antenna CW until it points to **North again after a full rotation (360°)**.
2. Note the RAW value.
3. Set `ADC_NANO_360` to this value.

> HB9HKA value: **923**

### Step 4 — Find ADC_NANO_400 (software limit)

1. Continue rotating CW slowly past 360° toward the mechanical stop.
2. Choose a safe stopping point well before the hard mechanical limit.
3. Note the RAW value at your chosen limit.
4. Set `ADC_NANO_400` to this value and `AZ_MAX` to the corresponding degrees.

> HB9HKA values: RAW **1019** → `AZ_MAX = 400.0°`  
> The Nano ADC saturates at 1023 before the mechanical stop (~405°).
> 400° was chosen as a safe software limit.

### Step 5 — Verify linearity

With the three points set, check an intermediate position:

1. Rotate to **South (180°)**.
2. Compare the displayed azimuth with the expected 180°.
3. If the error is more than ±2°, check the voltage divider resistor values
   or re-measure the calibration points more carefully.

### Step 6 — Disable debug mode for deployment

```cpp
const bool DEBUG_MODE = false;
```

Upload the final firmware before mounting on the roof.

---

## Calibrated Values — HB9HKA

| Position | Nano ADC RAW | Notes |
|---|---|---|
| 0° North | 13 | Potentiometer dead zone offset |
| 180° South | ~490 | Midpoint, used for linearity check |
| 360° North | 923 | Full rotation |
| 400° | 1019 | Software limit, ~5° before ADC saturation |

---

## Troubleshooting

**Azimuth reads too high or too low everywhere:**  
Re-check `ADC_NANO_0`. Even a few counts of error here shifts the entire scale.

**Azimuth is accurate at 0° and 360° but wrong in the middle:**  
The potentiometer may not be perfectly linear. This is normal for the G-1000DXC —
the error is typically less than ±3° and acceptable for ham radio use.

**RAW value drops suddenly to 0 before reaching 0° North:**  
This is the potentiometer mechanical dead zone. Do not try to operate in this region.
The firmware clamps azimuth to 0° minimum.

**Rotator stops 1–2° before the target:**  
Reduce `AZ_TOLERANCE` from 2.0 to 1.0. With the Nano ADC resolution of ~0.4°/step,
1.0° tolerance is reliable without causing oscillation.

**Rotator oscillates (hunts) around the target:**  
Increase `AZ_TOLERANCE`. Also check that `AZ_OVERSHOOT_COMP` is not too large.
