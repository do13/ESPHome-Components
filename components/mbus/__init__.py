import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import uart
from esphome import automation
from esphome.const import CONF_ID, CONF_TRIGGER_ID

from ..wmbus_common import validate_driver

DEPENDENCIES = ["uart", "wmbus_common"]
AUTO_LOAD = ["sensor", "text_sensor"]

mbus_ns = cg.esphome_ns.namespace("mbus")
Mbus = mbus_ns.class_("Mbus", cg.PollingComponent, uart.UARTDevice)
MbusTelegramTrigger = mbus_ns.class_("MbusTelegramTrigger", automation.Trigger.template())

CONF_SECONDARY_ADDRESS = "secondary_address"
CONF_DRIVER = "driver"
CONF_ON_TELEGRAM = "on_telegram"

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Mbus),
            cv.Optional(CONF_SECONDARY_ADDRESS, default=0xFFFFFFFFFFFFFFFF): cv.hex_int,
            cv.Required(CONF_DRIVER): validate_driver,
            cv.Optional(CONF_ON_TELEGRAM): automation.validate_automation(
                {
                    cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(MbusTelegramTrigger),
                }
            ),
        }
    )
    .extend(cv.polling_component_schema("60s"))
    .extend(uart.UART_DEVICE_SCHEMA)
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    cg.add(var.set_secondary_address(config[CONF_SECONDARY_ADDRESS]))

    driver = config[CONF_DRIVER]
    cg.add(var.set_meter_params(f"{driver}-mbus", driver))

    for conf in config.get(CONF_ON_TELEGRAM, []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(trigger, [], conf)
