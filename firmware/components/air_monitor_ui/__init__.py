"""Air Monitor UI with native fonts and component-owned icon files."""

from pathlib import Path

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import font, image
from esphome.components.file import image as file_image
from esphome.const import CONF_FILE, CONF_ID, CONF_RAW_DATA_ID, CONF_RESIZE, CONF_TYPE
from esphome.core import ID

DEPENDENCIES = ["display", "font"]
AUTO_LOAD = ["image"]

air_monitor_ui_ns = cg.esphome_ns.namespace("air_monitor_ui")
AirMonitorUI = air_monitor_ui_ns.class_("AirMonitorUI")
IconId = air_monitor_ui_ns.enum("IconId", is_class=True)
FONT_KEYS = ("header_font", "value_font", "label_font", "recommendation_font")
ICONS = ("good", "warning", "co2", "voc", "nox", "particles", "temperature", "humidity")

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(AirMonitorUI),
        **{cv.Required(key): cv.use_id(font.Font) for key in FONT_KEYS},
    }
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    fonts = [await cg.get_variable(config[key]) for key in FONT_KEYS]
    cg.add(var.set_fonts(*fonts))
    # Resolve assets in the external component checkout.
    directory = Path(__file__).resolve().parent / "icons"
    for name in ICONS:
        size = 26 if name in ("good", "warning") else 24
        prefix = f"{config[CONF_ID]}_icon_{name}"
        icon_config = file_image.CONFIG_SCHEMA(
            {
                CONF_ID: ID(prefix, is_declaration=True, type=image.Image_),
                CONF_RAW_DATA_ID: ID(f"{prefix}_data", is_declaration=True, type=cg.uint8),
                CONF_FILE: str(directory / f"{name}.svg"),
                CONF_TYPE: "BINARY",
                CONF_RESIZE: f"{size}x{size}",
                image.CONF_TRANSPARENCY: image.CONF_CHROMA_KEY,
            }
        )
        icon = await file_image.new_image(icon_config)
        cg.add(var.set_icon(getattr(IconId, name.upper()), icon))
