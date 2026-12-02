#pragma once

#include <array>

#include "esphome/components/display/display.h"
#include "esphome/components/font/font.h"
#include "esphome/components/image/image.h"

namespace esphome::air_monitor_ui {

enum class ThemeMode { LIGHT, DARK };
enum class IconId { NONE, GOOD, WARNING, CO2, VOC, NOX, PARTICLES, TEMPERATURE, HUMIDITY, COUNT };

struct MetricCardData {
  IconId icon{IconId::NONE};
  const char *title{""};
  const char *value{""};
  const char *unit{""};
  bool attention{false};
};

struct AirMonitorUIData {
  ThemeMode theme{ThemeMode::LIGHT};
  bool attention{false};
  const char *header{""};
  std::array<MetricCardData, 3> cards;
  const char *recommendation{""};
  std::array<const char *, 3> footer{};  // Temperature, humidity, NOx.
};

struct UIFonts {
  font::Font *header{};
  font::Font *value{};
  font::Font *label{};
  font::Font *recommendation{};
};

using UIIcons = std::array<image::Image *, static_cast<size_t>(IconId::COUNT)>;

class AirMonitorUI {
 public:
  void set_fonts(font::Font *header, font::Font *value, font::Font *label, font::Font *recommendation) {
    this->fonts_ = {header, value, label, recommendation};
  }
  void set_icon(IconId id, image::Image *icon) { this->icons_[static_cast<size_t>(id)] = icon; }
  // Synchronous: string pointers only need to remain valid for this call.
  // The renderer fills the entire canvas and retains no data or sensor references.
  void render(display::Display &display, const AirMonitorUIData &data) const;

 private:
  UIFonts fonts_;
  UIIcons icons_{};
};

}  // namespace esphome::air_monitor_ui
