#pragma once
#include "mbus.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"

namespace esphome {
namespace mbus {

class MbusTextSensor : public text_sensor::TextSensor, public Component {
 public:
  void set_mbus(Mbus *mbus) { mbus_ = mbus; }
  void set_field(const std::string &field) { field_ = field; }

  void setup() override;

 protected:
  void handle_update_();

  Mbus       *mbus_{nullptr};
  std::string field_;
};

}  // namespace mbus
}  // namespace esphome
