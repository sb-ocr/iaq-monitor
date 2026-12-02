"""ESPHome display platform for the 3.7-inch ED037TC1 panel."""

from esphome import automation, core, pins
import esphome.codegen as cg
from esphome.components import display, spi
import esphome.config_validation as cv
from esphome.const import (
    CONF_AUTO_CLEAR_ENABLED,
    CONF_BUSY_PIN,
    CONF_DC_PIN,
    CONF_FULL_UPDATE_EVERY,
    CONF_ID,
    CONF_LAMBDA,
    CONF_RESET_PIN,
    CONF_ROTATION,
    CONF_UPDATE_INTERVAL,
)

AUTO_LOAD = ["split_buffer"]
DEPENDENCIES = ["spi"]

epaper_spi_ns = cg.esphome_ns.namespace("epaper_spi")
EPaperED037TC1 = epaper_spi_ns.class_("EPaperED037TC1", display.Display, spi.SPIDevice)

automation.register_apply_action(
    "epaper_spi.full_update_next",
    automation.maybe_simple_id({cv.Required(CONF_ID): cv.use_id(EPaperED037TC1)}),
    automation.ApplyCall("request_full_update()"),
)
automation.register_apply_condition(
    "epaper_spi.is_updating",
    automation.maybe_simple_id({cv.Required(CONF_ID): cv.use_id(EPaperED037TC1)}),
    "is_updating()",
)

CONFIG_SCHEMA = (
    display.BASIC_DISPLAY_SCHEMA.extend(
        spi.spi_device_schema(cs_pin_required=True, default_mode="MODE0", default_data_rate=2_000_000)
    ).extend({
        cv.GenerateID(): cv.declare_id(EPaperED037TC1),
        cv.Required(CONF_BUSY_PIN): pins.gpio_input_pin_schema,
        cv.Required(CONF_DC_PIN): pins.gpio_output_pin_schema,
        cv.Required(CONF_RESET_PIN): pins.gpio_output_pin_schema,
        cv.Required(CONF_LAMBDA): cv.lambda_,
        cv.Optional(CONF_AUTO_CLEAR_ENABLED, default=False): cv.boolean,
        cv.Optional(CONF_FULL_UPDATE_EVERY, default=1): cv.int_range(1, 255),
        cv.Optional(CONF_ROTATION): display.validate_rotation,
        cv.Optional(CONF_UPDATE_INTERVAL, default="never"): cv.All(
            cv.update_interval, cv.Range(min=core.TimePeriod(seconds=15))
        ),
    })
)

FINAL_VALIDATE_SCHEMA = spi.final_validate_device_schema("epaper_spi", require_miso=False, require_mosi=True)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await display.register_display(var, config)
    await spi.register_spi_device(var, config, write_only=True)
    cg.add(var.set_busy_pin(await cg.gpio_pin_expression(config[CONF_BUSY_PIN])))
    cg.add(var.set_dc_pin(await cg.gpio_pin_expression(config[CONF_DC_PIN])))
    cg.add(var.set_reset_pin(await cg.gpio_pin_expression(config[CONF_RESET_PIN])))
    cg.add(var.set_full_update_every(config[CONF_FULL_UPDATE_EVERY]))
    writer = await cg.process_lambda(config[CONF_LAMBDA], [(display.DisplayRef, "it")], return_type=cg.void)
    cg.add(var.set_writer(writer))
