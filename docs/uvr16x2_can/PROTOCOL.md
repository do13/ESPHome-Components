# TA CAN Bus Protocol — UVR16x2 Reverse Engineering Notes

Hardware: **LilyGo T-Connect Pro V1.1** (ESP32-S3) + **UVR16x2** Node 1 + **CMI** Node 56  
CAN speed: **50 kbps**  
ESPHome version: 2026.5.2

---

## Sources

| Source | Reliability |
|---|---|
| TA document *CAN-BUS UVR16x2 V0.1* (preliminary, undated) | Official but marked preliminary |
| Empirical sniffing: startup without CMI, then with CMI | Verified against live sensor readings |

---

## COB-ID Assignment (from official TA PDF)

For a device with Node ID `NID`:

| COB-ID | Object | Content |
|---|---|---|
| `0x180 + NID` | TPDO | Digital outputs — 1 bit per output, up to 32 |
| `0x1C0 + NID` | TPDO | **Analog data + unit codes** (combined, see below) |
| `0x200 + NID` | TPDO | Analog outputs 1–4 (4 × 16-bit LE, PDF only) |
| `0x240 + NID` | TPDO | Analog outputs 17–20 (PDF only) |
| `0x280 + NID` | TPDO | Analog outputs 5–8 (PDF only) |
| `0x300 + NID` | TPDO | Analog outputs 9–12 (PDF only) |
| `0x380 + NID` | TPDO | Analog outputs 13–16 (PDF only) |
| `0x480 + NID` | MPDO | **Request to trigger data broadcast from Node NID** |
| `0x580 + NID` | SSDO1 | Server → Client |
| `0x600 + NID` | SSDO1 | Client → Server |
| `0x700 + NID` | NMT  | Heartbeat (1 byte) + TA extended frame (8 bytes) |

---

## Key Finding: One Burst Per MPDO Request

The UVR16x2 sends **one burst of channel data per MPDO request**, then goes silent.
There is no autonomous continuous broadcasting. To receive regular data updates,
the MPDO request must be repeated at the desired update interval.

The component does this automatically via `mpdo_interval` (default 30s).
The CMI uses a similar interval of ~60s.

## Data Flow Sequence



**Without CMI on bus:** UVR16x2 sends only heartbeat on `0x701` — NO channel data.

**With CMI on bus:** CMI sends an MPDO request to the UVR16x2 → UVR16x2 starts broadcasting data.

The MPDO request that triggers data broadcasting:

```
COB-ID: 0x481  (= 0x480 + NID_target, here target = Node 1)
DATA:   81 01 4E 01 01 00 00 00

Byte 0: 0x81 = 0x80 + 0x01  → MPDO target addressing: Node 1
Byte 1: 0x01  ┐
Byte 2: 0x4E  ┘ Index 0x4E01 (little-endian)
Byte 3: 0x01    Subindex 1
Byte 4: 0x01    Data: enable
Bytes 5–7: 0x00
```

The component sends this request automatically when the UVR16x2 first reports Operational state (`NMT state = 0x05`) on its heartbeat.

---

## Observed Data Frame Format (confirmed, COB-ID `0x1C1`)

All analog channel data arrives on **COB-ID `0x1C1` = `0x1C0 + NID` = `0x1C0 + 1`**.

The PDF describes `0x1C0 + NID` as carrying "Einheiten" (unit codes only). In practice, these frames carry **both** the unit code **and** the current value — a richer format not described in the preliminary PDF.

```
Bytes:  0     1         2          3     4      5      6     7
        ────  ────────  ─────────  ────  ─────  ─────  ────  ────
        0x02  ch_0idx   unit_code  0x00  val_lo val_hi 0x00  0x00

ch_0idx:   0-indexed → user channel = ch_0idx + 1  (range 0x00–0x14)
unit_code: TA Einheiten code (see full table below)
val_lo/hi: signed int16, little-endian
```

### Startup sequence

1. **First burst** (immediately after MPDO request): all values = 0 (initialisation)
2. **Second burst** (~6 seconds later): real values with actual temperatures

Channels with value = 0 may be omitted from subsequent periodic broadcasts.

### Verified decoding (second burst with real values)

| DATA | ch_0idx | ch | unit | raw | decoded | Sensor | Match |
|---|---|---|---|---|---|---|---|
| `0200010086010000` | 0x00 | 1 | °C | 0x0186=390 | 39.0°C | T.Kollektor | ✓ |
| `02010100EC010000` | 0x01 | 2 | °C | 0x01EC=492 | 49.2°C | T.Speicher oben | ✓ |
| `02020100EB010000` | 0x02 | 3 | °C | 0x01EB=491 | 49.1°C | T.Speicher mitte | ✓ |
| `02030100D0010000` | 0x03 | 4 | °C | 0x01D0=464 | 46.4°C | T.Speicher unten | ✓ |
| `02040100FC000000` | 0x04 | 5 | °C | 0x00FC=252 | 25.2°C | T.Solar VL | ✓ |
| `02060100FF000000` | 0x06 | 7 | °C | 0x00FF=255 | 25.5°C | T.Kessel VL | ✓ |
| `02120B00D4090000` | 0x12 | 19 | kWh | 0x09D4=2516 | 251.6 kWh | Energie WW | ✓ |
| `02131300FF1E0000` | 0x13 | 20 | l | 0x1EFF=7935 | 7935 l | WW Gesamt | ✓ |
| `0214010001010000` | 0x14 | 21 | °C | 0x0101=257 | 25.7°C | T.Kaltwasser | ✓ |

All decoded values match Home Assistant sensors after component decoding.

---

## Startup NMT State Sequence

Both UVR16x2 and CMI go through the standard CANopen NMT boot sequence:

