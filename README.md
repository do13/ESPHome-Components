# ESPHome Components — Fork of SzczepanLeon/esphome-components

This is a fork of [SzczepanLeon/esphome-components](https://github.com/SzczepanLeon/esphome-components) (version 5, based on Kuba's [IoTLabs-pl fork](https://github.com/IoTLabs-pl/esphome-components)).

**Added components:**

| Component | Description |
|---|---|
| [`uvr16x2_can`](#uvr16x2_can) | Technische Alternative UVR16x2 heating controller via CAN bus |
| [`mbus`](#mbus) | Wired M-Bus (EN 13757) reader for heat meters and other M-Bus devices |

**Changes to existing components:**

| Component | Change |
|---|---|
| `wmbus_common` | Added `driver_kamwater.cpp` — kamwater driver with compact frame D436 fix |

> **CC1101 support:** [version 4](https://github.com/SzczepanLeon/esphome-components/tree/version_4) · [version 3](https://github.com/SzczepanLeon/esphome-components/tree/version_3) · [version 2](https://github.com/SzczepanLeon/esphome-components/tree/version_2)

---

## uvr16x2_can

Decodes analog and digital network variables from a **Technische Alternative UVR16x2** heating controller via CAN bus. Exposes all configured channels as native ESPHome `sensor` and `binary_sensor` entities, visible in Home Assistant.

> **Status:** Working, tested on LilyGo T-Connect Pro V1.1 (ESP32-S3) with UVR16x2 at 50 kbps.

**Dependencies:** [`canbus`](https://esphome.io/components/canbus/)

### How it works

- **CAN network variables (MPDO):** ESP32 waits for the UVR16x2 operational heartbeat (`0x701`), then sends an MPDO request on `0x481`. The UVR16x2 responds with a burst of channel data frames on `0x1C1`. Repeats every `mpdo_interval` seconds.
- **SDO reads:** Physical inputs, DL-Bus sensors and outputs are read directly via CANopen SDO (`0x601`/`0x581`) every `sdo_poll_interval` seconds — independent of any CMI connection.
- **Discovery:** A button press scans all 36 slots (16 inputs + 4 DL-Bus + 16 outputs) and publishes three JSON text sensors listing all found values. Use this to identify what to add to your YAML.

**Important:** The UVR16x2 sends **one burst of channel data per MPDO request**, then goes silent. There is no autonomous continuous broadcasting — `mpdo_interval` controls the effective update rate. Without a CMI or this component sending the request, the UVR16x2 broadcasts nothing (only its NMT heartbeat on `0x701`).

### CAN bus layout (COB-IDs for Node ID 1)

| COB-ID | Type | Content |
|---|---|---|
| `0x181` | TPDO | Digital outputs 1–32 (1 bit per output) |
| `0x1C1` | TPDO | Analog channel data + unit codes (see below) |
| `0x481` | MPDO | Request sent by this component to trigger data burst |
| `0x581` | SSDO1 | Server → Client (SDO responses from UVR16x2) |
| `0x601` | SSDO1 | Client → Server (SDO requests from this component) |
| `0x701` | NMT | Heartbeat: 1-byte state + 8-byte TA proprietary frame |

Data frame format on `0x1C1`:
```
Byte 0: 0x02
Byte 1: channel index (0-based; channel N = index N-1)
Byte 2: TA unit code
Byte 3: 0x00
Byte 4-5: signed int16 little-endian (raw value)
Byte 6-7: 0x00
```

### Installation

```yaml
external_components:
  - source: github://YOUR_FORK/esphome-components@main
    components: [uvr16x2_can]
```

### Configuration reference

```yaml
uvr16x2_can:
  id: uvr_can
  canbus_id: can_bus
  node_id: 1            # UVR16x2 CAN node ID (default: 1)
  cmi_id: 56            # CMI node ID for heartbeat monitoring (default: 56)
  update_interval: 10s  # Interval for connected-sensors + data_age (default: 10s)
  cmi_timeout: 30       # Seconds without CMI heartbeat → cmi_connected = false
  node1_timeout: 30     # Seconds without UVR16x2 heartbeat → node1_connected = false
  mpdo_interval: 30     # MPDO re-request interval in seconds (default: 30)
  sdo_poll_interval: 60 # SDO poll cycle in seconds (default: 60)
  debug: false          # true = log all CAN frames (requires logger: level: DEBUG)
  sdo_sniff: false      # true = decode SDO traffic visible on bus (e.g. from CMI)

  # ── Discovery (button-triggered) ──────────────────────────────────────────
  # Press the discovery button → scans 36 slots → JSON published to text_sensors
  discovery_inputs: true    # {"1":"59.5C","2":"48.8C",...}
  discovery_dl_bus: true    # {"1":"24.8C","2":"24.3C"}
  discovery_outputs: true   # {"1":"EIN","2":"AUS",...}

  # ── Publish-on-change for CAN channels ───────────────────────────────────
  # By default every received value is published. Use these to reduce HA noise:
  channel_delta: 0.5      # only publish if value changed by ≥ 0.5 (unit depends on sensor)
  channel_heartbeat: 300  # always publish at least every 300s even without change
  # (for SDO sensors use ESPHome's built-in filters: - delta: 0.1 / - heartbeat: 600s)

  # ── CAN network variable channels (from UVR16x2 program) ─────────────────
  # Always declare unit_of_measurement explicitly — ESPHome does not auto-assign
  # units from device_class. Without it HA statistics record an empty unit.
  channels:
    - channel: 1
      name: "UVR T.Kollektor"
      unit_of_measurement: "°C"
      device_class: temperature
    - channel: 14
      name: "UVR Energie Solar"
      unit_of_measurement: "kWh"
      device_class: energy
      state_class: total_increasing

  digital_channels:
    - channel: 1
      name: "UVR Digital Out 1"

  # ── Physical inputs via SDO (idx=0x2050) ──────────────────────────────────
  physical_inputs:
    - input: 1
      name: "UVR T.Kollektor"
      device_class: temperature

  # ── DL-Bus sensors via SDO (idx=0x2150) ───────────────────────────────────
  dl_bus:
    - bus: 1
      name: "UVR DL-Bus 1"
      device_class: temperature

  # ── Outputs via SDO (idx=0x20D0) ──────────────────────────────────────────
  outputs:
    - output: 1
      name: "UVR Solarpumpe"
      accuracy_decimals: 0

  # ── Diagnostic sensors ────────────────────────────────────────────────────
  node_frames: true       # Heartbeat counter (device alive?)
  channel_updates: true   # Decoded CAN frames counter
  data_age: true          # Seconds since last channel update (>30s = problem)
  node1_connected: true   # UVR16x2 heartbeat within node1_timeout
  cmi_connected: true     # CMI heartbeat within cmi_timeout
  last_node_frame: true   # Last 8-byte hex from 0x701 (debug)
```

### Discovery workflow

1. Flash with `discovery_inputs/dl_bus/outputs: true` and empty `channels`/`physical_inputs`
2. Add a discovery button to your YAML:
   ```yaml
   button:
     - platform: template
       name: "UVR Discovery neu starten"
       icon: mdi:magnify-scan
       on_press:
         lambda: id(uvr_can).restart_discovery();
   ```
3. Press the button → wait ~10 s → three diagnostic text sensors fill with JSON:
   ```
   UVR Discovery Inputs:  {"1":"59.5C","2":"48.8C","4":"26.3C"}
   UVR Discovery DL-Bus:  {"1":"24.8C","2":"24.3C"}
   UVR Discovery Outputs: {"1":"EIN","2":"AUS","3":"AUS"}
   ```
4. Identify the slots you need, add them to `channels`/`physical_inputs`/`dl_bus`/`outputs`
5. Reflash → sensors appear in HA

### Unit scaling — complete TA unit code table

| TA Code | Unit | Scaling | Notes |
|---|---|---|---|
| 0 | — | ×1 | Dimensionless |
| 1 | °C | ÷10 | Temperature |
| 2 | W/m² | ÷10 | Solar irradiance |
| 3 | l/h | ×1 | Flow rate |
| 4 | s | ×1 | Seconds |
| 5 | min | ×1 | Minutes |
| 7 | K | ÷10 | Temperature difference |
| 8 | % | ÷10 | Relative humidity / position |
| 10 | kW | ÷100 | Power (*) |
| 11 | kWh | ÷10 | Energy |
| 12 | MWh | ÷10 | Energy |
| 13 | V | ×1 | Voltage |
| 14 | mA | ×1 | Current |
| 15 | h | ×1 | Hours |
| 16 | d | ×1 | Days |
| 19 | l | ×1 | Volume |
| 20 | km/h | ×1 | Wind speed |
| 22 | l/min | ×1 | Flow rate |
| 23 | bar | ×1 | Pressure |
| 43/44 | digital | — | 0 = OFF, 1 = ON |

> (*) kW scaling (÷100) is based on CMI display showing 2 decimal places. Solar power was 0 W during all test captures — **this remains unverified with a non-zero reading**.

### Known limitations

| # | Issue | Workaround |
|---|---|---|
| 1 | **Analog output % value:** `idx=0x20D0` returns relay state (EIN/AUS = 1/0), not the actual PWM percentage. CMI shows 30% while component reports `1.0`. Correct SDO index is likely `0x5800` but sub-index mapping is unconfirmed. | Use `sdo_sniff: true` with CMI active to identify the correct index. |
| 2 | **kW scaling unverified:** Unit code 10 uses ÷100 (assumed). | Verify on a sunny day with non-zero solar power. |
| 3 | **Silent UVR16x2 reboot:** If the UVR16x2 reboots, the component re-sends the MPDO request on the next `mpdo_interval` tick but not immediately. The `node1_connected` binary sensor will briefly go `false`. | Reduce `mpdo_interval` and `node1_timeout` if fast recovery is needed. |
| 4 | **ESPHome native API string limit (~255 bytes):** A single discovery JSON for all 36 slots exceeds this limit. Fixed by splitting into three separate text sensors. Unit labels use ASCII (`C` not `°C`) as additional precaution. | Already handled — no user action needed. |

### Full example — LilyGo T-Connect Pro V1.1 (ESP32-S3)

```yaml
external_components:
  - source: {type: local, path: components}
    components: [uvr16x2_can]

switch:
  - platform: gpio
    pin: GPIO10
    restore_mode: ALWAYS_ON
    internal: true          # CAN transceiver power enable

canbus:
  - platform: esp32_can
    id: can_bus
    tx_pin: GPIO6
    rx_pin: GPIO7
    bit_rate: 50kbps
    can_id: 0x015

button:
  - platform: template
    name: "UVR Discovery neu starten"
    icon: mdi:magnify-scan
    on_press:
      lambda: id(uvr_can).restart_discovery();

uvr16x2_can:
  id: uvr_can
  canbus_id: can_bus
  node_id: 1
  cmi_id: 56
  mpdo_interval: 30
  sdo_poll_interval: 60
  discovery_inputs: true
  discovery_dl_bus: true
  discovery_outputs: true

  channels:
    - {channel: 1,  name: "UVR T.Kollektor",       unit_of_measurement: "°C",  device_class: temperature}
    - {channel: 2,  name: "UVR T.Speicher oben",   unit_of_measurement: "°C",  device_class: temperature}
    - {channel: 13, name: "UVR Leistung Solar",     unit_of_measurement: "kW",  device_class: power, accuracy_decimals: 2}
    - {channel: 14, name: "UVR Energie Solar",      unit_of_measurement: "kWh", device_class: energy, state_class: total_increasing}
    - {channel: 19, name: "UVR Energie Warmwasser", unit_of_measurement: "kWh", device_class: energy, state_class: total_increasing}
    - {channel: 20, name: "UVR Warmwasser Gesamt",  unit_of_measurement: "L",   device_class: water,  state_class: total_increasing, accuracy_decimals: 0}

  physical_inputs:
    - {input: 1, name: "UVR Eingang 1", device_class: temperature}
    - {input: 2, name: "UVR Eingang 2", device_class: temperature}

  dl_bus:
    - {bus: 1, name: "UVR DL-Bus 1", device_class: temperature}
    - {bus: 2, name: "UVR DL-Bus 2", device_class: temperature}

  outputs:
    - {output: 1, name: "UVR Ausgang 1", accuracy_decimals: 0}

  node_frames: true
  channel_updates: true
  data_age: true
  node1_connected: true
  cmi_connected: true
```

See [`docs/uvr16x2_can/PROTOCOL.md`](docs/uvr16x2_can/PROTOCOL.md) for detailed reverse-engineering notes on the CAN protocol, and [`docs/uvr16x2_can/TODO.md`](docs/uvr16x2_can/TODO.md) for open issues and roadmap.

---

## mbus

Reads wired **M-Bus (EN 13757)** devices (heat meters, water meters, gas meters, etc.) via a UART-connected M-Bus master adapter. Uses the [wmbusmeters](https://github.com/wmbusmeters/wmbusmeters) driver library from `wmbus_common` for frame decoding — same drivers, wired instead of wireless.

> **Status:** Working, tested on LilyGo T-Connect Pro V1.1 (ESP32-S3) with EFE-33755096 heat meter via GPIO4/GPIO5 (UART1) at 2400 baud.

**Dependencies:** [`uart`](https://esphome.io/components/uart/), `wmbus_common`

### Installation

```yaml
external_components:
  - source: github://YOUR_FORK/esphome-components@main
    components: [wmbus_common, mbus]
```

### Configuration

```yaml
uart:
  - id: mbus_uart
    tx_pin: GPIO4
    rx_pin: GPIO5
    baud_rate: 2400
    data_bits: 8
    parity: EVEN
    stop_bits: 1

wmbus_common:
  drivers:
    - kamheat      # load only the drivers you need

mbus:
  id: my_heat_meter
  uart_id: mbus_uart
  driver: kamheat                   # wmbusmeters driver name
  secondary_address: 0x3355079600112233  # optional: filter by device secondary address
  update_interval: 60s             # poll interval (default: 60s)
  on_telegram:                     # optional: trigger on every received telegram
    then:
      - logger.log: "M-Bus telegram received"

sensor:
  - platform: mbus
    mbus_id: my_heat_meter
    field: total_heating_kwh        # wmbusmeters field name
    name: "Wärmezähler Energie"
    device_class: energy
    state_class: total_increasing
    unit_of_measurement: kWh
    accuracy_decimals: 3

  - platform: mbus
    mbus_id: my_heat_meter
    field: current_power_kw
    name: "Wärmezähler Leistung"
    device_class: power
    unit_of_measurement: kW
    accuracy_decimals: 3

text_sensor:
  - platform: mbus
    mbus_id: my_heat_meter
    field: timestamp
    name: "Wärmezähler Zeitstempel"
```

### Available fields

Field names are defined by the wmbusmeters driver for the specific meter type. Use the driver's documentation or enable debug logging to see all available fields from a telegram. Common fields:

| Field | Unit | Description |
|---|---|---|
| `total_heating_kwh` | kWh | Total heat energy |
| `current_power_kw` | kW | Current power |
| `flow_temperature_c` | °C | Flow temperature |
| `return_temperature_c` | °C | Return temperature |
| `volume_m3` | m³ | Total volume |
| `timestamp` | — | Meter timestamp (text) |

### Supported drivers

All wmbusmeters drivers included in `wmbus_common` work for M-Bus as well. Declare only the drivers you need in `wmbus_common:` to reduce firmware size. Notable drivers for wired M-Bus use:

- `kamheat` — Kamstrup heat meters (Multical series)
- `kamwater` — Kamstrup water meters (with compact frame D436 fix, see above)
- `hydrocalm3` — Hydrocal M3 heat meters
- `ultraheat` — Landis+Gyr Ultraheat
- `sensostar` — EFE Sensostar heat meters

---

## wmbus_common — kamwater driver

Added `driver_kamwater.cpp` from wmbusmeters upstream with an applied fix for compact frame type D436 (frame parsing regression introduced in wmbusmeters 1.18). The fix is applied directly in `wmbus.cpp` (`findFormatBytesFromKnownMeterSignatures()`).

To use the kamwater driver, declare it in `wmbus_common`:

```yaml
wmbus_common:
  drivers:
    - kamwater
```

> **Note:** Unlike in wmbusmeters, `kamwater` does not register the aliases `multical21` / `flowiq2200` here, because the upstream drivers `multical21` and `flowiq2200` still exist under these names. Use `type: kamwater` explicitly.

---

## wmbus_radio / wmbus_meter (upstream)

The following components are inherited from [SzczepanLeon/esphome-components](https://github.com/SzczepanLeon/esphome-components) and documented in full detail there.

### Usage example

```yaml
external_components:
  - source: github://YOUR_FORK/esphome-components@main

wmbus_radio:
  radio_type: CC1101   # or SX1276, SX1262
  cs_pin: GPIO4
  irq_pin: GPIO3

wmbus_meter:
  - id: heat_meter
    meter_id: 12321
    type: hydrocalm3
    on_telegram:
      then:
        - wmbus_meter.send_telegram_with_mqtt:
            topic: wmbus/telegram

sensor:
  - platform: wmbus_meter
    parent_id: heat_meter
    field: total_heating_kwh
    name: "Wärme"
    device_class: energy
    state_class: total_increasing
```

### Radio configuration

#### CC1101

```yaml
spi:
  clk_pin: GPIO5
  mosi_pin: GPIO6
  miso_pin: GPIO7

wmbus_radio:
  radio_type: CC1101
  cs_pin: GPIO4
  irq_pin: GPIO3
  frequency: 868.95MHz   # optional, 300–928 MHz, default: 868.95 MHz
```

Tested on ESP32-C3 Super Mini + CC1101 v2.0 (E07-M1101D-SMA).

#### SX1276

Configure SPI as usual in ESPHome, then specify `reset_pin` and `irq_pin` (DIO1). Interrupts trigger on non-empty FIFO.

#### SX1262

```yaml
wmbus_radio:
  radio_type: SX1262
  cs_pin: GPIO23
  reset_pin: GPIO4
  irq_pin: GPIO7
  busy_pin: GPIO19      # optional but recommended
  rx_gain: BOOSTED      # BOOSTED (default) or POWER_SAVING
  rf_switch: false      # true if DIO2 controls RF switch
  has_tcxo: true        # false if board has no external TCXO on DIO3
```

Long T1 frames (>255 bytes) are streamed from the FIFO (AN1200.53).

Tested on M5Stack Stamp C6LoRa (ESP32-C6).

### Combined example — LilyGo T-Connect Pro V1.1 (SX1262 + wired M-Bus)

See [`LilyGo_TConnect_Pro_wmbus_mbus.yaml`](LilyGo_TConnect_Pro_wmbus_mbus.yaml) for a complete working configuration combining:

- **SX1262** wM-Bus radio (Kamstrup water meter, T1/C1 mode)
- **Wired M-Bus** via RS232 UART (Sensostar heat meter)
- T-Connect Pro V1.1 pin mapping (SPI: GPIO12/11/13, CS: GPIO14, RST: GPIO42, BUSY: GPIO45, M-Bus: GPIO4/GPIO5)

### Updating wmbusmeters

```bash
git subtree pull --prefix components/wmbus_common https://github.com/wmbusmeters/wmbusmeters.git <REF> --squash
```
