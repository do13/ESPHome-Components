#include "uvr16x2_can.h"
#include "esphome/components/canbus/canbus.h"
#include "esphome/core/automation.h"

namespace esphome {
namespace uvr16x2_can {

// Minimal action wrapper for CAN frame callbacks (ESPHome 2026 API).
// play() must exactly match the pure-virtual signature: const Ts&...
using CANArgs = Action<std::vector<uint8_t>, uint32_t, bool>;
using CANFunc = std::function<void(const std::vector<uint8_t>&, const uint32_t&, const bool&)>;

class CANCallbackAction : public CANArgs {
 public:
  explicit CANCallbackAction(CANFunc f) : f_(std::move(f)) {}
  void play(const std::vector<uint8_t> &data,
            const uint32_t &id,
            const bool &ext) override { f_(data, id, ext); }
 private:
  CANFunc f_;
};

static Automation<std::vector<uint8_t>, uint32_t, bool> *
make_can_automation(canbus::CanbusTrigger *trigger, CANFunc func) {
  auto *automation = new Automation<std::vector<uint8_t>, uint32_t, bool>(trigger);
  // Explicit base class pointer so the initializer_list type is deduced correctly.
  CANArgs *action = new CANCallbackAction(std::move(func));
  automation->add_actions({action});
  return automation;
}

}  // namespace uvr16x2_can
}  // namespace esphome

