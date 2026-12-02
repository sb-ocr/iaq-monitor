/*****************************************************************************
* | File      	:   EPD_3IN7.C
* | Author      :   Waveshare team
* | Function    :   3.7inch e-paper
* | Info        :
*----------------
* |	This version:   V1.0
* | Date        :   2020-07-16
* | Info        :
* -----------------------------------------------------------------------------
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documnetation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to  whom the Software is
# furished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in
# all copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS OR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
# THE SOFTWARE.
#
******************************************************************************/

#pragma once

#include <cstdint>
#include <initializer_list>

#include "esphome/core/color.h"

namespace esphome::epaper_spi {

// Waveshare EPD_3in7.c, lut_4Gray_GC (revision d28b3c4).
static constexpr uint8_t ED037TC1_LUT[] = {
  0x2A, 0x06, 0x15, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x28, 0x06, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x20, 0x06, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x14, 0x06, 0x28, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x02, 0x02, 0x0A, 0x00, 0x00, 0x00, 0x08, 0x08, 0x02,
  0x00, 0x02, 0x02, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x22, 0x22, 0x22, 0x22, 0x22,
};
static_assert(sizeof(ED037TC1_LUT) == 105);

// Waveshare EPD_3in7.c, lut_1Gray_DU. Also used verbatim by
// GxEPD2_370_TC1::lut_partial. Equal-bit rows and VCOM remain neutral.
static constexpr uint8_t ED037TC1_LUT_DU[] = {
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x01, 0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x0A, 0x55, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x05, 0x05, 0x00, 0x05, 0x03, 0x05, 0x05, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x22, 0x22, 0x22, 0x22, 0x22,
};
static_assert(sizeof(ED037TC1_LUT_DU) == 105);

// 0=black, 1=dark gray, 2=light gray, 3=white.
constexpr uint8_t ed037tc1_gray_level(Color color) {
  const uint16_t luma = (77u * color.r + 150u * color.g + 29u * color.b + 128u) >> 8;
  return (luma * 3 + 127) / 255;
}

// The partial waveform only changes black (0) to/from white (3). A change involving either
// middle gray level must use the full four-level waveform.
constexpr bool ed037tc1_gray_changed(uint8_t previous, uint8_t next) {
  for (int shift = 6; shift >= 0; shift -= 2) {
    const uint8_t before = (previous >> shift) & 3;
    const uint8_t after = (next >> shift) & 3;
    if (before != after && ((before != 0 && before != 3) || (after != 0 && after != 3)))
      return true;
  }
  return false;
}

// Apply four mono target bits to a packed gray4 byte. Equal old/new mono bits
// are undriven, so retain their actual gray level rather than quantizing it.
constexpr uint8_t ed037tc1_apply_mono(uint8_t previous, uint8_t next) {
  uint8_t result = 0;
  for (int pixel = 0; pixel < 4; pixel++) {
    const uint8_t before = (previous >> (6 - 2 * pixel)) & 3;
    const uint8_t after = (next >> (3 - pixel)) & 1;
    result = (result << 2) | (after == (before >> 1) ? before : after * 3);
  }
  return result;
}

// 0x24 uses the low bit; 0x26 uses the high bit.
constexpr uint8_t ed037tc1_plane_byte(uint8_t first, uint8_t second, uint8_t plane) {
  uint8_t result = 0;
  for (uint8_t value : {first, second}) {
    for (int shift = 6; shift >= 0; shift -= 2)
      result = (result << 1) | ((value >> (shift + plane)) & 1);
  }
  return result;
}

}  // namespace esphome::epaper_spi
