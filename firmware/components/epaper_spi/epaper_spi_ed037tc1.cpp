#include "epaper_spi_ed037tc1.h"

#include <utility>

#include "epaper_spi_ed037tc1_lut.h"
#include "esphome/core/log.h"

namespace esphome::epaper_spi {

static constexpr const char *TAG = "epaper_spi.ed037tc1";
static constexpr uint32_t BUSY_TIMEOUT_MS = 30000;
static constexpr uint32_t BUSY_SETTLE_MS = 200;
static constexpr uint32_t TRANSFER_SLICE_MS = 20;

void EPaperED037TC1::setup() {
  if (!this->buffer_.init(FRAME_BYTES)) {
    this->mark_failed(LOG_STR("Failed to initialise display buffer"));
    return;
  }
  this->clear();
  this->dc_pin_->setup();
  this->dc_pin_->digital_write(false);
  this->reset_pin_->setup();
  this->reset_pin_->digital_write(true);
  this->busy_pin_->setup();
  this->spi_setup();

  if (!this->sent_.init(FRAME_BYTES)) {
    this->full_update_every_ = 1;
    ESP_LOGW(TAG, "No memory for comparison frame; using full grayscale without no-change suppression");
  } else if (this->full_update_every_ > 1 && !this->partial_frame_.init(FRAME_BYTES / 2)) {
    this->full_update_every_ = 1;
    ESP_LOGW(TAG, "No memory for partial snapshot; using full grayscale with no-change suppression");
  }
}

void EPaperED037TC1::dump_config() {
  LOG_DISPLAY("", "Waveshare 3.7-inch ED037TC1", this);
  LOG_PIN("  Reset Pin: ", this->reset_pin_);
  LOG_PIN("  DC Pin: ", this->dc_pin_);
  LOG_PIN("  Busy Pin: ", this->busy_pin_);
  LOG_PIN("  CS Pin: ", this->cs_);
  ESP_LOGCONFIG(TAG, "  Full update every: %u", this->full_update_every_);
  LOG_UPDATE_INTERVAL(this);
}

void EPaperED037TC1::set_rotation(display::DisplayRotation rotation) {
  Display::set_rotation(rotation);
  switch (rotation) {
    case display::DISPLAY_ROTATION_90_DEGREES:
      this->transform_ = PANEL_TRANSFORM ^ (SWAP_XY | MIRROR_X);
      break;
    case display::DISPLAY_ROTATION_180_DEGREES:
      this->transform_ = PANEL_TRANSFORM ^ (MIRROR_X | MIRROR_Y);
      break;
    case display::DISPLAY_ROTATION_270_DEGREES:
      this->transform_ = PANEL_TRANSFORM ^ (SWAP_XY | MIRROR_Y);
      break;
    default:
      this->transform_ = PANEL_TRANSFORM;
      break;
  }
}

void EPaperED037TC1::fill(Color color) {
  if (this->get_clipping().is_set()) {
    Display::fill(color);
    return;
  }
  this->buffer_.fill(ed037tc1_gray_level(color) * 0x55);
  this->drew_pixels_ = true;
}

void HOT EPaperED037TC1::draw_pixel_at(int x, int y, Color color) {
  if (this->is_point_clipped(x, y))
    return;
  if (this->transform_ & SWAP_XY)
    std::swap(x, y);
  if (this->transform_ & MIRROR_X)
    x = RAM_WIDTH - x - 1;
  if (this->transform_ & MIRROR_Y)
    y = RAM_HEIGHT - y - 1;
  if (x < 0 || y < 0 || x >= RAM_WIDTH || y >= RAM_HEIGHT)
    return;
  const size_t index = size_t(y) * ROW_BYTES + x / 4;
  const uint8_t shift = 6 - 2 * (x % 4);
  this->buffer_[index] = (this->buffer_[index] & ~(3u << shift)) | (ed037tc1_gray_level(color) << shift);
  this->drew_pixels_ = true;
}

void EPaperED037TC1::update() {
  if (this->is_failed())
    return;
  if (this->is_updating()) {
    ESP_LOGE(TAG, "Display update already in progress");
    return;
  }
  this->set_state_(State::RENDER);
  this->enable_loop();
}

void EPaperED037TC1::set_state_(State state, uint16_t delay_ms) {
  this->state_ = state;
  this->delay_until_ = millis() + delay_ms;
  this->waiting_for_idle_ = state >= State::INITIALISE;
  this->wait_active_ = false;
  if (state == State::IDLE)
    this->disable_loop();
}

void EPaperED037TC1::command_data_(uint8_t command, const uint8_t *data, size_t length) {
  this->dc_pin_->digital_write(false);
  this->enable();
  this->write_byte(command);
  if (length > 0) {
    this->dc_pin_->digital_write(true);
    this->write_array(data, length);
  }
  this->disable();
}

bool EPaperED037TC1::prepare_update_() {
  if (!this->sent_.is_valid())
    return this->drew_pixels_ || this->full_update_requested_;

  bool changed = !this->sent_valid_;
  bool gray_changed = false;
  if (this->sent_valid_) {
    for (size_t i = 0; i < FRAME_BYTES; ++i) {
      const uint8_t previous = this->sent_[i];
      const uint8_t next = this->buffer_[i];
      if (previous != next) {
        changed = true;
        gray_changed |= ed037tc1_gray_changed(previous, next);
      }
    }
  }
  if (!changed && !this->full_update_requested_)
    return false;

  if (!this->sent_valid_ || !this->controller_ready_ || this->full_update_requested_ || gray_changed)
    this->update_count_ = 0;

  if (this->update_count_ == 0) {
    // Freeze the full target so asynchronous transfer cannot mix frames.
    for (size_t i = 0; i < FRAME_BYTES; ++i)
      this->sent_[i] = this->buffer_[i];
    this->sent_valid_ = false;
  } else {
    for (size_t i = 0; i < this->partial_frame_.size(); ++i)
      this->partial_frame_[i] = ed037tc1_plane_byte(this->buffer_[2 * i], this->buffer_[2 * i + 1], 1);
  }
  return true;
}

const char *EPaperED037TC1::wait_context_() const {
  switch (this->state_) {
    case State::INITIALISE:
      switch (this->init_step_) {
        case 0:
          return "software reset 0x12";
        case 1:
          return "auto-write RAM 0x46";
        default:
          return "auto-write RAM 0x47";
      }
    case State::TRANSFER:
      return "image transfer";
    case State::REFRESH:
      return "refresh setup";
    case State::WAIT_REFRESH:
      return this->partial_ ? "partial refresh 0x20" : "grayscale refresh 0x20";
    default:
      return "display idle";
  }
}

void EPaperED037TC1::abort_update_() {
  ESP_LOGE(TAG, "BUSY timeout during %s; update aborted. Check BUSY level and panel power", this->wait_context_());
  this->status_set_warning();
  this->reset_step_ = this->init_step_ = this->plane_ = 0;
  this->transfer_row_ = 0;
  this->sent_valid_ = this->controller_ready_ = false;
  this->request_full_update();
  this->set_state_(State::IDLE);
}

void EPaperED037TC1::loop() {
  const uint32_t now = millis();
  if (this->waiting_for_idle_) {
    if (!this->wait_active_) {
      this->wait_active_ = true;
      this->wait_started_ = now;
      this->idle_seen_ = this->busy_seen_ = false;
    }
    if (now - this->wait_started_ >= BUSY_TIMEOUT_MS) {
      this->abort_update_();
      return;
    }
    if (!this->is_idle_()) {
      this->busy_seen_ = true;
      this->idle_seen_ = false;
      return;
    }
    if (int32_t(now - this->delay_until_) < 0)
      return;

    // DU needs time to settle after BUSY falls. If refresh BUSY has yet to
    // assert, keep watching for it before accepting the new comparison frame.
    if (this->busy_seen_ || this->state_ == State::WAIT_REFRESH) {
      if (!this->idle_seen_) {
        this->idle_seen_ = true;
        this->idle_started_ = now;
      }
      if (now - this->idle_started_ < BUSY_SETTLE_MS)
        return;
      if (!this->busy_seen_)
        ESP_LOGW(TAG, "Refresh BUSY high was not observed; check BUSY wiring if the image is unchanged");
    }
    this->waiting_for_idle_ = false;
  }
  if (int32_t(now - this->delay_until_) >= 0)
    this->process_state_();
}

void EPaperED037TC1::process_state_() {
  switch (this->state_) {
    case State::IDLE:
      this->disable_loop();
      break;
    case State::RENDER: {
      this->do_update_();
      const bool changed = this->prepare_update_();
      this->full_update_requested_ = false;
      this->set_state_(changed ? State::RESET : State::IDLE);
      break;
    }
    case State::RESET:
      this->reset_panel_();
      break;
    case State::INITIALISE:
      if (this->initialise_())
        this->set_state_(State::TRANSFER);
      break;
    case State::TRANSFER:
      if (this->transfer_data_()) {
        this->drew_pixels_ = false;
        this->set_state_(State::REFRESH);
      }
      break;
    case State::REFRESH:
      this->refresh_screen_();
      this->update_count_ = (this->update_count_ + 1) % this->full_update_every_;
      this->set_state_(State::WAIT_REFRESH, 1);
      break;
    case State::WAIT_REFRESH:
      this->finish_refresh_();
      this->set_state_(State::SLEEP);
      break;
    case State::SLEEP:
      // Partial updates use the controller RAM retained after power-off.
      if (this->full_update_every_ == 1)
        this->sleep_panel_();
      this->set_state_(State::IDLE);
      break;
  }
}

void EPaperED037TC1::reset_panel_() {
  if (this->update_count_ != 0 && this->sent_valid_ && this->controller_ready_) {
    this->set_state_(State::INITIALISE);
    return;
  }
  this->controller_ready_ = false;
  switch (this->reset_step_++) {
    case 0:
      this->reset_pin_->digital_write(true);
      this->set_state_(State::RESET, 30);
      break;
    case 1:
      this->reset_pin_->digital_write(false);
      this->set_state_(State::RESET, 3);
      break;
    case 2:
      this->reset_pin_->digital_write(true);
      this->set_state_(State::RESET, 30);
      break;
    default:
      this->reset_step_ = this->init_step_ = this->plane_ = 0;
      this->transfer_row_ = 0;
      this->command_(0x12);
      this->set_state_(State::INITIALISE, 300);
      break;
  }
}

bool EPaperED037TC1::initialise_() {
  this->partial_ = this->update_count_ != 0;
  if (this->partial_) {
    // Mode 2 uses previous-image RAM ping-pong and retains RAM from the preceding update.
    this->command_data_(0x37, {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x4F, 0xFF, 0xFF, 0xFF, 0xFF});
    return true;
  }
  if (this->init_step_ < 2) {
    this->command_data_(this->init_step_++ == 0 ? 0x46 : 0x47, {0xF7});
    this->set_state_(State::INITIALISE, 1);
    return false;
  }
  this->command_data_(0x01, {0xDF, 0x01, 0x00});
  this->command_data_(0x03, {0x00});
  this->command_data_(0x04, {0x41, 0xA8, 0x32});
  this->command_data_(0x11, {0x03});
  this->command_data_(0x3C, {0x03});
  this->command_data_(0x0C, {0xAE, 0xC7, 0xC3, 0xC0, 0xC0});
  this->command_data_(0x18, {0x80});
  this->command_data_(0x2C, {0x44});
  this->command_data_(0x37, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
  this->command_data_(0x44, {0x00, 0x00, 0x17, 0x01});  // X: 0..279, in pixels
  this->command_data_(0x45, {0x00, 0x00, 0xDF, 0x01});
  this->command_data_(0x22, {0xCF});
  this->controller_ready_ = true;
  return true;
}

bool HOT EPaperED037TC1::transfer_data_() {
  const uint32_t started = millis();
  if (this->transfer_row_ == 0) {
    if (this->plane_ == 0 && !this->partial_)
      this->command_data_(0x49, {0x00});
    this->command_data_(0x4E, {0x00, 0x00});
    this->command_data_(0x4F, {0x00, 0x00});
    // Full: low bits in 0x24, high bits in 0x26. Partial: old bits in 0x26, new bits in 0x24.
    this->command_((this->plane_ == 0) != this->partial_ ? 0x24 : 0x26);
  }
  const auto &source = this->sent_.is_valid() ? this->sent_ : this->buffer_;
  uint8_t row[RAM_WIDTH / 8];
  this->dc_pin_->digital_write(true);
  this->enable();
  while (this->transfer_row_ < RAM_HEIGHT) {
    const size_t offset = this->transfer_row_ * ROW_BYTES;
    for (size_t i = 0; i < sizeof(row); ++i) {
      if (this->partial_ && this->plane_ == 1)
        row[i] = this->partial_frame_[this->transfer_row_ * sizeof(row) + i];
      else
        row[i] = ed037tc1_plane_byte(source[offset + 2 * i], source[offset + 2 * i + 1],
                                    this->partial_ ? 1 : this->plane_);
    }
    this->write_array(row, sizeof(row));
    ++this->transfer_row_;
    if (millis() - started >= TRANSFER_SLICE_MS) {
      this->disable();
      return false;
    }
  }
  this->disable();
  this->transfer_row_ = 0;
  if (this->plane_++ == 0)
    return false;
  this->plane_ = 0;
  return true;
}

void EPaperED037TC1::refresh_screen_() {
  if (this->partial_) {
    // Equal old and new bits select a neutral waveform, preserving unchanged gray pixels.
    this->command_data_(0x3C, {0xC0});  // Float the border during the partial refresh.
    this->command_data_(0x32, ED037TC1_LUT_DU, sizeof(ED037TC1_LUT_DU));
    this->command_data_(0x22, {0xCF});
  } else {
    this->command_data_(0x32, ED037TC1_LUT, sizeof(ED037TC1_LUT));
    this->command_data_(0x22, {0xC7});
  }
  this->command_(0x20);
}

void EPaperED037TC1::finish_refresh_() {
  if (this->partial_) {
    for (size_t i = 0; i < FRAME_BYTES; ++i) {
      const uint8_t mono = this->partial_frame_[i / 2];
      this->sent_[i] = ed037tc1_apply_mono(this->sent_[i], i % 2 == 0 ? mono >> 4 : mono & 0x0F);
    }
  }
  this->sent_valid_ = this->sent_.is_valid();
  this->status_clear_warning();
}

void EPaperED037TC1::sleep_panel_() {
  this->command_data_(0x10, {0x03});
  this->controller_ready_ = false;
}

void EPaperED037TC1::on_safe_shutdown() {
  if (!this->is_failed() && !this->is_updating() && this->is_idle_()) {
    this->sleep_panel_();
    this->sent_valid_ = false;
  }
}

}  // namespace esphome::epaper_spi