namespace esphome {
namespace uvr16x2_can {

static const char *const TAG = "uvr16x2_can";

// ── TA unit code table (official PDF CAN-BUS UVR16x2 V0.1) ───────────────
const char *UVR16x2CANComponent::unit_string(uint8_t c) {
  switch (c) {
    case  0: return "";
    case  1: return "°C";
    case  2: return "W/m²";
    case  3: return "l/h";
    case  4: return "s";
    case  5: return "min";
    case  6: return "l/Imp";
    case  7: return "K";
    case  8: return "%";
    case 10: return "kW";
    case 11: return "kWh";
    case 12: return "MWh";
    case 13: return "V";
    case 14: return "mA";
    case 15: return "h";
    case 16: return "d";
    case 17: return "Imp";
    case 18: return "kOhm";
    case 19: return "l";
    case 20: return "km/h";
    case 21: return "Hz";
    case 22: return "l/min";
    case 23: return "bar";
    case 25: return "km";
    case 26: return "m";
    case 27: return "mm";
    case 28: return "m³";
    case 35: return "l/d";
    case 36: return "m/s";
    case 38: return "m³/h";
    case 52: return "g/m³";
    case 54: return "°";
    default: return "";
  }
}

// ── Value scaling by unit code ────────────────────────────────────────────
// Temperature / energy / humidity: ÷10 (0.1 resolution)
// Power kW: ÷100 (0.01 resolution — CMI display shows "0.00 kW")
// Integer units (l, l/h, l/min, …): ÷1
float UVR16x2CANComponent::decode_value(uint8_t c, int16_t raw) {
  switch (c) {
    case  1: // °C
    case  7: // K
    case  8: // %
    case 11: // kWh
    case 12: // MWh
    case 46: // °C (RAS room controller unit)
      return raw / 10.0f;

    case 10: // kW
      return raw / 100.0f;

    case  2: // W/m² — ÷10 per TA field observation
      return raw / 10.0f;

    case  3: // l/h
    case 17: // Imp
    case 19: // l
    case 20: // km/h
    case 21: // Hz
    case 22: // l/min
    case 23: // bar
    case 35: // l/d
    case 38: // m³/h
      return static_cast<float>(raw);

    default:
      return static_cast<float>(raw);
  }
}

// ── setup(): register CAN frame listeners ────────────────────────────────
void UVR16x2CANComponent::setup() {
  // COB-IDs 0x000–0x1FF: analog channel data (MPDO broadcasts on 0x1C0+NID)
  auto *t_analog = new canbus::CanbusTrigger(canbus_, 0x000, 0x600, false);
  make_can_automation(t_analog, [this](const std::vector<uint8_t> &d, uint32_t, bool) {
    this->on_analog_frame(d);
  });
  canbus_->add_trigger(t_analog);

  // 0x180+NID: digital outputs
  auto *t_dig = new canbus::CanbusTrigger(canbus_, 0x180u + node_id_, 0x7FFu, false);
  make_can_automation(t_dig, [this](const std::vector<uint8_t> &d, uint32_t, bool) {
    this->on_digital_frame(d);
  });
  canbus_->add_trigger(t_dig);

  // 0x700+NID: UVR16x2 heartbeat
  auto *t_node = new canbus::CanbusTrigger(canbus_, 0x700u + node_id_, 0x7FFu, false);
  make_can_automation(t_node, [this](const std::vector<uint8_t> &d, uint32_t id, bool) {
    this->on_heartbeat_frame(id, d);
  });
  canbus_->add_trigger(t_node);

  // 0x700+CMI_NID: CMI heartbeat
  auto *t_cmi = new canbus::CanbusTrigger(canbus_, 0x700u + cmi_id_, 0x7FFu, false);
  make_can_automation(t_cmi, [this](const std::vector<uint8_t> &d, uint32_t id, bool) {
    this->on_heartbeat_frame(id, d);
  });
  canbus_->add_trigger(t_cmi);

  // Raw frame logger — enable with debug: true + logger level DEBUG
  if (debug_) {
    auto *t_all = new canbus::CanbusTrigger(canbus_, 0x000, 0x000, false);
    make_can_automation(t_all,
        [](const std::vector<uint8_t> &d, const uint32_t &id, const bool &) {
          std::string h; char b[3];
          for (uint8_t c : d) { snprintf(b, 3, "%02X", c); h += b; }
          ESP_LOGD("uvr16x2_can.raw", "ID=0x%03X LEN=%d DATA=%s",
                   id, (int)d.size(), h.c_str());
        });
    canbus_->add_trigger(t_all);
    ESP_LOGCONFIG(TAG, "  Debug logging: ENABLED (set logger level DEBUG)");
  }

  // ── SDO sniffer — decode all SDO traffic for reverse engineering ──────
  // SSDO1: 0x600+NID req / 0x580+NID rsp  (our own reads, NID = UVR16x2)
  // SSDO2: 0x640+NID req / 0x5C0+NID rsp  (CMI uses SSDO2 with its own NID)
  if (sdo_sniff_) {
    auto sdo_parse_req = [this](const std::vector<uint8_t> &d, uint32_t cobid) {
      if (d.size() < 4) return;
      uint8_t  cs  = d[0] & 0xE0u;
      uint16_t idx = static_cast<uint16_t>(d[1]) | (static_cast<uint16_t>(d[2]) << 8);
      uint8_t  sub = d[3];
      if      (cs == 0x40u) ESP_LOGI("sdo_sniff", "READ  →UVR [0x%03lX] idx=0x%04X sub=%d", cobid, idx, sub);
      else if (cs == 0x20u || cs == 0x00u) {
        int32_t v = static_cast<int32_t>(d[4]) | (static_cast<int32_t>(d[5])<<8)
                  | (static_cast<int32_t>(d[6])<<16) | (static_cast<int32_t>(d[7])<<24);
        ESP_LOGI("sdo_sniff", "WRITE →UVR [0x%03lX] idx=0x%04X sub=%d val=%ld", cobid, idx, sub, (long)v);
      }
    };
    auto sdo_parse_rsp = [this](const std::vector<uint8_t> &d, uint32_t cobid) {
      if (d.size() < 4) return;
      uint16_t idx = static_cast<uint16_t>(d[1]) | (static_cast<uint16_t>(d[2]) << 8);
      uint8_t  sub = d[3];
      if (d[0] & 0x02u) {  // expedited
        uint8_t  n   = (d[0] & 0x0Cu) >> 2;
        uint32_t raw = static_cast<uint32_t>(d[4]) | (static_cast<uint32_t>(d[5])<<8)
                     | (static_cast<uint32_t>(d[6])<<16) | (static_cast<uint32_t>(d[7])<<24);
        if (n > 0) raw &= (1u << ((4u - n) * 8u)) - 1u;
        ESP_LOGI("sdo_sniff", "RESP  ←UVR [0x%03lX] idx=0x%04X sub=%d = %ld [/10=%.1f]",
                 cobid, idx, sub, static_cast<long>(static_cast<int32_t>(raw)),
                 static_cast<float>(static_cast<int16_t>(raw)) / 10.0f);
      } else {
        ESP_LOGI("sdo_sniff", "RESP  ←UVR [0x%03lX] idx=0x%04X sub=%d segmented DATA=%02X%02X%02X%02X",
                 cobid, idx, sub, d[4], d[5], d[6], d[7]);
      }
    };

    uint32_t ssdo1_req = 0x600u + node_id_;
    auto *t1q = new canbus::CanbusTrigger(canbus_, ssdo1_req, 0x7FFu, false);
    make_can_automation(t1q, [this, ssdo1_req, sdo_parse_req](const std::vector<uint8_t> &d, const uint32_t &, const bool &) {
      sdo_parse_req(d, ssdo1_req);
    });
    canbus_->add_trigger(t1q);

    uint32_t ssdo1_rsp = 0x580u + node_id_;
    auto *t1r = new canbus::CanbusTrigger(canbus_, ssdo1_rsp, 0x7FFu, false);
    make_can_automation(t1r, [this, ssdo1_rsp, sdo_parse_rsp](const std::vector<uint8_t> &d, const uint32_t &, const bool &) {
      sdo_parse_rsp(d, ssdo1_rsp);
    });
    canbus_->add_trigger(t1r);

    // SSDO2 server-side (0x640+NID / 0x5C0+NID)
    uint32_t ssdo2_req = 0x640u + node_id_;
    auto *t2q = new canbus::CanbusTrigger(canbus_, ssdo2_req, 0x7FFu, false);
    make_can_automation(t2q, [this, ssdo2_req, sdo_parse_req](const std::vector<uint8_t> &d, const uint32_t &, const bool &) {
      sdo_parse_req(d, ssdo2_req);
    });
    canbus_->add_trigger(t2q);

    uint32_t ssdo2_rsp = 0x5C0u + node_id_;
    auto *t2r = new canbus::CanbusTrigger(canbus_, ssdo2_rsp, 0x7FFu, false);
    make_can_automation(t2r, [this, ssdo2_rsp, sdo_parse_rsp](const std::vector<uint8_t> &d, const uint32_t &, const bool &) {
      sdo_parse_rsp(d, ssdo2_rsp);
    });
    canbus_->add_trigger(t2r);

    // CMI as SDO client (0x640+CMI_NID / 0x5C0+CMI_NID — observed: 0x678/0x5F8 for NID=56)
    uint32_t ssdo_cmi_req = 0x640u + cmi_id_;
    auto *t3q = new canbus::CanbusTrigger(canbus_, ssdo_cmi_req, 0x7FFu, false);
    make_can_automation(t3q, [this, ssdo_cmi_req, sdo_parse_req](const std::vector<uint8_t> &d, const uint32_t &, const bool &) {
      sdo_parse_req(d, ssdo_cmi_req);
    });
    canbus_->add_trigger(t3q);

    uint32_t ssdo_cmi_rsp = 0x5C0u + cmi_id_;
    auto *t3r = new canbus::CanbusTrigger(canbus_, ssdo_cmi_rsp, 0x7FFu, false);
    make_can_automation(t3r, [this, ssdo_cmi_rsp, sdo_parse_rsp](const std::vector<uint8_t> &d, const uint32_t &, const bool &) {
      sdo_parse_rsp(d, ssdo_cmi_rsp);
    });
    canbus_->add_trigger(t3r);

    ESP_LOGCONFIG(TAG, "  SDO sniff: SSDO1 (0x%03X/0x%03X) SSDO2srv (0x%03X/0x%03X) SSDO2cmi (0x%03X/0x%03X)",
                  ssdo1_req, ssdo1_rsp, ssdo2_req, ssdo2_rsp, ssdo_cmi_req, ssdo_cmi_rsp);
  }

  // SSDO1 response listener — shared by periodic SDO reads and discovery
  bool need_ssdo1 = (!sdo_targets_.empty() && sdo_poll_ms_ > 0)
                  || has_discovery_sensor();
  if (need_ssdo1) {
    auto *t_sdo1 = new canbus::CanbusTrigger(canbus_, 0x580u + node_id_, 0x7FFu, false);
    make_can_automation(t_sdo1,
        [this](const std::vector<uint8_t> &d, const uint32_t &, const bool &) {
          if (disc_state_ != DiscState::DONE && disc_state_ != DiscState::IDLE)
            this->on_discovery_response(d);
          else
            this->on_sdo_response(d);
        });
    canbus_->add_trigger(t_sdo1);
  }

  // Discovery is button-triggered only — queue is built in restart_discovery()
  if (has_discovery_sensor()) {
    ESP_LOGCONFIG(TAG, "  Discovery: sensors OK, press button to scan");
    if (disc_inputs_sensor_)  disc_inputs_sensor_->publish_state("ready");
    if (disc_dl_sensor_)      disc_dl_sensor_->publish_state("ready");
    if (disc_outputs_sensor_) disc_outputs_sensor_->publish_state("ready");
  }

  ESP_LOGCONFIG(TAG, "UVR16x2 CAN ready (node=%d, cmi=%d)", node_id_, cmi_id_);
}

// ── update() — called every update_interval (default 10 s) ───────────────
void UVR16x2CANComponent::update() {
  uint32_t now = millis();

  if (node1_connected_sensor_ != nullptr) {
    bool ok = (last_node_hb_ms_ > 0) && (now - last_node_hb_ms_ < node1_timeout_ms_);
    node1_connected_sensor_->publish_state(ok);
  }

  if (cmi_connected_sensor_ != nullptr) {
    bool ok = (last_cmi_hb_ms_ > 0) && (now - last_cmi_hb_ms_ < cmi_timeout_ms_);
    cmi_connected_sensor_->publish_state(ok);
  }

  if (data_age_sensor_ != nullptr) {
    float age = (last_ch_update_ms_ > 0)
        ? static_cast<float>(now - last_ch_update_ms_) / 1000.0f
        : -1.0f;
    data_age_sensor_->publish_state(age);
  }

  // Periodic MPDO keepalive — re-requests data in case the UVR16x2 rebooted silently
  if (data_requested_ && mpdo_interval_ms_ > 0 &&
      last_mpdo_ms_ > 0 && (now - last_mpdo_ms_) >= mpdo_interval_ms_) {
    ESP_LOGD(TAG, "Periodic MPDO refresh");
    request_data_();
  }
}

// ── ASCII-only unit labels for discovery JSON ─────────────────────────────
// unit_string() returns UTF-8 (°C = 3 bytes, W/m² = 5 bytes). Split across
// three sensors each JSON still fits the ESPHome native API ~255-byte limit,
// but ASCII keeps it compact and avoids any encoding edge cases.
static const char *disc_unit_str(uint8_t c) {
  switch (c) {
    case  1: return "C";
    case  2: return "W/m2";
    case  3: return "l/h";
    case  4: return "s";
    case  5: return "min";
    case  6: return "l/Imp";
    case  7: return "K";
    case  8: return "%";
    case 10: return "kW";
    case 11: return "kWh";
    case 12: return "MWh";
    case 13: return "V";
    case 14: return "mA";
    case 15: return "h";
    case 16: return "d";
    case 17: return "Imp";
    case 18: return "kOhm";
    case 19: return "l";
    case 20: return "km/h";
    case 21: return "Hz";
    case 22: return "l/min";
    case 23: return "bar";
    case 35: return "l/d";
    case 36: return "m/s";
    case 38: return "m3/h";
    case 52: return "g/m3";
    case 54: return "deg";
    default: return "";
  }
}

// Append one "key":"value" pair to a flat JSON map string.
static void disc_json_append(std::string &json, const char *entry) {
  if (json.empty()) { json = "{"; json += entry; json += "}"; }
  else              { json.back() = ','; json += entry; json += "}"; }
}

// Publish all three discovery JSON strings and log each length.
void UVR16x2CANComponent::publish_discovery_results_() {
  auto pub = [](text_sensor::TextSensor *s, std::string &json, const char *label) {
    if (s == nullptr) return;
    if (json.empty()) json = "{}";
    ESP_LOGI("uvr16x2_can", "Discovery %s: len=%d %s", label, (int)json.size(), json.c_str());
    s->publish_state(json);
  };
  pub(disc_inputs_sensor_,  disc_inputs_json_,  "inputs");
  pub(disc_dl_sensor_,      disc_dl_json_,      "dl_bus");
  pub(disc_outputs_sensor_, disc_outputs_json_, "outputs");
}

// ── Discovery: SDO scan → three flat JSON maps ────────────────────────────
// inputs:  {"1":"49.1C","2":"49.1C",...}   (idx 0x2050)
// dl_bus:  {"1":"24.9C",...}               (idx 0x2150)
// outputs: {"1":"EIN","2":"AUS",...}       (idx 0x20D0)
void UVR16x2CANComponent::on_discovery_response(const std::vector<uint8_t> &data) {
  if (data.size() < 4 || disc_pos_ >= disc_queue_.size()) return;
  uint8_t cmd = data[0];

  if (disc_state_ == DiscState::AWAIT_INIT) {
    // Drop stale responses from a previous periodic SDO request
    uint16_t resp_idx = static_cast<uint16_t>(data[1]) | (static_cast<uint16_t>(data[2]) << 8);
    uint8_t  resp_sub = data[3];
    auto &t = disc_queue_[disc_pos_];
    if (resp_idx != t.index || resp_sub != t.subindex) return;

    if (cmd == 0x41) {  // non-expedited upload initiate → request segment
      std::vector<uint8_t> req(8, 0); req[0] = 0x60;
      canbus_->send_data(0x600u + node_id_, false, false, req);
      disc_state_ = DiscState::AWAIT_SEG;
      disc_last_ms_ = millis();
    } else {  // abort or unexpected — skip slot
      disc_pos_++;
      disc_state_ = DiscState::IDLE;
      if (disc_pos_ >= disc_queue_.size()) {
        disc_state_ = DiscState::DONE;
        publish_discovery_results_();
      }
    }
  } else if (disc_state_ == DiscState::AWAIT_SEG) {
    if ((cmd & 0xE0) == 0x00 && data.size() >= 5) {
      uint8_t  unit = data[2];
      int16_t  raw  = static_cast<int16_t>(
          static_cast<uint16_t>(data[3]) | (static_cast<uint16_t>(data[4]) << 8));
      auto &t = disc_queue_[disc_pos_];

      // Skip slots with no sensor connected (both unit and value are zero)
      if (unit != 0x00 || raw != 0) {
        uint8_t num = t.subindex + 1;
        float val = decode_value(unit, raw);
        bool is_dig = (t.index == 0x20D0) &&
                      (unit == 0x2B || unit == 0x2C || unit == 0x2D || unit == 0x30);
        char num_str[4];
        snprintf(num_str, sizeof(num_str), "%d", num);
        char entry[48];
        if (is_dig)
          snprintf(entry, sizeof(entry), "\"%s\":\"%s\"", num_str, raw ? "EIN" : "AUS");
        else
          snprintf(entry, sizeof(entry), "\"%s\":\"%.1f%s\"", num_str, val, disc_unit_str(unit));

        std::string *json = (t.index == 0x2050) ? &disc_inputs_json_
                          : (t.index == 0x2150) ? &disc_dl_json_
                          :                       &disc_outputs_json_;
        disc_json_append(*json, entry);
        ESP_LOGI(TAG, "Disc [0x%04X/%d] unit=0x%02X raw=%d → %s",
                 t.index, num, unit, raw, entry);
      }
    }
    disc_pos_++;
    disc_state_ = DiscState::IDLE;

    if (disc_pos_ >= disc_queue_.size()) {
      disc_state_ = DiscState::DONE;
      publish_discovery_results_();
    }
  }
}

void UVR16x2CANComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "UVR16x2 CAN:");
  ESP_LOGCONFIG(TAG, "  Node ID: %d  (HB 0x%03X, Digital 0x%03X)",
                node_id_, 0x700 + node_id_, 0x180 + node_id_);
  ESP_LOGCONFIG(TAG, "  CMI ID : %d  (HB 0x%03X)", cmi_id_, 0x700 + cmi_id_);
  for (int i = 1; i <= 32; i++) {
    if (channels_[i]) {
      ESP_LOGCONFIG(TAG, "  Analog  %2d: %s", i, channels_[i]->get_name().c_str());
    }
  }
  for (int i = 1; i <= 32; i++) {
    if (digital_[i]) {
      ESP_LOGCONFIG(TAG, "  Digital %2d: %s", i, digital_[i]->get_name().c_str());
    }
  }
}

