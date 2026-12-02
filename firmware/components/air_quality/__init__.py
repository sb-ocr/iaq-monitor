"""Central assessment; native sensor callbacks, entities and automations supply the plumbing."""

import math

from esphome import automation
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor, text_sensor
from esphome.const import CONF_ID

DEPENDENCIES = ["sensor", "text_sensor"]
ns = cg.esphome_ns.namespace("air_quality")
AirQuality = ns.class_("AirQuality", cg.PollingComponent)
MeasurementId = ns.enum("MeasurementId", is_class=True)
Thresholds = ns.struct("Thresholds")

REQUIRED_MEASUREMENTS = {"co2", "voc", "nox", "pm25", "pm10"}
MEASUREMENTS = ("co2", "voc", "nox", "pm1", "pm25", "pm4", "pm10", "temperature", "humidity")
INFORMATIONAL = ("temperature", "humidity")


def finite_positive(value):
    value = cv.positive_float(value)
    if not math.isfinite(value) or value <= 0:
        raise cv.Invalid("must be finite and greater than zero")
    return value


def finite_nonnegative(value):
    value = cv.positive_float(value)
    if not math.isfinite(value):
        raise cv.Invalid("must be finite")
    return value


def ordered_thresholds(config):
    if not config["attention"] < config["elevated"] < config["bad"]:
        raise cv.Invalid("thresholds must satisfy attention < elevated < bad")
    if config["hysteresis"] >= config["attention"]:
        raise cv.Invalid("hysteresis must be less than the attention threshold")
    return config


THRESHOLDS = cv.All(cv.Schema({
    cv.Required("attention"): finite_positive,
    cv.Required("elevated"): finite_positive,
    cv.Required("bad"): finite_positive,
    cv.Optional("hysteresis", default=0): finite_nonnegative,
}), ordered_thresholds)


def measurement_schema(name):
    fields = {
        cv.Required("sensor"): cv.use_id(sensor.Sensor),
        cv.Optional("required", default=name in REQUIRED_MEASUREMENTS): cv.boolean,
        cv.Optional("warmup_time", default="0s"): cv.positive_time_period_milliseconds,
    }
    if name not in INFORMATIONAL:
        key = cv.Required("thresholds") if name in REQUIRED_MEASUREMENTS else cv.Optional("thresholds")
        fields[key] = THRESHOLDS
    return cv.Schema(fields)


def validate_config(config):
    measurements = config["measurements"]
    required = [m for m in measurements.values() if m["required"]]
    if not required or not any("thresholds" in m for m in required):
        raise cv.Invalid("at least one evaluated measurement must be required")
    warmup = max([config["warmup_time"].total_milliseconds] +
                 [m["warmup_time"].total_milliseconds for m in required])
    if config["startup_timeout"].total_milliseconds <= warmup:
        raise cv.Invalid("startup_timeout must exceed every required warmup_time")
    if config["stale_after"].total_milliseconds <= 0:
        raise cv.Invalid("stale_after must be greater than zero")
    interval = config["update_interval"].total_milliseconds
    if not 0 < interval <= config["stale_after"].total_milliseconds:
        raise cv.Invalid("update_interval must be positive and no greater than stale_after")
    return config


CONFIG_SCHEMA = cv.All(cv.Schema({
    cv.GenerateID(): cv.declare_id(AirQuality),
    cv.Required("measurements"): cv.Schema({
        cv.Optional(name): measurement_schema(name) for name in MEASUREMENTS
    }),
    cv.Optional("sensor_component"): cv.use_id(cg.Component),
    cv.Optional("warmup_time", default="90s"): cv.positive_time_period_milliseconds,
    cv.Optional("startup_timeout", default="120s"): cv.positive_time_period_milliseconds,
    cv.Optional("stale_after", default="35s"): cv.positive_time_period_milliseconds,
    cv.Optional("default_pm", default="pm25"): cv.one_of("pm1", "pm25", "pm4", "pm10", lower=True),
    cv.Required("status"): cv.use_id(text_sensor.TextSensor),
    cv.Optional("on_evaluation"): automation.validate_automation(single=True),
}).extend(cv.polling_component_schema("1s")), validate_config)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_timing(*[config[key].total_milliseconds for key in
                            ("warmup_time", "startup_timeout", "stale_after")]))
    cg.add(var.set_default_pm(getattr(MeasurementId, config["default_pm"].upper())))
    for name, item in config["measurements"].items():
        identifier = getattr(MeasurementId, name.upper())
        source = await cg.get_variable(item["sensor"])
        args = [identifier, source, item["required"], item["warmup_time"].total_milliseconds]
        if thresholds := item.get("thresholds"):
            args.append(cg.StructInitializer(
                Thresholds,
                ("attention", thresholds["attention"]),
                ("elevated", thresholds["elevated"]),
                ("bad", thresholds["bad"]),
                ("hysteresis", thresholds["hysteresis"]),
            ))
        cg.add(var.set_measurement(*args))
    cg.add(var.set_status(await cg.get_variable(config["status"])))
    if "sensor_component" in config:
        cg.add(var.set_sensor_component(await cg.get_variable(config["sensor_component"])))
    if "on_evaluation" in config:
        await automation.build_automation(var.get_evaluation_trigger(), [], config["on_evaluation"])
