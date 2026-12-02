#pragma once

#include <initializer_list>

#include "esphome/components/display/display.h"
#include "esphome/components/spi/spi.h"
#include "esphome/components/split_buffer/split_buffer.h"

namespace esphome::epaper_spi {

class EPaperED037TC1
    : public display::Display,
      public spi::SPIDevice<spi::BIT_ORDER_MSB_FIRST, spi::CLOCK_POLARITY_LOW, spi::CLOCK_PHASE_LEADING,
                            spi::DATA_RATE_2MHZ> {
 public:
  void set_busy_pin(GPIOPin *pin) { this->busy_pin_ = pin; }
  void set_dc_pin(GPIOPin *pin) { this->dc_pin_ = pin; }
  void set_reset_pin(GPIOPin *pin) { this->reset_pin_ = pin; }
  void set_full_update_every(uint8_t count) { this->full_update_every_ = count; }

  void setup() override;
  void dump_config() override;
  void update() override;
  void loop() override;
  void on_safe_shutdown() override;
  float get_setup_priority() const override { return setup_priority::PROCESSOR; }

  display::DisplayType get_display_type() override { return display::DISPLAY_TYPE_GRAYSCALE; }
  int get_width() override { return this->transform_ & SWAP_XY ? RAM_HEIGHT : RAM_WIDTH; }
  int get_height() override { return this->transform_ & SWAP_XY ? RAM_WIDTH : RAM_HEIGHT; }
  void set_rotation(display::DisplayRotation rotation) override;
  void fill(Color color) override;
  void clear() override { this->fill(display::COLOR_ON); }
  void draw_pixel_at(int x, int y, Color color) override;

  void request_full_update() { this->full_update_requested_ = true; }
  bool is_updating() const { return this->state_ != State::IDLE; }

 protected:
  enum class State : uint8_t { IDLE, RENDER, RESET, INITIALISE, TRANSFER, REFRESH, WAIT_REFRESH, SLEEP };

  static constexpr int RAM_WIDTH = 280;
  static constexpr int RAM_HEIGHT = 480;
  static constexpr size_t ROW_BYTES = RAM_WIDTH / 4;
  static constexpr size_t FRAME_BYTES = ROW_BYTES * RAM_HEIGHT;
  static constexpr uint8_t MIRROR_X = 1, MIRROR_Y = 2, SWAP_XY = 4;
  static constexpr uint8_t PANEL_TRANSFORM = SWAP_XY | MIRROR_X;

  int get_width_internal() override { return RAM_WIDTH; }
  int get_height_internal() override { return RAM_HEIGHT; }
  bool is_idle_() const { return !this->busy_pin_->digital_read(); }
  void set_state_(State state, uint16_t delay_ms = 0);
  void process_state_();
  void command_(uint8_t command) { this->command_data_(command, nullptr, 0); }
  void command_data_(uint8_t command, const uint8_t *data, size_t length);
  void command_data_(uint8_t command, std::initializer_list<uint8_t> data) {
    this->command_data_(command, data.begin(), data.size());
  }

  bool prepare_update_();
  void reset_panel_();
  bool initialise_();
  bool transfer_data_();
  void refresh_screen_();
  void finish_refresh_();
  void sleep_panel_();
  const char *wait_context_() const;
  void abort_update_();

  GPIOPin *busy_pin_{nullptr};
  GPIOPin *dc_pin_{nullptr};
  GPIOPin *reset_pin_{nullptr};
  split_buffer::SplitBuffer buffer_;
  split_buffer::SplitBuffer sent_;  // Last displayed gray image, or the frozen full refresh target.
  split_buffer::SplitBuffer partial_frame_;  // Frozen black/white target for a DU refresh.

  State state_{State::IDLE};
  uint32_t delay_until_{};
  uint32_t wait_started_{};
  uint32_t idle_started_{};
  size_t transfer_row_{};
  uint8_t transform_{PANEL_TRANSFORM};
  uint8_t full_update_every_{1};
  uint8_t update_count_{};
  uint8_t reset_step_{};
  uint8_t init_step_{};
  uint8_t plane_{};
  bool drew_pixels_{};
  bool full_update_requested_{};
  bool waiting_for_idle_{};
  bool wait_active_{};
  bool idle_seen_{};
  bool busy_seen_{};
  bool sent_valid_{};
  bool controller_ready_{};
  bool partial_{};
};

}  // namespace esphome::epaper_spi
