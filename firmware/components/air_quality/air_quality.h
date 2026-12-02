#pragma once

#include "evaluation.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/automation.h"
#include "esphome/core/component.h"

namespace esphome::air_quality {

class AirQuality : public PollingComponent {
 public:
  void setup() override;
  void update() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::PROCESSOR; }
  void set_measurement(MeasurementId id, sensor::Sensor *sensor, bool required, uint32_t warmup_ms,
                       const Thresholds &thresholds = {});
  void set_timing(uint32_t warmup, uint32_t startup_timeout, uint32_t stale_after) {
    engine_.set_timing(warmup, startup_timeout, stale_after);
  }
  void set_default_pm(MeasurementId id) { engine_.set_default_pm(id); }
  void set_sensor_component(Component *source) { source_ = source; }
  void set_status(text_sensor::TextSensor *status) { status_ = status; }
  Trigger<> *get_evaluation_trigger() { return &evaluation_trigger_; }
  const Evaluation &result() const { return engine_.result(); }

 protected:
  void request_evaluation_();
  DecisionEngine engine_;
  std::array<sensor::Sensor *, MEASUREMENT_COUNT> sensors_{};
  Component *source_{nullptr};
  text_sensor::TextSensor *status_{nullptr};
  Trigger<> evaluation_trigger_;
  std::string presentation_;
};

}  // namespace esphome::air_quality
