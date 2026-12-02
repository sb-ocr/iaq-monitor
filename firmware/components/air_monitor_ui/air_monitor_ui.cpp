#include "air_monitor_ui.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "esphome/components/unicode/unicode.h"

namespace esphome::air_monitor_ui {
namespace {

using display::TextAlign;

// All geometry is in native 480 x 280 artboard coordinates. Half-pixel edges
// are intentional: Illustrator's 2 px strokes cover these edges at 50%.
namespace layout {
constexpr int WIDTH = 480;
constexpr int HEIGHT = 280;
constexpr int CONTENT_OFFSET_Y = -2;
constexpr int HEADER_BASELINE = 36 + CONTENT_OFFSET_Y;
constexpr int TITLE_BASELINE = 82 + CONTENT_OFFSET_Y;
constexpr int VALUE_BASELINE = 130 + CONTENT_OFFSET_Y;
constexpr int UNIT_BASELINE = 161 + CONTENT_OFFSET_Y;
constexpr int RECOMMENDATION_BASELINE = 218 + CONTENT_OFFSET_Y;
constexpr int STAT_BASELINE = 260 + CONTENT_OFFSET_Y;
constexpr float CARD_X[3]{26.5f, 174.5f, 322.5f};
constexpr float CARD_Y = 58.5f + CONTENT_OFFSET_Y;
constexpr float CARD_WIDTH = 131;
constexpr float CARD_HEIGHT = 115;
constexpr float CARD_RADIUS = 12;
constexpr float STROKE = 2;
constexpr float CONTENT_INSET = 10.5f;
constexpr int HEADER_ICON_SIZE = 26;
constexpr int SMALL_ICON_SIZE = 24;
constexpr int ICON_GAP = 8;
constexpr int CARD_ICON_RIGHT_INSET = 8;
constexpr int CARD_ICON_BOTTOM_INSET = 8;
constexpr int STAT_ICON_Y = 242 + CONTENT_OFFSET_Y;
constexpr int STAT_BOUNDARIES[4]{26, 165, 313, 452};
constexpr IconId FOOTER_ICONS[]{IconId::TEMPERATURE, IconId::HUMIDITY, IconId::NOX};
constexpr int SEPARATOR_Y = 245 + CONTENT_OFFSET_Y;
constexpr float PILL_X = 24;
constexpr float PILL_Y = 191.5f + CONTENT_OFFSET_Y;
constexpr float PILL_WIDTH = 432;
constexpr float PILL_HEIGHT = 39;
constexpr float PILL_RADIUS = 19;
constexpr size_t MAX_TEXT_BYTES = 256;
}  // namespace layout

struct Palette {
  Color background;
  Color primary;
  Color secondary;
};

Palette palette(ThemeMode theme) {
  if (theme == ThemeMode::DARK)
    return {Color(0, 0, 0), Color(255, 255, 255), Color(170, 170, 170)};
  return {Color(255, 255, 255), Color(0, 0, 0), Color(153, 153, 153)};
}

struct Box {
  float x;
  float y;
  float width;
  float height;
  float radius;
};

// Integer square root: the C6 has no hardware floating-point unit.
int integer_sqrt(uint32_t value) {
  uint32_t result = 0;
  uint32_t bit = 1u << 30;
  while (bit > value)
    bit >>= 2;
  while (bit != 0) {
    if (value >= result + bit) {
      value -= result + bit;
      result = (result >> 1) + bit;
    } else {
      result >>= 1;
    }
    bit >>= 2;
  }
  return result;
}

void rounded_rect(display::Display &display, const Box &box, Color color, Color underneath, bool antialias = true) {
  // Keep the original 8x8 coverage grid, but find each sub-row's circle chord
  // once. Fill its solid center using native horizontal spans. Only the few
  // partially covered edge pixels need coverage counting. No floating-point
  // operations or per-pixel geometry sampling occur inside either raster loop.
  constexpr int SCALE = 16;
  const int left = int(std::lround(box.x * SCALE));
  const int top = int(std::lround(box.y * SCALE));
  const int right = left + int(std::lround(box.width * SCALE));
  const int bottom = top + int(std::lround(box.height * SCALE));
  const int radius = int(std::lround(box.radius * SCALE));
  const int radius_squared = radius * radius;

  const auto covered_color = [color, underneath, antialias](int coverage) {
    if (!antialias)
      return coverage >= 32 ? color : underneath;
    const uint8_t alpha = (coverage * 255 + 32) / 64;
    return Color(Color::blend_channel(underneath.r, color.r, alpha),
                 Color::blend_channel(underneath.g, color.g, alpha),
                 Color::blend_channel(underneath.b, color.b, alpha));
  };

  for (int y = top / SCALE; y < (bottom + SCALE - 1) / SCALE; ++y) {
    int row_left[8], row_right[8];
    int rows = 0;
    int outer_left = right, outer_right = left;
    int inner_left = left, inner_right = right - 1;
    for (int sy = y * SCALE + 1; sy < (y + 1) * SCALE; sy += 2) {
      if (sy < top || sy >= bottom)
        continue;
      const int dy = std::max({top + radius - sy, sy - (bottom - radius), 0});
      const int extent = dy == 0 ? radius : integer_sqrt(radius_squared - dy * dy);
      const int l = std::max(left, left + radius - extent);
      const int r = std::min(right - 1, right - radius + extent);
      row_left[rows] = l;
      row_right[rows++] = r;
      outer_left = std::min(outer_left, l);
      outer_right = std::max(outer_right, r);
      inner_left = std::max(inner_left, l);
      inner_right = std::min(inner_right, r);
    }
    if (rows == 0)
      continue;

    // Sample centers are the odd coordinates 1,3,...,15 within each pixel.
    const int solid_left = (inner_left + SCALE - 2) / SCALE;
    const int solid_right = (inner_right - (SCALE - 1)) / SCALE + 1;
    display.horizontal_line(solid_left, y, solid_right - solid_left,
                            rows == 8 ? color : covered_color(rows * 8));
    const auto draw_edge = [&](int x) {
      int coverage = 0;
      for (int row = 0; row < rows; ++row) {
        const int first = std::clamp((row_left[row] - x * SCALE) / 2, 0, 8);
        const int end = std::clamp((row_right[row] - x * SCALE + 1) / 2, 0, 8);
        coverage += end - first;
      }
      if (coverage != 0)
        display.draw_pixel_at(x, y, covered_color(coverage));
    };
    for (int x = outer_left / SCALE; x < solid_left; ++x)
      draw_edge(x);
    for (int x = solid_right; x <= outer_right / SCALE; ++x)
      draw_edge(x);
  }
}

// ESPHome owns font/image conversion. The UI only measures, positions, and draws.
int text_width(font::Font *font, const char *text) {
  int width, offset, baseline, height;
  font->measure(text, &width, &offset, &baseline, &height);
  return width + offset;
}

void text_at(display::Display &display, float x, int baseline, font::Font *font, const char *text,
             Color foreground, Color background) {
  display.print(int(std::lround(x)), baseline, font, foreground, TextAlign::BASELINE_LEFT, text, background);
}

void centered_text(display::Display &display, float center, int baseline, const char *text, font::Font *font,
                   Color foreground, Color background) {
  display.print(int(std::lround(center)), baseline, font, foreground, TextAlign::BASELINE_CENTER, text, background);
}

image::Image *icon_image(const UIIcons &icons, IconId id) {
  const size_t index = static_cast<size_t>(id);
  return index < icons.size() ? icons[index] : nullptr;
}

void draw_icon(display::Display &display, const UIIcons &icons, IconId id, int x, int y, Color foreground) {
  if (auto *icon = icon_image(icons, id))
    display.image(x, y, icon, foreground);
}

// Fixed-size, single-line UTF-8 ellipsis; no font shrinking or container movement.
std::string fit(const char *input, font::Font *font, float available) {
  std::string text;
  const char *p = input == nullptr ? "" : input;
  while (*p != 0 && text.size() <= layout::MAX_TEXT_BYTES) {
    size_t length;
    const auto cp = unicode::extract_unicode_codepoint(p, &length);
    if (length == 0)
      break;
    if (cp == '\n' || cp == '\r' || font->find_glyph(cp) == nullptr) {
      text += '?';
    } else {
      text.append(p, length);
    }
    p += length;
  }
  int width = text_width(font, text.c_str());
  if (text.size() <= layout::MAX_TEXT_BYTES && width <= available)
    return text;

  const char *ellipsis = font->find_glyph(0x2026) != nullptr ? "…" : "...";
  const int ellipsis_width = text_width(font, ellipsis);
  if (ellipsis_width > available)
    return {};
  while (!text.empty() && width + ellipsis_width > available) {
    size_t previous = text.size() - 1;
    while (previous > 0 && (uint8_t(text[previous]) & 0xC0) == 0x80)
      --previous;
    // text_width measures the glyph advances, so only measure the glyph being removed.
    width -= text_width(font, text.c_str() + previous);
    text.resize(previous);
  }
  text += ellipsis;
  return text;
}

void drawHeader(display::Display &display, const AirMonitorUIData &data, const Palette &colors,
                const UIFonts &fonts, const UIIcons &icons) {
  const auto text = fit(data.header, fonts.header, layout::WIDTH - 32 - layout::HEADER_ICON_SIZE - layout::ICON_GAP);
  const float width = text_width(fonts.header, text.c_str());
  const float group_x = (layout::WIDTH - layout::HEADER_ICON_SIZE - layout::ICON_GAP - width) / 2;
  // Center against the header cap line, with the original 26 px slot.
  const int icon_y = layout::HEADER_BASELINE - 20;
  const IconId icon = data.attention ? IconId::WARNING : IconId::GOOD;
  draw_icon(display, icons, icon, int(std::lround(group_x)), icon_y, colors.primary);
  text_at(display, group_x + layout::HEADER_ICON_SIZE + layout::ICON_GAP, layout::HEADER_BASELINE,
          fonts.header, text.c_str(), colors.primary, colors.background);
}

void drawMetricCard(display::Display &display, size_t slot, const MetricCardData &data, const Palette &colors,
                    const UIFonts &fonts, const UIIcons &icons) {
  const float x = layout::CARD_X[slot];
  const Box frame{x, layout::CARD_Y, layout::CARD_WIDTH, layout::CARD_HEIGHT, layout::CARD_RADIUS};
  const bool attention = data.attention;
  const Color bg = attention ? colors.primary : colors.background;
  const Color value_color = attention ? colors.background : colors.primary;
  const Color secondary = colors.secondary;
  if (attention) {
    // The inner card stays in its slot. Only the outer attention ring extends.
    rounded_rect(display, {x - 5, layout::CARD_Y - 5, layout::CARD_WIDTH + 10,
                           layout::CARD_HEIGHT + 10, 16}, colors.primary, colors.background, false);
    rounded_rect(display, {x - 3, layout::CARD_Y - 3, layout::CARD_WIDTH + 6,
                           layout::CARD_HEIGHT + 6, 14}, colors.background, colors.primary, false);
  }
  // The gray border, its antialiasing, labels, and icons are state invariant.
  // A binary inner edge prevents switching the fill from changing gray fringes.
  rounded_rect(display, frame, colors.secondary, colors.background);
  rounded_rect(display, {x + layout::STROKE, layout::CARD_Y + layout::STROKE,
                         layout::CARD_WIDTH - 2 * layout::STROKE, layout::CARD_HEIGHT - 2 * layout::STROKE,
                         layout::CARD_RADIUS - layout::STROKE}, bg, colors.secondary, false);

  const float content_x = x + layout::CONTENT_INSET;
  const float content_width = layout::CARD_WIDTH - 2 * layout::CONTENT_INSET;
  const auto title = fit(data.title, fonts.label, content_width);
  const auto value = fit(data.value, fonts.value, content_width);
  const auto unit = fit(data.unit, fonts.label, content_width - layout::SMALL_ICON_SIZE - 8);
  // Clipping also protects against unusually tall glyphs and invalid icon choices.
  display.start_clipping(int(std::ceil(x + 2)), int(std::ceil(layout::CARD_Y + 2)),
                         int(std::floor(x + layout::CARD_WIDTH - 2)),
                         int(std::floor(layout::CARD_Y + layout::CARD_HEIGHT - 2)));
  text_at(display, content_x, layout::TITLE_BASELINE, fonts.label, title.c_str(), secondary, bg);
  centered_text(display, x + layout::CARD_WIDTH / 2, layout::VALUE_BASELINE, value.c_str(), fonts.value,
                value_color, bg);
  text_at(display, content_x, layout::UNIT_BASELINE, fonts.label, unit.c_str(), secondary, bg);
  const int icon_x = int(std::lround(x + layout::CARD_WIDTH - layout::STROKE -
                                    layout::CARD_ICON_RIGHT_INSET - layout::SMALL_ICON_SIZE));
  const int icon_y = int(std::lround(layout::CARD_Y + layout::CARD_HEIGHT - layout::STROKE -
                                    layout::CARD_ICON_BOTTOM_INSET - layout::SMALL_ICON_SIZE));
  // A caller-supplied icon is always clipped to this fixed 24 px slot.
  display.start_clipping(icon_x, icon_y, icon_x + layout::SMALL_ICON_SIZE, icon_y + layout::SMALL_ICON_SIZE);
  // Reuse the coverage mask with gray ink, so its edge shades do not blend
  // differently when the card switches between black and white backgrounds.
  draw_icon(display, icons, data.icon, icon_x, icon_y, secondary);
  display.end_clipping();
  display.end_clipping();
}

// Convert recommendation text to black and white so gray glyphs can refresh using DU.
class DitheredTextDisplay final : public display::Display {
 public:
  explicit DitheredTextDisplay(display::Display &target) : target_(target) {}
  void update() override {}
  display::DisplayType get_display_type() override { return display::DISPLAY_TYPE_BINARY; }
  void draw_pixel_at(int x, int y, Color color) override {
    static constexpr uint8_t BAYER[4][4]{{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const uint8_t value = color.r >= BAYER[y & 3][x & 3] * 16 + 8 ? 255 : 0;
    target_.draw_pixel_at(x, y, Color(value, value, value));
  }

 protected:
  int get_width_internal() override { return target_.get_width(); }
  int get_height_internal() override { return target_.get_height(); }
  display::Display &target_;
};

void drawRecommendation(display::Display &display, const AirMonitorUIData &data, const Palette &colors,
                        const UIFonts &fonts) {
  const Box box{layout::PILL_X, layout::PILL_Y, layout::PILL_WIDTH, layout::PILL_HEIGHT, layout::PILL_RADIUS};
  const bool attention = data.attention;
  const auto bg = attention ? colors.primary : colors.background;
  const auto fg = attention ? colors.background : colors.secondary;
  rounded_rect(display, box, colors.secondary, colors.background);
  rounded_rect(display, {box.x + 2, box.y + 2, box.width - 4, box.height - 4, box.radius - 2},
                bg, colors.secondary, false);
  const auto text = fit(data.recommendation, fonts.recommendation, layout::PILL_WIDTH - 32);
  if (attention) {
    centered_text(display, layout::WIDTH / 2, layout::RECOMMENDATION_BASELINE, text.c_str(), fonts.recommendation,
                  fg, bg);
  } else {
    DitheredTextDisplay dither(display);
    centered_text(dither, layout::WIDTH / 2, layout::RECOMMENDATION_BASELINE, text.c_str(), fonts.recommendation,
                  fg, bg);
  }
}

void drawStat(display::Display &display, size_t slot, const char *value, const Palette &colors,
              const UIFonts &fonts, const UIIcons &icons) {
  const float left = layout::STAT_BOUNDARIES[slot] + 2;
  const float right = layout::STAT_BOUNDARIES[slot + 1];
  auto *icon = icon_image(icons, layout::FOOTER_ICONS[slot]);
  const bool has_icon = icon != nullptr;
  int ink_left = has_icon ? icon->get_width() : 0, ink_right = 0;
  if (has_icon) {
    for (int y = 0; y < icon->get_height(); ++y)
      for (int x = 0; x < icon->get_width(); ++x)
        if (icon->get_pixel(x, y).is_on()) {
          ink_left = std::min(ink_left, x);
          ink_right = std::max(ink_right, x + 1);
        }
  }
  // Optical centering uses the visible icon bounds. A thermometer occupies only
  // 10 px of its transparent 24 px slot; treating that padding as ink looks off-center.
  const float icon_width = has_icon ? std::max(0, ink_right - ink_left) : 0;
  const float gap = has_icon ? layout::ICON_GAP : 0;
  const auto text = fit(value, fonts.label, right - left - 16 - icon_width - gap);
  const float width = text_width(fonts.label, text.c_str());
  const float start = (left + right - icon_width - gap - width) / 2;
  display.start_clipping(int(left), 240 + layout::CONTENT_OFFSET_Y, int(right), layout::HEIGHT);
  if (has_icon)
    display.image(int(std::lround(start - ink_left)), layout::STAT_ICON_Y, icon, colors.primary);
  text_at(display, start + icon_width + gap, layout::STAT_BASELINE, fonts.label, text.c_str(),
          colors.primary, colors.background);
  display.end_clipping();
}

}  // namespace

void AirMonitorUI::render(display::Display &display, const AirMonitorUIData &data) const {
  if (display.get_width() != layout::WIDTH || display.get_height() != layout::HEIGHT)
    return;
  if (this->fonts_.header == nullptr || this->fonts_.value == nullptr || this->fonts_.label == nullptr ||
      this->fonts_.recommendation == nullptr)
    return;
  const auto colors = palette(data.theme);
  display.fill(colors.background);
  drawHeader(display, data, colors, this->fonts_, this->icons_);
  for (size_t i = 0; i < data.cards.size(); ++i)
    drawMetricCard(display, i, data.cards[i], colors, this->fonts_, this->icons_);
  drawRecommendation(display, data, colors, this->fonts_);
  for (size_t i = 0; i < data.footer.size(); ++i)
    drawStat(display, i, data.footer[i], colors, this->fonts_, this->icons_);
  // Include the outside dividers beside temperature and NOx.
  for (size_t i = 0; i <= data.footer.size(); ++i)
    display.filled_rectangle(layout::STAT_BOUNDARIES[i], layout::SEPARATOR_Y, 2, 18, colors.secondary);
}

}  // namespace esphome::air_monitor_ui
