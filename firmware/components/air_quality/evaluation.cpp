#include "evaluation.h"

#include <algorithm>
#include <cstdio>

namespace esphome::air_quality {
namespace {
constexpr std::array<MeasurementId, 4> PM_ORDER{
    MeasurementId::PM25, MeasurementId::PM10, MeasurementId::PM1, MeasurementId::PM4};
// Sensirion SEN6x datasheet §1.2 specifies separate precision and output ranges.
constexpr float PM_SPECIFIED_MAX = 1000.0f;
constexpr float PM_OUTPUT_MAX = 6000.0f;
// Change tie policy here; this is a presentation/action priority, not a health ranking.
constexpr std::array<IssueId, ISSUE_COUNT> PRIORITY{IssueId::NOX, IssueId::PM, IssueId::CO2, IssueId::VOC};

bool plausible(MeasurementId id, float value) {
  if (!std::isfinite(value)) return false;
  switch (id) {
    case MeasurementId::VOC:
    case MeasurementId::NOX: return value >= 1 && value <= 500;  // zero is not a ready gas index
    case MeasurementId::CO2: return value > 0 && value <= 40000;
    case MeasurementId::TEMPERATURE: return value >= -40 && value <= 85;
    case MeasurementId::HUMIDITY: return value >= 0 && value <= 100;
    default: return is_pm(id) && value >= 0 && value <= PM_OUTPUT_MAX;
  }
}

AirQualityLevel severity(float value, const Thresholds &t, AirQualityLevel previous) {
  const float boundaries[]{t.attention, t.elevated, t.bad};
  unsigned level = value >= t.bad ? 3 : value >= t.elevated ? 2 : value >= t.attention ? 1 : 0;
  // Worsening is immediate. Improvement must clear the previous boundary by hysteresis.
  unsigned held = static_cast<unsigned>(previous);
  while (held > level && value < boundaries[held - 1] - t.hysteresis) --held;
  return static_cast<AirQualityLevel>(std::max(level, held));
}

const char *issue_name(IssueId id, bool sentence_start = false) {
  switch (id) {
    case IssueId::NOX: return "NOx";
    case IssueId::PM: return sentence_start ? "Particles" : "particles";
    case IssueId::CO2: return "CO₂";
    case IssueId::VOC: return "VOC";
    default: return "";
  }
}
}  // namespace

bool Thresholds::valid() const {
  return std::isfinite(attention) && std::isfinite(elevated) && std::isfinite(bad) &&
         std::isfinite(hysteresis) && attention > 0 && attention < elevated && elevated < bad &&
         hysteresis >= 0 && hysteresis < attention;
}

const char *measurement_title(MeasurementId id) {
  static const char *const TITLES[]{"CO₂", "VOC", "NOx", "PM1", "PM2.5", "PM4", "PM10", "Temperature", "Humidity"};
  return TITLES[index(id)];
}
const char *measurement_unit(MeasurementId id) {
  if (is_pm(id)) return "µg/m³";
  switch (id) {
    case MeasurementId::CO2: return "ppm";
    case MeasurementId::VOC:
    case MeasurementId::NOX: return "index";
    case MeasurementId::TEMPERATURE: return "°C";
    case MeasurementId::HUMIDITY: return "% RH";
    default: return "";
  }
}
static const char *level_text(AirQualityLevel level) {
  static const char *const NAMES[]{"Good", "Moderate", "Poor", "Hazardous"};
  return NAMES[static_cast<size_t>(level)];
}
const char *status_text(const Evaluation &result) {
  switch (result.operating_state) {
    case OperatingState::WARMING_UP: return "Warming up";
    case OperatingState::UNAVAILABLE: return "Unavailable";
    default: return level_text(result.level);
  }
}

std::string header_text(const Evaluation &result) {
  if (!result.ready()) return result.operating_state == OperatingState::WARMING_UP ?
                             "Waiting for readings" : "Sensor unavailable";
  size_t count = 0;
  for (const auto &issue : result.issues) count += issue.active;
  if (count == 0) return "Air quality is good";

  const auto primary = result.primary;
  const auto summary = std::string(level_text(result.level)) + ": " + issue_name(primary, true);
  if (count == 1) return summary + " elevated";
  // The leading level describes the overall assessment.
  if (count > 2)
    return summary + " + " + std::to_string(count - 1) + " other issues";
  IssueId secondary = IssueId::NONE;
  for (auto id : PRIORITY)
    if (id != primary && result.issues[index(id)].active) { secondary = id; break; }
  return summary + " + " + issue_name(secondary) + " elevated";
}

const char *recommendation_text(RecommendationId id) {
  switch (id) {
    case RecommendationId::NONE: return "Keep monitoring";
    case RecommendationId::VENTILATE: return "Ventilate if outdoor air is cleaner";
    case RecommendationId::PARTICLES: return "Reduce sources; filter particles";
    case RecommendationId::VOC: return "Reduce VOC sources; improve airflow";
    case RecommendationId::NOX: return "Check sources and outdoor air";
    case RecommendationId::MULTIPLE_NOX: return "Check sources and outdoor air first";
    case RecommendationId::MULTIPLE_PM: return "Filter particles; review ventilation";
    case RecommendationId::MULTIPLE_VENTILATION: return "Reduce sources; review ventilation";
    case RecommendationId::WARMING_UP: return "Waiting for sensor readings";
    default: return "Check sensor power and wiring";
  }
}

std::string format_value(const MeasurementResult &m) {
  if (!m.valid) return "--";
  if (is_pm(m.id) && m.value > PM_SPECIFIED_MAX) return "1000+";
  char buffer[24];
  std::snprintf(buffer, sizeof(buffer), m.id == MeasurementId::TEMPERATURE ? "%.1f" : "%.0f", m.value);
  return buffer;
}
std::string presentation_key(const Evaluation &r) {
  std::string key;
  key.reserve(128);
  key.append(status_text(r));
  key.append("|").append(header_text(r));
  key.append("|").append(recommendation_text(r.recommendation));
  key.append(r.level == AirQualityLevel::GOOD ? "|normal" : "|attention");
  for (auto id : r.cards) {
    const auto &m = r.measurement(id);
    key.append("|").append(std::to_string(index(id))).append(":").append(format_value(m));
    key.push_back(m.attention() ? '!' : '.');
  }
  for (auto id : {MeasurementId::TEMPERATURE, MeasurementId::HUMIDITY, MeasurementId::NOX})
    key.append("|").append(format_value(r.measurement(id)));
  return key;
}

void DecisionEngine::configure(MeasurementId id, bool required, uint32_t warmup_ms, const Thresholds &thresholds) {
  const bool evaluated = id < MeasurementId::TEMPERATURE && thresholds.valid();
  config_[index(id)] = {true, evaluated, required, warmup_ms, thresholds};
}
void DecisionEngine::set_sample(MeasurementId id, float value, uint64_t now) {
  samples_[index(id)] = {value, now, true};
}

const Evaluation &DecisionEngine::evaluate(uint64_t now, bool source_failed) {
  Evaluation next;
  const uint64_t age = now - started_at_;  // supplied by native ESPHome millis_64()
  bool warming = age < warmup_ms_, unavailable = source_failed;
  for (size_t i = 0; i < MEASUREMENT_COUNT; ++i) {
    const auto &c = config_[i];
    const auto &s = samples_[i];
    auto &m = next.measurements[i];
    m.id = static_cast<MeasurementId>(i);
    m.evaluated = c.evaluated;
    if (!c.configured) continue;
    m.value = s.value;
    if (source_failed) m.validity = Validity::INVALID;
    else if (age < std::max(warmup_ms_, c.warmup_ms)) m.validity = Validity::WARMING_UP;
    else if (!s.seen) m.validity = age < startup_timeout_ms_ ? Validity::WARMING_UP : Validity::MISSING;
    else if (now - s.updated_at >= stale_after_ms_) m.validity = Validity::STALE;
    else if (!plausible(m.id, s.value)) m.validity = Validity::INVALID;
    else m.validity = Validity::VALID;
    m.valid = m.validity == Validity::VALID;
    if (c.required && !m.valid) {
      warming |= m.validity == Validity::WARMING_UP;
      unavailable |= m.validity != Validity::WARMING_UP;
    }
    if (m.valid && c.evaluated) {
      m.level = severity(m.value, c.thresholds, result_.measurements[i].level);
      next.level = std::max(next.level, m.level);
    }
  }
  next.operating_state = unavailable ? OperatingState::UNAVAILABLE :
                         warming ? OperatingState::WARMING_UP : OperatingState::READY;

  // Most severe PM fraction wins. Preserve an active promoted fraction on ties;
  // otherwise prefer the default, then PM2.5, PM10, PM1, PM4. Never compare raw values.
  auto pm = default_pm_;
  auto best_pm_level = next.measurement(pm).level;
  for (auto id : PM_ORDER) {
    const auto &m = next.measurement(id);
    if (m.attention() && m.level > best_pm_level) { pm = id; best_pm_level = m.level; }
  }
  const auto previous_pm = result_.cards[2];
  if (is_pm(previous_pm) && next.measurement(previous_pm).attention() &&
      next.measurement(previous_pm).level == best_pm_level) pm = previous_pm;
  next.cards = {MeasurementId::CO2, MeasurementId::VOC, pm};

  const auto set_issue = [&](IssueId issue, MeasurementId id) {
    const auto &m = next.measurement(id);
    next.issues[index(issue)] = {m.attention(), m.level};
  };
  set_issue(IssueId::NOX, MeasurementId::NOX);
  set_issue(IssueId::PM, pm);
  set_issue(IssueId::CO2, MeasurementId::CO2);
  set_issue(IssueId::VOC, MeasurementId::VOC);
  size_t active_count = 0;
  for (auto id : PRIORITY) {
    const auto &issue = next.issues[index(id)];
    if (!issue.active) continue;
    ++active_count;
    if (next.primary == IssueId::NONE || issue.level > next.issues[index(next.primary)].level) next.primary = id;
  }

  // NOx replaces the less severe gas card, preserving CO2 on ties. Keep its slot
  // while it remains at least as relevant as the displaced default measurement.
  const auto &nox = next.measurement(MeasurementId::NOX);
  if (nox.attention()) {
    size_t slot = next.measurement(MeasurementId::CO2).level < next.measurement(MeasurementId::VOC).level ? 0 : 1;
    for (size_t i = 0; i < 2; ++i)
      if (result_.cards[i] == MeasurementId::NOX && nox.level >= next.measurement(next.cards[i]).level) slot = i;
    if (nox.level >= next.measurement(next.cards[slot]).level) next.cards[slot] = MeasurementId::NOX;
  }

  if (!next.ready()) {
    next.recommendation = next.operating_state == OperatingState::WARMING_UP ? RecommendationId::WARMING_UP
                                                                            : RecommendationId::SENSOR_UNAVAILABLE;
  } else if (active_count) {
    switch (next.primary) {
      case IssueId::NOX:
        next.recommendation = active_count > 1 ? RecommendationId::MULTIPLE_NOX : RecommendationId::NOX; break;
      case IssueId::PM:
        next.recommendation = active_count > 1 ? RecommendationId::MULTIPLE_PM : RecommendationId::PARTICLES; break;
      default:
        // CO2 + VOC share a ventilation recommendation, only in the absence of PM/NOx alerts.
        if (next.issues[index(IssueId::PM)].active || next.issues[index(IssueId::NOX)].active)
          next.recommendation = RecommendationId::MULTIPLE_VENTILATION;
        else next.recommendation = next.issues[index(IssueId::CO2)].active ? RecommendationId::VENTILATE : RecommendationId::VOC;
    }
  } else next.recommendation = RecommendationId::NONE;
  result_ = next;
  return result_;
}
}  // namespace esphome::air_quality
