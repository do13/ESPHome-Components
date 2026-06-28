import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import text_sensor
from esphome.const import CONF_ID
from . import mbus_ns, Mbus

CONF_MBUS_ID = "mbus_id"
CONF_FIELD = "field"

MbusTextSensor = mbus_ns.class_("MbusTextSensor", text_sensor.TextSensor, cg.Component)

CONFIG_SCHEMA = (
    text_sensor.text_sensor_schema(MbusTextSensor)
    .extend(
        {
            cv.GenerateID(): cv.declare_id(MbusTextSensor),
            cv.Required(CONF_MBUS_ID): cv.use_id(Mbus),
            cv.Required(CONF_FIELD): cv.string,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config):
    var = await text_sensor.new_text_sensor(config)
    await cg.register_component(var, config)

    mbus = await cg.get_variable(config[CONF_MBUS_ID])
    cg.add(var.set_mbus(mbus))
    cg.add(var.set_field(config[CONF_FIELD]))