// ── SDO periodic read state machine ──────────────────────────────────────
// Uses SSDO1 (0x600+node_id / 0x580+node_id) independent of the CMI.
// Confirmed object indices:
//   0x2050 sub=N → physical input N+1   (6-byte segmented: [0x50][unit][val_lo][val_hi][0][0])
//   0x2150 sub=N → DL-Bus sensor N+1    (same format)
//   0x20D0 sub=N → output N+1 state     (digital switch state only — not analog %)
void UVR16x2CANComponent::on_sdo_response(const std::vector<uint8_t> &data) {
  if (data.size() < 4 || sdo_targets_.empty()) return;
  uint8_t cmd = data[0];

  if (sdo_state_ == SdoState::AWAIT_INIT) {
    if (cmd == 0x41) {
      // Non-expedited upload initiate → request segment
      std::vector<uint8_t> req(8, 0);
      req[0] = 0x60;
      canbus_->send_data(0x600u + node_id_, false, false, req);
      sdo_state_ = SdoState::AWAIT_SEG;
      sdo_last_ms_ = millis();
    } else if ((cmd & 0xE2) == 0x42) {
      // Expedited response — not expected for 6-byte records, skip
      sdo_pos_++;
      sdo_state_ = SdoState::IDLE;
    } else if (cmd == 0x80) {
      ESP_LOGW("uvr16x2_can.sdo", "Abort idx=0x%04X sub=%d err=%02X%02X%02X%02X",
               sdo_targets_[sdo_pos_].index, sdo_targets_[sdo_pos_].subindex,
               data[7], data[6], data[5], data[4]);
      sdo_pos_++;
      sdo_state_ = SdoState::IDLE;
    }
  } else if (sdo_state_ == SdoState::AWAIT_SEG) {
    if ((cmd & 0xE0) == 0x00 && data.size() >= 5) {
      // Segment payload: [0x50][unit][val_lo][val_hi][0x00][0x00]
      uint8_t unit = data[2];
      int16_t raw  = static_cast<int16_t>(
          static_cast<uint16_t>(data[3]) | (static_cast<uint16_t>(data[4]) << 8));
      float val = decode_value(unit, raw);
      auto &t = sdo_targets_[sdo_pos_];
      if (t.sensor) {
        t.sensor->publish_state(val);
        ESP_LOGD("uvr16x2_can.sdo", "idx=0x%04X sub=%d unit=0x%02X(%s) raw=%d → %.1f",
                 t.index, t.subindex, unit, unit_string(unit), raw, val);
      }
    }
    sdo_pos_++;
    sdo_state_ = SdoState::IDLE;
  }
}

