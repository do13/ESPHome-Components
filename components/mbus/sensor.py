import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor
from esphome.const import CONF_ID
from . import mbus_ns, Mbus

CONF_MBUS_ID = "mbus_id"
CONF_FIELD = "field"

MbusSensor = mbus_ns.class_("MbusSensor", sensor.Sensor, cg.Component)

CONFIG_SCHEMA = (
    sensor.sensor_schema(MbusSensor)
    .extend(
        {
            cv.GenerateID(): cv.declare_id(MbusSensor),
            cv.Required(CONF_MBUS_ID): cv.use_id(Mbus),
            cv.Required(CONF_FIELD): cv.string,
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config):
    var = await sensor.new_sensor(config)
    await cg.register_component(var, config)

    mbus = await cg.get_variable(config[CONF_MBUS_ID])
    cg.add(var.set_mbus(mbus))
    cg.add(var.set_field(config[CONF_FIELD]))
