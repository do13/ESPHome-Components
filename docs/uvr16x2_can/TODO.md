# UVR16x2 CAN Component — TODO / Roadmap

---

## Done ✅

- CAN network variable channels via MPDO (21 channels, all unit codes, auto-scaling)
- Physical inputs via SDO (`idx=0x2050`)
- DL-Bus sensors via SDO (`idx=0x2150`)
- Output switch state via SDO (`idx=0x20D0`) — digital EIN/AUS only
- Discovery scan → three text sensors (`discovery_inputs`, `discovery_dl_bus`, `discovery_outputs`)
- Diagnostic sensors: `node_frames`, `channel_updates`, `data_age`, `node1_connected`, `cmi_connected`, `last_node_frame`
- Debug logging: raw frame logger (`debug: true`), SDO read logger, SDO traffic sniffer (`sdo_sniff: true`)
- Publish-on-change for CAN channels: `channel_delta` + `channel_heartbeat`

---

## Open / Known Issues

### 1. Analog output actual % value
`idx=0x20D0` returns the relay/switch state (EIN/AUS), not the analog PWM percentage.
The CMI shows e.g. 30 % for output 16 while the component reports `1.0` (EIN).

**Investigation:** Enable `sdo_sniff: true` with CMI active. Look for a response at
`idx=0x5800` with a value of ~300 (= 30 % × 10). The correct sub-index for each
output is unknown. CMI sniff showed `0x5800 sub=32 = 11 [/10=1.1]` — sub-index
mapping needs verification.

**Candidates:** `0x5800`, `0x5850`, `0x5858`

**Fix plan:** Once the index is confirmed, add a second SDO read path for outputs
alongside `0x20D0`. Possibly a new YAML key `output_percent: true` to opt in.

### 2. kW scaling unverified
`decode_value` uses ÷100 for unit code 10 (kW) based on CMI display showing "0.00 kW".
Solar power was 0 during all test captures. **Verify with a non-zero solar reading.**

---

## Improvements

### 3. Reset `data_requested_` on UVR16x2 reboot
**Problem:** If the UVR16x2 reboots, the NMT sequence replays (`0x00 → 0x7F → 0x05`).
The component only re-sends the MPDO on the first `0x05` heartbeat when
`data_requested_ == false`. After an initial boot this flag is never cleared, so
silent reboots depend on the periodic MPDO interval to recover.

**Fix:** Reset `data_requested_ = false` when a Pre-Operational (`0x7F`) or
Init (`0x00`) NMT state is received from the UVR16x2.

### 4. Publish-on-change for SDO sensors
`channel_delta` / `channel_heartbeat` apply to CAN channels only.
For SDO sensors (physical inputs, DL-Bus, outputs), use ESPHome's built-in filters:

```yaml
physical_inputs:
  - input: 1
    name: "UVR T.Kollektor"
    device_class: temperature
    filters:
      - delta: 0.1
      - heartbeat: 600s
```

No component changes needed — ESPHome applies filter chains automatically after
`publish_state`.

### 5. SDO write / `number` entity
Allow setting UVR16x2 outputs or setpoints from Home Assistant.
Requires reverse-engineering the correct write index (probably `0x20D0` with a
write command byte `0x23`/`0x2B`). Would expose a `number` entity per output.
Complex — needs careful testing to avoid interfering with the UVR16x2 program.

### 6. Multi-node support
Currently hardcoded for a single node (`node_id: 1`). Supporting multiple UVR16x2
devices on the same bus would require parameterising all COB-IDs and SDO state
machines. Low priority unless the hardware setup changes.

---

## GitHub Publishing

ESPHome external components are distributed directly via GitHub using ESPHome's own
`external_components:` mechanism — no HACS involved.

`uvr16x2_can` lives in a **fork** of
[SzczepanLeon/esphome-components](https://github.com/SzczepanLeon/esphome-components)
at [github.com/do13/ESPHome-Components](https://github.com/do13/ESPHome-Components).
A single version tag covers all components in the fork — there is no per-component versioning.

### Repository structure

```
ESPHome-Components/          ← fork of SzczepanLeon/esphome-components
  components/
    uvr16x2_can/             ← this component
    ...
  docs/
    uvr16x2_can/
      PROTOCOL.md
      TODO.md                ← this file
  README.md
```

### Usage

```yaml
external_components:
  - source: github://do13/ESPHome-Components@main
    components: [uvr16x2_can]
```

For a pinned release, replace `@main` with a version tag (e.g. `@v1.0`):

```yaml
external_components:
  - source: github://do13/ESPHome-Components@v1.0
    components: [uvr16x2_can]
```

ESPHome fetches the component directly from GitHub at compile time — no other tooling needed.

### Checklist before first release tag

| Step | Notes |
|---|---|
| Resolve open question #1 (analog output %) | Core functionality gap |
| Verify kW scaling | One sunny day with non-zero solar |
| Test with ESPHome 2026.5 clean install | Confirm no local ESPHome patches needed |
| Write `CHANGELOG.md` | Document what changed per release |
| Create a git tag (e.g. `v1.0`) | ESPHome accepts tags or branch names |

---

## Won't Fix

| Topic | Reason |
|---|---|
| Standard TPDO broadcasts (`0x201`, `0x281`, …) | Only active on older UVR16x2 firmware; current firmware uses MPDO mechanism exclusively |
