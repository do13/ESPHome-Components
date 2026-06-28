#pragma once

#include <string>
#include "esphome/core/component.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"

namespace esphome {
namespace canbus {
class Canbus;
}
}

namespace esphome {
namespace uvr16x2_can {

struct SdoTarget {
  uint16_t       index;
  uint8_t        subindex;
  sensor::Sensor *sensor{nullptr};
};

enum class SdoState { IDLE, AWAIT_INIT, AWAIT_SEG };

// Discovery scan state machine (boot + button-triggered)
struct DiscTarget { uint16_t index; uint8_t subindex; };
enum class DiscState { IDLE, AWAIT_INIT, AWAIT_SEG, DONE };

class UVR16x2CANComponent : public PollingComponent {
 public:
  void set_canbus(canbus::Canbus *c)     { canbus_  = c; }
  void set_node_id(uint8_t id)           { node_id_ = id; }
  void set_cmi_id(uint8_t id)            { cmi_id_  = id; }
  void set_debug(bool d)                 { debug_    = d; }
  void set_sdo_sniff(bool s)             { sdo_sniff_ = s; }
  void set_cmi_timeout(uint32_t t)       { cmi_timeout_ms_  = t * 1000u; }
  void set_node1_timeout(uint32_t t)     { node1_timeout_ms_ = t * 1000u; }
  void set_mpdo_interval(uint32_t s)     { mpdo_interval_ms_ = s * 1000u; }
  void set_sdo_poll_interval(uint32_t s)  { sdo_poll_ms_ = s * 1000u; }
  void set_channel_delta(float d)         { channel_delta_ = d; }
  void set_channel_heartbeat(uint32_t s)  { channel_heartbeat_ms_ = s * 1000u; }

  // CAN network variable channels (compile-time)
  void register_channel(uint8_t ch, sensor::Sensor *s) {
    if (ch >= 1 && ch <= 32) channels_[ch] = s;
  }
  void register_digital_channel(uint8_t ch, binary_sensor::BinarySensor *s) {
    if (ch >= 1 && ch <= 32) digital_[ch] = s;
  }

  // SDO sensor targets: physical_inputs, dl_bus, outputs (compile-time)
  void add_sdo_target(uint16_t index, uint8_t subindex, sensor::Sensor *s) {
    sdo_targets_.push_back({index, subindex, s});
  }

  // Discovery result text_sensors — split by section to stay under API size limit
  void set_discovery_inputs_sensor(text_sensor::TextSensor *s)  { disc_inputs_sensor_  = s; }
  void set_discovery_dl_sensor(text_sensor::TextSensor *s)      { disc_dl_sensor_      = s; }
  void set_discovery_outputs_sensor(text_sensor::TextSensor *s) { disc_outputs_sensor_ = s; }

  bool has_discovery_sensor() const {
    return disc_inputs_sensor_ != nullptr
        || disc_dl_sensor_     != nullptr
        || disc_outputs_sensor_ != nullptr;
  }

  // Trigger discovery scan (button-only — not called automatically at boot)
  void restart_discovery() {
    if (!has_discovery_sensor()) {
      ESP_LOGE("uvr16x2_can", "Discovery: no result sensor configured!");
      return;
    }
    if (disc_inputs_sensor_)  disc_inputs_sensor_->publish_state("scanning...");
    if (disc_dl_sensor_)      disc_dl_sensor_->publish_state("scanning...");
    if (disc_outputs_sensor_) disc_outputs_sensor_->publish_state("scanning...");
    disc_queue_.clear();
    for (uint8_t i = 0; i < 16; i++) disc_queue_.push_back({0x2050, i});
    for (uint8_t i = 0; i < 4;  i++) disc_queue_.push_back({0x2150, i});
    for (uint8_t i = 0; i < 16; i++) disc_queue_.push_back({0x20D0, i});
    disc_pos_ = 0;
    disc_state_ = DiscState::IDLE;
    disc_inputs_json_.clear();
    disc_dl_json_.clear();
    disc_outputs_json_.clear();
    ESP_LOGI("uvr16x2_can", "Discovery started (%d slots)",
             static_cast<int>(disc_queue_.size()));
  }

