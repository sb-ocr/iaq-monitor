# Air Monitor UI

`air_monitor_ui` draws this monitor's 480 × 280 e-paper screen. It renders
the status header, three measurement cards, the recommendation, and the
temperature, humidity, and NOx footer in light and dark themes. The firmware
supplies the readings and alert states. ESPHome converts the bundled SVGs
into one-bit icons at build time.
