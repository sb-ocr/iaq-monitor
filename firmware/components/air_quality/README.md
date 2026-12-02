# Air quality assessment

`air_quality` uses your thresholds to turn ESPHome sensor readings into one
status, such as **Good**, **Moderate**, **Poor** or **Hazardous**.

## Start with one sensor

One sensor is enough. Replace `room_co2` with the ID of a CO₂ sensor in your
ESPHome YAML. The example publishes a CO₂-based status to `air_status`.

```yaml
external_components:
  - source:
      type: git
      url: https://github.com/sb-ocr/iaq-monitor.git
      ref: main
      path: firmware/components
    components: [air_quality]

text_sensor:
  - platform: template
    id: air_status
    name: Air Quality Status
    update_interval: never

air_quality:
  id: room_air_quality
  status: air_status
  measurements:
    co2:
      sensor: room_co2
      thresholds:
        attention: 900
        elevated: 1200
        bad: 1800
        hysteresis: 50
```

## Set the alert thresholds

Set thresholds for each pollutant you want to assess. Once the readings are
ready, the highest alert level sets the overall status.

| Threshold | Alert that starts at this reading |
| --- | --- |
| `attention` | **Moderate** |
| `elevated` | **Poor** |
| `bad` | **Hazardous** |

An alert clears below its threshold minus `hysteresis`. With the example
settings, **Moderate** starts at 900 ppm and clears below 850 ppm. The margin
keeps the alert steady near the threshold.

Use positive thresholds in ascending order (`attention < elevated < bad`)
and set `hysteresis` at or above zero and below `attention`. Reinstall the
firmware to apply changes.

## Add measurements

List only the measurements you want to use.

| Measurement keys | Units | Needs thresholds when added? |
| --- | --- | --- |
| `co2` | ppm | Yes |
| `voc`, `nox` | Sensor index | Yes |
| `pm25`, `pm10` | µg/m³ | Yes |
| `pm1`, `pm4` | µg/m³ | Optional |
| `temperature`, `humidity` | °C, % RH | — |

Temperature and humidity provide context.

## Startup and missing readings

By default, the assessment needs a valid, current reading from each CO₂,
VOC, NOx, PM2.5, or PM10 sensor you list. That default lets the CO₂ example
work with just a sensor ID and thresholds. Set `required: false` to let
the assessment continue when a reading is missing. A valid, current
optional reading with thresholds can still raise an alert.

At least one measurement with thresholds must count as required. To assess
PM1 or PM4 on its own, give it thresholds and set `required: true`.

**Warming up** covers the startup delay and the wait for initial readings.
The status becomes **Unavailable** if a required reading is invalid, goes
stale, or is missing past the startup deadline. Set `sensor_component` to
the driver's ID to detect driver failures too.

| Setting | Default | What it controls |
| --- | --- | --- |
| `warmup_time` | `90s` | Startup delay before using readings |
| `startup_timeout` | `120s` | Time from boot to receive the first required readings |
| `stale_after` | `35s` | Time since the last update before a reading is stale |

## Use the result in an automation or display

The component reevaluates on sensor updates and checks for stale readings
between updates. `on_evaluation` reacts to changes in the status,
recommendation, or display data, using readings at their displayed
precision. In a C++ lambda, read the assessment with
`id(room_air_quality).result()`.

The default card suggestions are CO₂, VOC, and PM2.5. A CO₂-only setup
supplies just the CO₂ value. The monitor's display shows `--` for missing
readings in the other slots.

Set `default_pm` to choose another particle reading. A particle reading
with a higher alert level can take that slot. A NOx alert can replace a
gas card with an equal or lower alert level. The summary and recommendation
count particle alerts as one issue.