void UVR16x2CANComponent::loop() {
  uint32_t now = millis();

  // Discovery state machine — runs only when queue is populated (button-triggered)
  if (disc_state_ != DiscState::DONE && !disc_queue_.empty() && last_node_hb_ms_ > 0) {
    // Timeout: drop a stuck request and advance to next slot
    if (disc_state_ != DiscState::IDLE && (now - disc_last_ms_) > 300) {
      disc_pos_++;
      disc_state_ = DiscState::IDLE;
      if (disc_pos_ >= disc_queue_.size()) {
        disc_state_ = DiscState::DONE;
        ESP_LOGI(TAG, "Discovery done (timeout)");
        publish_discovery_results_();
      }
    }
    if (disc_state_ == DiscState::IDLE && disc_pos_ < disc_queue_.size()) {
      sdo_state_ = SdoState::IDLE;  // cancel any in-flight periodic SDO
      auto &t = disc_queue_[disc_pos_];
      std::vector<uint8_t> req = {
          0x40,
          static_cast<uint8_t>(t.index & 0xFF),
          static_cast<uint8_t>(t.index >> 8),
          t.subindex, 0, 0, 0, 0
      };
      canbus_->send_data(0x600u + node_id_, false, false, req);
      disc_state_ = DiscState::AWAIT_INIT;
      disc_last_ms_ = now;
    }
    return;  // defer periodic SDO while discovery is running
  }

  // Brief grace period before the first SDO poll after discovery completes
  if (disc_state_ == DiscState::DONE && sdo_next_start_ms_ < now && sdo_next_start_ms_ < 60000) {
    sdo_next_start_ms_ = now + 2000;
  }

  // ── Periodic SDO reads ────────────────────────────────────────────────
  if (sdo_targets_.empty() || sdo_poll_ms_ == 0) return;

  // Skip stuck request after 500 ms
  if (sdo_state_ != SdoState::IDLE && (now - sdo_last_ms_) > 500) {
    ESP_LOGW("uvr16x2_can.sdo", "Timeout idx=0x%04X sub=%d",
             sdo_targets_[sdo_pos_].index, sdo_targets_[sdo_pos_].subindex);
    sdo_pos_++;
    sdo_state_ = SdoState::IDLE;
  }
  if (sdo_state_ != SdoState::IDLE) return;

  if (sdo_pos_ >= sdo_targets_.size()) {
    sdo_pos_ = 0;
    sdo_next_start_ms_ = now + sdo_poll_ms_;
    return;
  }

  if (now < sdo_next_start_ms_) return;

  auto &t = sdo_targets_[sdo_pos_];
  std::vector<uint8_t> req = {
      0x40,
      static_cast<uint8_t>(t.index & 0xFF),
      static_cast<uint8_t>(t.index >> 8),
      t.subindex, 0, 0, 0, 0
  };
  canbus_->send_data(0x600u + node_id_, false, false, req);
  sdo_state_ = SdoState::AWAIT_INIT;
  sdo_last_ms_ = now;
}

