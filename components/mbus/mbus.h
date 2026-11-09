#pragma once
// M-Bus master component for ESPHome.
// Protocol state machine from eegerferenc/esphome-mbus-component (MIT).
// Decoding delegated to wmbus_common's Meter/createMeter (wmbusmeters port).
#include "esphome/core/component.h"
#include "esphome/core/automation.h"
#include "esphome/components/uart/uart.h"

// Only a forward declaration here: meters.h pulls in wmbusmeters' util.h, which
// defines function-like macros such as error() and debug(). This header ends up
// in esphome.h/main.cpp, where those macros would break later headers
// (e.g. modbus.h declares a member function error()).
struct Meter;

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace esphome {
namespace mbus {

static const uint8_t mbus_max_retries_ = 3;
static const unsigned char *mbus_reset_frame_ = (const unsigned char *)"\x10\x40\xFD\x3D\x16";
static const size_t mbus_reset_frame_len_ = 5;
static const unsigned char *mbus_request_frame_ = (const unsigned char *)"\x10\x5B\xFD\x58\x16";
static const size_t mbus_request_frame_len_ = 5;
static const unsigned char *mbus_select_frame_raw_ =
    (const unsigned char *)"\x68\x0B\x0B\x68\x73\xFD\x52\x00\x00\x00\x00\x00\x00\x00\x00\x00\x16";
static const size_t mbus_select_frame_len_ = 17;
static const uint8_t mbus_ack_ = 0xE5;
static const uint8_t mbus_long_frame_ = 0x68;

enum MbusState {
  MBUS_STATE_IDLE,
  MBUS_STATE_AWAIT_LOCK,
  MBUS_STATE_BUS_RESET_PRE,
  MBUS_STATE_BUS_RESET,
  MBUS_STATE_BUS_RESET_2,
  MBUS_STATE_AWAIT_SELSCT_SA,
  MBUS_STATE_AWAIT_SELSCT_SA_2,
  MBUS_STATE_AWAIT_HEADER,
  MBUS_STATE_AWAIT_DATA,
  MBUS_STATE_RETRY_WAIT,
  MBUS_STATE_RETRY,
};

class Mbus : public uart::UARTDevice, public PollingComponent {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  void update() override;
  float get_setup_priority() const override;
  void set_secondary_address(uint64_t addr) { this->secondary_address = addr; }

  // Create the wmbus_common meter/driver instance used to decode telegrams.
  void set_meter_params(const std::string &name, const std::string &driver);

  // Called by sensors whenever a telegram has been successfully decoded.
  void add_on_telegram_callback(std::function<void()> &&callback) {
    this->on_telegram_callback_manager_.add(std::move(callback));
  }

  // Field access mirroring wmbus_meter::Meter.
  optional<float> get_numeric_field(const std::string &field_name);
  std::string get_string_field(const std::string &field_name);

  uint64_t secondary_address{0xFFFFFFFFFFFFFFFF};
  uint8_t  telegram[270];
  uint8_t  telegram_count{0};

 protected:
  uint32_t mbus_timeout_short_;
  uint32_t mbus_timeout_long_;
  uint32_t mbus_timer_;
  enum MbusState mbus_state_;
  uint8_t  mbus_retry_count_;
  bool     mbus_update_due_{false};
  uint16_t mbus_telegram_len_;
  uint8_t  mbus_select_frame_[mbus_select_frame_len_];
  uint8_t  mbus_checksum(const uint8_t *data);

  std::shared_ptr<::Meter> meter_;
  CallbackManager<void()> on_telegram_callback_manager_;
};

// Fires whenever a telegram has been successfully decoded — used for
// connectivity/packet-counter diagnostics in YAML via "on_telegram:".
class MbusTelegramTrigger : public Trigger<> {
 public:
  explicit MbusTelegramTrigger(Mbus *parent) {
    parent->add_on_telegram_callback([this]() { this->trigger(); });
  }
};

}  // namespace mbus
}  // namespace esphome
