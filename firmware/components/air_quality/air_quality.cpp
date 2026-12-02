#include "air_quality.h"

#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::air_quality {

static const char *const TAG = "air_quality";

void AirQuality::set_measurement(MeasurementId id, sensor::Sensor *sensor, bool required, uint32_t warmup_ms,
                                 const Thresholds &thresholds) {
  sensors_[index(id)] = sensor;
  engine_.configure(id, required, warmup_ms, thresholds);
}

void AirQuality::request_evaluation_() {
  this->defer("evaluate", [this]() { this->update(); });
}

void AirQuality::setup() {
  engine_.begin(millis_64());
  for (size_t i = 0; i < sensors_.size(); ++i) {
    auto *sensor = sensors_[i];
    if (sensor == nullptr) continue;
    auto id = static_cast<MeasurementId>(i);
    sensor->add_on_state_callback([this, id](float value) {
      engine_.set_sample(id, value, millis_64());
      // SEN6x publishes nine values synchronously. Defer once for the entire batch.
      request_evaluation_();
    });
    if (sensor->has_state()) engine_.set_sample(id, sensor->state, millis_64());
  }
  request_evaluation_();
}

void AirQuality::update() {
  const auto &r = engine_.evaluate(millis_64(), source_ != nullptr && source_->is_failed());
  const char *status = status_text(r);
  if (status_ != nullptr && (!status_->has_state() || status_->state != status))
    status_->publish_state(status);
  auto key = presentation_key(r);
  if (key != presentation_) {
    presentation_ = std::move(key);
    evaluation_trigger_.trigger();
  }
}

void AirQuality::dump_config() {
  ESP_LOGCONFIG(TAG, "Air Quality: four application levels; independent readiness; grouped PM alerts");
  LOG_UPDATE_INTERVAL(this);
}
}  // namespace esphome::air_quality