// ── Analog channel frame: [0x02][ch_0idx][unit][0x00][lo][hi][0x00][0x00] ─
void UVR16x2CANComponent::on_analog_frame(const std::vector<uint8_t> &data) {
  if (data.size() != 8 || data[0] != 0x02)
    return;

  uint8_t  ch   = data[1] + 1;
  uint8_t  unit = data[2];
  int16_t  raw  = static_cast<int16_t>(
      static_cast<uint16_t>(data[4]) | (static_cast<uint16_t>(data[5]) << 8));
  float    val  = decode_value(unit, raw);
  uint32_t now  = millis();

  channel_updates_++;
  last_ch_update_ms_ = now;
  if (channel_updates_sensor_ != nullptr)
    channel_updates_sensor_->publish_state(static_cast<float>(channel_updates_));

  if (ch >= 1 && ch <= 32 && channels_[ch] != nullptr) {
    bool publish = true;
    if (channel_delta_ > 0.0f && channel_ever_pub_[ch]) {
      bool delta_ok = fabsf(val - channel_last_val_[ch]) >= channel_delta_;
      bool hb_ok    = channel_heartbeat_ms_ > 0 &&
                      (now - channel_last_pub_ms_[ch]) >= channel_heartbeat_ms_;
      publish = delta_ok || hb_ok;
    }
    if (publish) {
      channels_[ch]->publish_state(val);
      channel_last_val_[ch]    = val;
      channel_last_pub_ms_[ch] = now;
      channel_ever_pub_[ch]    = true;
      ESP_LOGV(TAG, "Analog ch%02d unit=0x%02X(%s) raw=%d → %.2f",
               ch, unit, unit_string(unit), raw, val);
    }
  }
}