  // Diagnostic sensors
  void set_node_frames_sensor(sensor::Sensor *s)               { node_frames_sensor_    = s; }
  void set_channel_updates_sensor(sensor::Sensor *s)           { channel_updates_sensor_= s; }
  void set_data_age_sensor(sensor::Sensor *s)                  { data_age_sensor_       = s; }
  void set_cmi_connected_sensor(binary_sensor::BinarySensor *s){ cmi_connected_sensor_  = s; }
  void set_node1_connected_sensor(binary_sensor::BinarySensor *s){ node1_connected_sensor_= s; }
  void set_last_node_frame_sensor(text_sensor::TextSensor *s)  { last_node_frame_sensor_= s; }

  void setup() override;
  void update() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

 protected:
  void on_analog_frame(const std::vector<uint8_t> &data);
  void on_digital_frame(const std::vector<uint8_t> &data);
  void on_heartbeat_frame(uint32_t can_id, const std::vector<uint8_t> &data);
  void on_sdo_response(const std::vector<uint8_t> &data);
  void on_discovery_response(const std::vector<uint8_t> &data);
  void publish_discovery_results_();
  void request_data_();

  static float       decode_value(uint8_t unit_code, int16_t raw);
  static const char *unit_string(uint8_t unit_code);

  canbus::Canbus *canbus_{nullptr};
  uint8_t  node_id_{1};
  uint8_t  cmi_id_{56};
  bool     debug_{false};
  bool     sdo_sniff_{false};
  bool     data_requested_{false};
  uint32_t cmi_timeout_ms_{30000};
  uint32_t node1_timeout_ms_{30000};
  uint32_t mpdo_interval_ms_{30000};
  uint32_t last_mpdo_ms_{0};

  float    channel_delta_{0.0f};      // min change to publish (0 = always publish)
  uint32_t channel_heartbeat_ms_{0};  // force full publish every N ms (0 = disabled)

  sensor::Sensor              *channels_[33]{};
  binary_sensor::BinarySensor *digital_[33]{};
  float    channel_last_val_[33]{};   // last published value per channel
  uint32_t channel_last_pub_ms_[33]{};// timestamp of last publish per channel
  bool     channel_ever_pub_[33]{};   // false until first publish

  uint32_t node_frames_{0};
  uint32_t channel_updates_{0};
  uint32_t last_cmi_hb_ms_{0};
  uint32_t last_node_hb_ms_{0};
  uint32_t last_ch_update_ms_{0};

  // ── SDO periodic polling (physical_inputs, dl_bus, outputs) ──────────
  std::vector<SdoTarget> sdo_targets_;
  uint16_t   sdo_pos_{0};
  SdoState   sdo_state_{SdoState::IDLE};
  uint32_t   sdo_last_ms_{0};
  uint32_t   sdo_poll_ms_{60000};
  uint32_t   sdo_next_start_ms_{60000};  // start after discovery completes

  // ── Button-triggered discovery scan ──────────────────────────────────
  std::vector<DiscTarget> disc_queue_;
  uint16_t   disc_pos_{0};
  DiscState  disc_state_{DiscState::DONE};  // DONE = not running (button-triggered only)
  uint32_t   disc_last_ms_{0};
  std::string disc_inputs_json_;   // JSON being built during scan — inputs
  std::string disc_dl_json_;       // JSON being built during scan — DL-Bus
  std::string disc_outputs_json_;  // JSON being built during scan — outputs

  text_sensor::TextSensor     *disc_inputs_sensor_{nullptr};
  text_sensor::TextSensor     *disc_dl_sensor_{nullptr};
  text_sensor::TextSensor     *disc_outputs_sensor_{nullptr};

  // Diagnostic sensors
  sensor::Sensor              *node_frames_sensor_{nullptr};
  sensor::Sensor              *channel_updates_sensor_{nullptr};
  sensor::Sensor              *data_age_sensor_{nullptr};
  binary_sensor::BinarySensor *cmi_connected_sensor_{nullptr};
  binary_sensor::BinarySensor *node1_connected_sensor_{nullptr};
  text_sensor::TextSensor     *last_node_frame_sensor_{nullptr};
};

}  // namespace uvr16x2_can
}  // namespace esphome
