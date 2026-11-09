// M-Bus master state machine.
// Protocol code from eegerferenc/esphome-mbus-component (MIT).
// Telegram decoding delegated to wmbus_common's Meter/createMeter.
#include "mbus.h"
#include "esphome/components/wmbus_common/meters.h"
#include "esphome/core/application.h"
#include "esphome/core/log.h"

#include <cmath>

namespace esphome {
namespace mbus {

static const char *const TAG = "mbus";

// Shared lock: prevents two instances from sending simultaneously
static bool mbus_uart_locked_;

uint8_t Mbus::mbus_checksum(const uint8_t *data) {
  uint8_t len, ret;
  if (data[0] != 0x68) return 0;
  len = data[1] + 6;
  ret = data[4];
  ret += data[5];
  ret += data[6];
  for (int i = 7; i <= len - 3; i++) ret += data[i];
  return ret;
}

void Mbus::set_meter_params(const std::string &name, const std::string &driver) {
  MeterInfo mi;
  mi.parse(name, driver, "*", "");
  this->meter_ = createMeter(&mi);
}

optional<float> Mbus::get_numeric_field(const std::string &field_name) {
  if (this->meter_ == nullptr) return {};

  std::string vname;
  Unit unit;
  if (!extractUnit(field_name, &vname, &unit)) return {};

  double value = this->meter_->getNumericValue(vname, unit);
  if (std::isnan(value)) return {};

  return (float) value;
}

std::string Mbus::get_string_field(const std::string &field_name) {
  if (this->meter_ == nullptr) return "";

  FieldInfo *fi = this->meter_->findFieldInfo(field_name, Quantity::Text);
  if (fi == nullptr) return "";

  std::string value = this->meter_->getStringValue(fi);
  // getStringValue() returns the literal string "null" for fields without a value yet.
  if (value == "null") return "";

  return value;
}

void Mbus::setup() {
  uint32_t tbit_us;
  mbus_uart_locked_ = false;
  this->mbus_state_ = MBUS_STATE_IDLE;
  this->mbus_update_due_ = false;

  tbit_us = 1000000 / this->parent_->get_baud_rate();
  this->mbus_timeout_short_ = ((330 + 11) * tbit_us) / 1000 + 150;
  this->mbus_timeout_long_  = ((330 + 11 + 11 * 512) * tbit_us) / 1000 + 150;

  for (int i = 0; i <= (int)mbus_select_frame_len_ - 1; i++)
    this->mbus_select_frame_[i] = mbus_select_frame_raw_[i];
  this->mbus_select_frame_[7]  = (uint8_t)(this->secondary_address >> (4 * 8));
  this->mbus_select_frame_[8]  = (uint8_t)(this->secondary_address >> (5 * 8));
  this->mbus_select_frame_[9]  = (uint8_t)(this->secondary_address >> (6 * 8));
  this->mbus_select_frame_[10] = (uint8_t)(this->secondary_address >> (7 * 8));
  this->mbus_select_frame_[11] = (uint8_t)(this->secondary_address >> (3 * 8));
  this->mbus_select_frame_[12] = (uint8_t)(this->secondary_address >> (2 * 8));
  this->mbus_select_frame_[13] = (uint8_t)(this->secondary_address >> (1 * 8));
  this->mbus_select_frame_[14] = (uint8_t)(this->secondary_address >> (0 * 8));
  this->mbus_select_frame_[15] = mbus_checksum(mbus_select_frame_);

  this->telegram_count = 0;
}

void Mbus::loop() {
  uint32_t now_ = App.get_loop_component_start_time();

  switch (this->mbus_state_) {

    default:
      ESP_LOGE(TAG, "%llx STATEMACHINE UNKNOWN STATE, RESETTING", this->secondary_address);
      this->mbus_state_ = MBUS_STATE_IDLE;
      mbus_uart_locked_ = false;
      break;

    case MBUS_STATE_IDLE:
      if (this->mbus_update_due_) {
        this->mbus_update_due_ = false;
        this->mbus_state_ = MBUS_STATE_AWAIT_LOCK;
      }
      break;

    case MBUS_STATE_AWAIT_LOCK:
      if (mbus_uart_locked_) break;
      mbus_uart_locked_ = true;
      this->mbus_retry_count_ = mbus_max_retries_;
      this->mbus_state_ = MBUS_STATE_BUS_RESET_PRE;
      break;

    case MBUS_STATE_BUS_RESET_PRE:
      this->write_array(mbus_reset_frame_, mbus_reset_frame_len_);
      ESP_LOGD(TAG, " %llx: first bus reset", this->secondary_address);
      this->mbus_timer_ = now_;
      this->mbus_state_ = MBUS_STATE_BUS_RESET;
      break;

    case MBUS_STATE_BUS_RESET:
      if (now_ < this->mbus_timer_ + this->mbus_timeout_short_) break;
      ESP_LOGD(TAG, " %llx: second bus reset", this->secondary_address);
      this->write_array(mbus_reset_frame_, mbus_reset_frame_len_);
      this->mbus_timer_ = now_;
      this->mbus_state_ = MBUS_STATE_BUS_RESET_2;
      break;

    case MBUS_STATE_BUS_RESET_2:
      if (now_ < this->mbus_timer_ + this->mbus_timeout_short_) break;
      ESP_LOGD(TAG, " %llx: purging rx, sending SELECT", this->secondary_address);
      while (this->available()) this->read_array(this->telegram, 1);
      this->write_array(this->mbus_select_frame_, mbus_select_frame_len_);
      this->mbus_timer_ = now_;
      this->mbus_state_ = MBUS_STATE_AWAIT_SELSCT_SA;
      break;

    case MBUS_STATE_AWAIT_SELSCT_SA:
      if (!this->available()) {
        if (now_ < this->mbus_timer_ + this->mbus_timeout_short_) break;
        ESP_LOGE(TAG, "%llx: timeout waiting for ACK", this->secondary_address);
        this->mbus_state_ = MBUS_STATE_RETRY;
        break;
      }
      this->read_byte(this->telegram);
      if (this->telegram[0] != mbus_ack_) {
        ESP_LOGE(TAG, "%llx: collision waiting for ACK", this->secondary_address);
        this->mbus_state_ = MBUS_STATE_RETRY;
        break;
      }
      this->mbus_timer_ = now_;
      this->mbus_state_ = MBUS_STATE_AWAIT_SELSCT_SA_2;
      break;

    case MBUS_STATE_AWAIT_SELSCT_SA_2:
      if (this->available()) {
        ESP_LOGE(TAG, "%llx: collision after ACK", this->secondary_address);
        this->mbus_state_ = MBUS_STATE_RETRY;
        break;
      }
      if (now_ < this->mbus_timer_ + this->mbus_timeout_short_) break;
      ESP_LOGD(TAG, " %llx: sending REQUEST DATA", this->secondary_address);
      this->write_array(mbus_request_frame_, mbus_request_frame_len_);
      this->mbus_timer_ = now_;
      this->mbus_state_ = MBUS_STATE_AWAIT_HEADER;
      break;

    case MBUS_STATE_AWAIT_HEADER:
      if (now_ > this->mbus_timer_ + this->mbus_timeout_long_) {
        ESP_LOGE(TAG, "%llx: timeout waiting for header", this->secondary_address);
        this->mbus_state_ = MBUS_STATE_RETRY;
      }
      if (this->available() < 3) break;
      this->read_array(this->telegram, 3);
      if (this->telegram[0] != mbus_long_frame_ || this->telegram[1] != this->telegram[2]) {
        ESP_LOGE(TAG, "%llx: invalid header %02X %02X %02X",
                 this->secondary_address, this->telegram[0], this->telegram[1], this->telegram[2]);
        this->mbus_state_ = MBUS_STATE_RETRY_WAIT;
        break;
      }
      this->mbus_telegram_len_ = this->telegram[1] + 3;
      ESP_LOGD(TAG, " %llx: header ok, len=%d", this->secondary_address, this->telegram[1]);
      this->mbus_state_ = MBUS_STATE_AWAIT_DATA;
      break;

    case MBUS_STATE_AWAIT_DATA:
      if (now_ > this->mbus_timer_ + this->mbus_timeout_long_) {
        ESP_LOGE(TAG, "%llx: timeout waiting for data", this->secondary_address);
        this->mbus_state_ = MBUS_STATE_RETRY;
      }
      if (this->available() < (int)this->mbus_telegram_len_) break;
      this->read_array(&(this->telegram[3]), this->mbus_telegram_len_);
      ESP_LOGD(TAG, " %llx: data received", this->secondary_address);
      if (this->telegram[this->mbus_telegram_len_ + 1] != mbus_checksum(this->telegram)) {
        ESP_LOGE(TAG, "%llx: bad checksum (expected 0x%02X)",
                 this->secondary_address, mbus_checksum(this->telegram));
        this->mbus_state_ = MBUS_STATE_RETRY_WAIT;
        break;
      }
      mbus_uart_locked_ = false;
      this->mbus_state_ = MBUS_STATE_IDLE;
      this->telegram_count++;

      if (this->meter_ != nullptr) {
        std::vector<uint8_t> frame(this->telegram, this->telegram + this->telegram[1] + 6);
        AboutTelegram about("mbus", 0, FrameType::MBUS);
        std::vector<Address> addresses;
        bool id_match = false;
        auto t = std::make_unique<Telegram>();
        bool ok = this->meter_->handleTelegram(about, frame, false, &addresses, &id_match, t.get());
        if (ok && id_match) {
          ESP_LOGD(TAG, " %llx: telegram decoded", this->secondary_address);
          this->on_telegram_callback_manager_.call();
        } else {
          ESP_LOGW(TAG, " %llx: telegram not decoded (ok=%d id_match=%d)",
                   this->secondary_address, ok, id_match);
        }
      }
      break;

    case MBUS_STATE_RETRY_WAIT:
      if (now_ > this->mbus_timer_ + this->mbus_timeout_long_)
        this->mbus_state_ = MBUS_STATE_RETRY;
      break;

    case MBUS_STATE_RETRY:
      this->mbus_retry_count_--;
      if (this->mbus_retry_count_) {
        this->mbus_state_ = MBUS_STATE_BUS_RESET_PRE;
        ESP_LOGD(TAG, " %llx: retrying", this->secondary_address);
        break;
      }
      ESP_LOGE(TAG, " %llx: retries exhausted", this->secondary_address);
      mbus_uart_locked_ = false;
      this->mbus_state_ = MBUS_STATE_IDLE;
      break;
  }
}

void Mbus::update() {
  ESP_LOGD(TAG, "update(): %llx locked=%s", this->secondary_address, YESNO(mbus_uart_locked_));
  this->mbus_update_due_ = true;
}

void Mbus::dump_config() {
  ESP_LOGCONFIG(TAG, "Mbus:");
  ESP_LOGCONFIG(TAG, "  Secondary address: %llX", this->secondary_address);
}

float Mbus::get_setup_priority() const { return setup_priority::BUS - 1.0f; }

}  // namespace mbus
}  // namespace esphome