// ── Digital output frame: 0x180+NID, bit (n-1) = output n ────────────────
void UVR16x2CANComponent::on_digital_frame(const std::vector<uint8_t> &data) {
  if (data.size() < 4) return;

  for (int ch = 1; ch <= 32; ch++) {
    if (digital_[ch] == nullptr) continue;
    uint8_t byte_idx = (ch - 1) / 8;
    uint8_t bit_idx  = (ch - 1) % 8;
    bool    state    = (data[byte_idx] >> bit_idx) & 0x01;
    digital_[ch]->publish_state(state);
  }
  ESP_LOGD(TAG, "Digital 0x%02X 0x%02X 0x%02X 0x%02X",
           data[0], data[1], data[2], data[3]);
}

// ── NMT heartbeat ─────────────────────────────────────────────────────────
// On first Operational heartbeat (state=0x05) from the UVR16x2, send the
// MPDO request — this triggers it to broadcast channel data on 0x1C0+NID.
void UVR16x2CANComponent::on_heartbeat_frame(uint32_t can_id,
                                              const std::vector<uint8_t> &data) {
  bool is_node = (can_id == 0x700u + node_id_);
  if (is_node) {
    node_frames_++;
    last_node_hb_ms_ = millis();
    if (node_frames_sensor_ != nullptr)
      node_frames_sensor_->publish_state(static_cast<float>(node_frames_));
    if (!data_requested_ && data.size() == 1 && data[0] == 0x05) {
      request_data_();
      data_requested_ = true;
    }
    if (data.size() == 8 && last_node_frame_sensor_ != nullptr) {
      std::string h; char b[3];
      for (uint8_t c : data) { snprintf(b, 3, "%02X", c); h += b; }
      last_node_frame_sensor_->publish_state(h);
    }
  } else {
    last_cmi_hb_ms_ = millis();
  }
  if (data.size() == 1) {
    ESP_LOGD(TAG, "Heartbeat 0x%03lX state=0x%02X (node=%lu)",
             can_id, data[0], static_cast<unsigned long>(node_frames_));
  }
}

// ── MPDO request ──────────────────────────────────────────────────────────
// COB-ID 0x480+NID, index 0x4E01 sub 1 data 0x01.
// Triggers the UVR16x2 to broadcast its network variables on 0x1C0+NID.
void UVR16x2CANComponent::request_data_() {
  std::vector<uint8_t> msg = {
      static_cast<uint8_t>(0x80u | node_id_),  // MPDO target address
      0x01, 0x4E,                               // index 0x4E01 (LE)
      0x01,                                     // subindex 1
      0x01,                                     // data: enable
      0x00, 0x00, 0x00
  };
  canbus_->send_data(0x480u + node_id_, false, false, msg);
  last_mpdo_ms_ = millis();
  ESP_LOGD(TAG, "MPDO request sent → node %d (COB-ID 0x%03X)", node_id_, 0x480 + node_id_);
}

}  // namespace uvr16x2_can
}  // namespace esphome