```
0x00 → 0x7F → 0x05
│       │       └── Operational (data active)
│       └────────── Pre-Operational
└────────────────── Initialising / Bootup
```

The component listens for the first `state = 0x05` heartbeat from the UVR16x2 and then sends the MPDO request, ensuring data starts flowing regardless of whether a CMI is present.

---

## Heartbeat Frames

### UVR16x2 — COB-ID `0x701` (Node 1)

Two frame types on the same COB-ID per cycle (~11 s):

| Length | Example | Interpretation |
|---|---|---|
| 1 byte | `05` | NMT heartbeat: state = Operational |
| 8 bytes | `05 87 01 01 9D 9B 9D 91` | TA-proprietary summary frame (not decoded) |

The 8-byte frame starts with the NMT state byte. Content beyond byte 0 is not understood.

### CMI — COB-ID `0x738` (Node 56 = 0x38)

Same two-frame pattern. The 8-byte CMI frame (`058A010100000000`) differs from the UVR16x2 frame — it likely carries a CMI-specific summary value.

---

## Digital Output Frame (COB-ID `0x181`, confirmed in PDF)

```
Byte 0: Digital outputs 1–8   (bit 0 = output 1)
Byte 1: Digital outputs 9–16
Byte 2: Digital outputs 17–24
Byte 3: Digital outputs 25–32

Example: DATA = 05 00 00 00
  → Output 1 ON, Output 3 ON, all others OFF
```

---

## TA Unit Code Table (from official PDF, complete)

| Code | Unit | Meaning | Scaling |
|---|---|---|---|
| 0 | — | Dimensionless | ×1 |
| 1 | °C | Temperature | ÷10 |
| 2 | W/m² | Solar irradiance | ÷10 |
| 3 | l/h | Flow rate | ×1 |
| 4 | s | Seconds | ×1 |
| 5 | min | Minutes | ×1 |
| 6 | l/Imp | Litres/pulse | ×1 |
| 7 | K | Kelvin (temp. diff.) | ÷10 |
| 8 | % | Relative humidity | ÷10 |
| 10 | kW | Power | ÷100 (*) |
| 11 | kWh | Energy | ÷10 |
| 12 | MWh | Energy | ÷10 |
| 13 | V | Voltage | ×1 |
| 14 | mA | Current | ×1 |
| 15 | h | Hours | ×1 |
| 16 | d | Days | ×1 |
| 17 | Imp | Impulses | ×1 |
| 18 | kOhm | Resistance | ×1 |
| 19 | l | Volume (litres) | ×1 |
| 20 | km/h | Wind speed | ×1 |
| 21 | Hz | Frequency | ×1 |
| 22 | l/min | Flow rate | ×1 |
| 23 | bar | Pressure | ×1 |
| 35 | l/d | Flow rate | ×1 |
| 36 | m/s | Speed | ×1 |
| 38 | m³/h | Gas/air flow | ×1 |
| 52 | g/m³ | Abs. humidity | ×1 |
| 54 | ° | Angle | ×1 |

> (*) **kW scaling (code 10) is assumed ÷100** based on CMI display showing 2 decimal places ("0.00 kW"). Solar power was 0 during all test captures — this remains unverified.

---

## Standard TPDO Analog Frames (PDF only, NOT observed)

The PDF describes analog values also on:
```
0x201  →  Ch 1–4  (4 × LE int16, no unit info)
0x281  →  Ch 5–8
...
```

These were **never observed** in any capture (with or without CMI).

**Older firmware:** Some sources report that sending an NMT heartbeat from another node (e.g. `0x702`) triggers the UVR16x2 to begin standard TPDO broadcasts. This only works with older firmware versions.

**Current firmware:** Standard TPDOs are inactive. The UVR16x2 only broadcasts via the `0x1C1` mechanism triggered by the MPDO request (`0x481`). This is the approach implemented in this component.

---

## ESPHome Native API String Limit

ESPHome's native API uses nanopb for protobuf encoding. The text sensor state field has a
compile-time maximum size of **~255 bytes**. A single discovery JSON covering all 36 slots
(16 inputs + 4 DL-Bus + 16 outputs) consistently exceeded this limit (~433 bytes), causing
the state to be silently dropped by the API encoder — HA showed `unknown` despite the
`[S][text_sensor]` log entry confirming `publish_state` was called.

**Fix:** split discovery output into three separate text sensors (inputs / dl_bus / outputs),
each well under the limit. Units use ASCII in the discovery JSON (`C` not `°C`) as an
additional precaution.

---

## Open Questions

| # | Topic | Status |
|---|---|---|
| 1 | kW scaling: ÷100 or ÷10? | **Assumed ÷100** — needs non-zero solar measurement |
| 2 | Does periodic broadcast continue indefinitely after one request? | Likely yes, but not long-term tested |
| 3 | Does UVR16x2 rebooting require a new MPDO request? | **Yes** — component handles this via heartbeat monitoring |
| 4 | Channel 1 (T.Kollektor) ch_0idx always present? | ✓ Seen in second burst (`02 00 01 00 86 01 00 00`) |
| 5 | Zero-value channels omitted from periodic broadcast? | Likely yes (ch13/14/17/18 not seen when = 0) |
| 6 | Content of 8-byte `0x701` / `0x738` frames beyond byte 0? | Unknown — not decoded |
| 7 | `idx=0x20D0 sub=N` for analog outputs: returns setpoint (1), not actual % value | **Open** — actual output % likely at `idx=0x5800` sub=N. CMI reads `0x5800 sub=32 = 11 [/10=1.1]` and output 16 shows 1.0 while display shows 30% |
| 8 | Correct SDO index for analog output actual values? | Candidates: `0x5800`, `0x5850`, `0x5858`. Enable `sdo_sniff: true` and look for value ~300 (30% × 10) in responses |
