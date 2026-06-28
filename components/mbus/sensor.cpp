#include "sensor.h"
#include "esphome/core/log.h"

namespace esphome {
namespace mbus {

static const char *const TAG = "mbus.sensor";

void MbusSensor::setup() {
  this->mbus_->add_on_telegram_callback([this]() { this->handle_update_(); });
}

void MbusSensor::handle_update_() {
  auto value = this->mbus_->get_numeric_field(this->field_);
  if (!value.has_value()) {
    ESP_LOGD(TAG, "'%s': field '%s' not present in telegram", this->get_name().c_str(), this->field_.c_str());
    return;
  }
  this->publish_state(*value);
}

}  // namespace mbus
}  // namespace esphome
