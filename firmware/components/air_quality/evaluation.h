#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

namespace esphome::air_quality {

// Stable numeric levels / YAML boundary names; displayed as Good / Moderate / Poor / Hazardous.
enum class AirQualityLevel : uint8_t { GOOD, ATTENTION, ELEVATED, BAD };
enum class OperatingState : uint8_t { WARMING_UP, READY, UNAVAILABLE };
enum class MeasurementId : uint8_t { CO2, VOC, NOX, PM1, PM25, PM4, PM10, TEMPERATURE, HUMIDITY, COUNT };
enum class Validity : uint8_t { VALID, WARMING_UP, MISSING, INVALID, STALE };
enum class IssueId : uint8_t { NOX, PM, CO2, VOC, COUNT, NONE = COUNT };
enum class RecommendationId : uint8_t {
  NONE, VENTILATE, PARTICLES, VOC, NOX, MULTIPLE_NOX, MULTIPLE_PM, MULTIPLE_VENTILATION,
  WARMING_UP, SENSOR_UNAVAILABLE
};
constexpr size_t MEASUREMENT_COUNT = static_cast<size_t>(MeasurementId::COUNT);
constexpr size_t ISSUE_COUNT = static_cast<size_t>(IssueId::COUNT);
constexpr size_t index(MeasurementId id) { return static_cast<size_t>(id); }
constexpr size_t index(IssueId id) { return static_cast<size_t>(id); }
constexpr bool is_pm(MeasurementId id) { return id >= MeasurementId::PM1 && id <= MeasurementId::PM10; }

struct Thresholds {
  float attention{0}, elevated{0}, bad{0}, hysteresis{0};
  bool valid() const;
};

struct MeasurementConfig {
  bool configured{false};
  bool evaluated{false};
  bool required{false};
  uint32_t warmup_ms{0};
  Thresholds thresholds;
};

struct MeasurementResult {
  MeasurementId id{};
  float value{NAN};
  AirQualityLevel level{AirQualityLevel::GOOD};  // meaningful only when valid && evaluated
  Validity validity{Validity::MISSING};
  bool valid{false};
  bool evaluated{false};
  bool attention() const { return valid && evaluated && level != AirQualityLevel::GOOD; }
};

struct IssueResult {
  bool active{false};
  AirQualityLevel level{AirQualityLevel::GOOD};
};

struct Evaluation {
  OperatingState operating_state{OperatingState::WARMING_UP};
  AirQualityLevel level{AirQualityLevel::GOOD};  // highest KNOWN level; check ready() before using it
  std::array<MeasurementResult, MEASUREMENT_COUNT> measurements{};
  std::array<IssueResult, ISSUE_COUNT> issues{};
  IssueId primary{IssueId::NONE};
  RecommendationId recommendation{RecommendationId::WARMING_UP};
  // Physical slots never move. The application maps these identifiers to UI icons.
  std::array<MeasurementId, 3> cards{MeasurementId::CO2, MeasurementId::VOC, MeasurementId::PM25};
  bool ready() const { return operating_state == OperatingState::READY; }
  const MeasurementResult &measurement(MeasurementId id) const { return measurements[index(id)]; }
};

const char *measurement_title(MeasurementId id);
const char *measurement_unit(MeasurementId id);
const char *status_text(const Evaluation &result);
std::string header_text(const Evaluation &result);
const char *recommendation_text(RecommendationId id);
std::string format_value(const MeasurementResult &measurement);
// Rounded values and decision metadata that can affect the existing screen.
std::string presentation_key(const Evaluation &result);

// Small hardware-independent evaluator. ESPHome handles scheduling, entities and persistence.
class DecisionEngine {
 public:
  void begin(uint64_t now) { started_at_ = now; }
  void set_timing(uint32_t warmup, uint32_t startup_timeout, uint32_t stale_after) {
    warmup_ms_ = warmup;
    startup_timeout_ms_ = startup_timeout;
    stale_after_ms_ = stale_after;
  }
  void configure(MeasurementId id, bool required, uint32_t warmup_ms, const Thresholds &thresholds = {});
  void set_default_pm(MeasurementId id) { default_pm_ = id; result_.cards[2] = id; }
  void set_sample(MeasurementId id, float value, uint64_t now);
  const Evaluation &evaluate(uint64_t now, bool source_failed = false);
  const Evaluation &result() const { return result_; }

 protected:
  struct Sample { float value{NAN}; uint64_t updated_at{0}; bool seen{false}; };
  std::array<MeasurementConfig, MEASUREMENT_COUNT> config_{};
  std::array<Sample, MEASUREMENT_COUNT> samples_{};
  Evaluation result_;
  uint64_t started_at_{0};
  uint32_t warmup_ms_{90000}, startup_timeout_ms_{120000}, stale_after_ms_{35000};
  MeasurementId default_pm_{MeasurementId::PM25};
};

}  // namespace esphome::air_quality
