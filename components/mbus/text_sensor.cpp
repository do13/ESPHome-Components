#include "text_sensor.h"
#include "esphome/core/log.h"

namespace esphome {
namespace mbus {

static const char *const TAG = "mbus.text_sensor";

void MbusTextSensor::setup() {
  this->mbus_->add_on_telegram_callback([this]() { this->handle_update_(); });
}

void MbusTextSensor::handle_update_() {
  std::string value = this->mbus_->get_string_field(this->field_);
  if (value.empty()) {
    ESP_LOGD(TAG, "'%s': field '%s' not present in telegram", this->get_name().c_str(), this->field_.c_str());
    return;
  }
  this->publish_state(value);
}

}  // namespace mbus
}  // namespace esphome
