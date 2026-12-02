# ED037TC1 e-paper driver

`epaper_spi` drives the Waveshare 3.7-inch ED037TC1 over ESPHome's SPI bus.
The controller addresses a 280 × 480 frame, which the driver maps to a
480 × 280 landscape canvas.

## Why this panel needs its own driver

The stock `SSD1677` model in ESPHome 2026.11 is monochrome. ESPHome's
four-level grayscale model uses the waveform stored in the Seeed reTerminal
Sticky's panel. The ED037TC1 needs Waveshare's reset and initialization
sequence, waveform tables, and image encoding.
[ESPHome supported panels](https://esphome.io/components/display/epaper_spi/#supported-display-panels)

## Use in ESPHome

```yaml
external_components:
  - source:
      type: git
      url: https://github.com/sb-ocr/iaq-monitor.git
      ref: main
      path: firmware/components
    components: [epaper_spi]
```

This loads the driver in place of the bundled `epaper_spi` platform for this
configuration. Add an SPI bus with CLK and MOSI, then add
`platform: epaper_spi` under `display:`. Set `cs_pin`, `dc_pin`, `reset_pin`,
and the active-high `busy_pin` for your wiring. Use `lambda:` to draw with
ESPHome's standard display commands. The default SPI settings are mode 0
and 2 MHz.

`update_interval` defaults to `never`. Use `component.update` to request a
refresh, or set a polling interval of at least 15 seconds.
`epaper_spi.is_updating` reports whether a refresh is in progress.
`epaper_spi.full_update_next` requests a full refresh the next time the
display updates. With `full_update_every: 1`, the default, each changed
frame receives a full refresh. Higher values allow partial refreshes
between full ones.

## How the panel refreshes

The waveform tables tell the panel how to drive the ink for each pixel transition.

- **Full refresh.** The driver runs Waveshare's initialization sequence,
  writes both bits of each pixel across RAM planes `0x24` and `0x26`, and
  loads `lut_4Gray_GC` for black, white, and two middle gray shades.
- **Partial refresh.** The driver loads Waveshare's `lut_1Gray_DU` and sends
  the previous and new black-and-white image bits. Equal old and new bits
  preserve the pixel's existing shade, including unchanged gray artwork.
  A change to or from either middle gray shade forces a full refresh.

The driver compares rendered frames to skip identical images. It spreads SPI
writes across loop iterations and watches for BUSY to go low at the end of
the refresh. A BUSY timeout invalidates the comparison frame and forces the
next update to be full. When BUSY stays low throughout a refresh, the driver
logs a warning and accepts the frame after a 200 ms observation period.

Both waveform tables come from Waveshare. The LUT header retains the vendor's
license notice.
[Waveshare reference driver](https://github.com/waveshareteam/e-Paper/blob/master/RaspberryPi_JetsonNano/c/lib/e-Paper/EPD_3in7.c)
