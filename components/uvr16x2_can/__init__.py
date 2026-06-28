"""UVR16x2 CAN Bus Component for ESPHome.

Entities are created at compile time from explicit YAML declarations.
A discovery scan (button-triggered or at boot) outputs a JSON text_sensor
listing all detected inputs/outputs with values — use this to determine
which sensors to add to your YAML configuration.
"""

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor, binary_sensor, text_sensor
from esphome.const import (
    CONF_ID,
    CONF_NAME,
    CONF_UPDATE_INTERVAL,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    ENTITY_CATEGORY_DIAGNOSTIC,
    DEVICE_CLASS_CONNECTIVITY,
    DEVICE_CLASS_DURATION,
    UNIT_SECOND,
)

CODEOWNERS = []
DEPENDENCIES = ["canbus"]
AUTO_LOAD = ["sensor", "binary_sensor", "text_sensor"]

uvr16x2_can_ns = cg.esphome_ns.namespace("uvr16x2_can")
UVR16x2CANComponent = uvr16x2_can_ns.class_(
    "UVR16x2CANComponent", cg.PollingComponent
)

CONF_CANBUS_ID         = "canbus_id"
CONF_NODE_ID           = "node_id"
CONF_CMI_ID            = "cmi_id"
CONF_CHANNELS          = "channels"
CONF_DIGITAL_CHANNELS  = "digital_channels"
CONF_CHANNEL           = "channel"
CONF_DEBUG             = "debug"
CONF_SDO_SNIFF         = "sdo_sniff"
CONF_SDO_POLL_INTERVAL = "sdo_poll_interval"
CONF_CMI_TIMEOUT       = "cmi_timeout"
CONF_NODE1_TIMEOUT     = "node1_timeout"
CONF_MPDO_INTERVAL     = "mpdo_interval"
# SDO sensor declarations
CONF_PHYSICAL_INPUTS   = "physical_inputs"
CONF_INPUT             = "input"
CONF_DL_BUS            = "dl_bus"
CONF_BUS               = "bus"
CONF_OUTPUTS           = "outputs"
CONF_OUTPUT            = "output"
# Discovery
CONF_DISCOVERY_INPUTS  = "discovery_inputs"
CONF_DISCOVERY_DL_BUS  = "discovery_dl_bus"
CONF_DISCOVERY_OUTPUTS = "discovery_outputs"
# Diagnostic sensors
CONF_NODE_FRAMES       = "node_frames"
CONF_CHANNEL_UPDATES   = "channel_updates"
CONF_LAST_NODE_FRAME   = "last_node_frame"
CONF_CMI_CONNECTED     = "cmi_connected"
CONF_NODE1_CONNECTED   = "node1_connected"
CONF_DATA_AGE          = "data_age"

# ── Sensor schemas ────────────────────────────────────

CHANNEL_SCHEMA = sensor.sensor_schema(
    accuracy_decimals=1,
    state_class=STATE_CLASS_MEASUREMENT,
).extend({cv.Required(CONF_CHANNEL): cv.int_range(min=1, max=32)})

DIGITAL_CHANNEL_SCHEMA = binary_sensor.binary_sensor_schema().extend({
    cv.Required(CONF_CHANNEL): cv.int_range(min=1, max=32)})

SDO_INPUT_SCHEMA = sensor.sensor_schema(
    accuracy_decimals=1,
    state_class=STATE_CLASS_MEASUREMENT,
).extend({cv.Required(CONF_INPUT): cv.int_range(min=1, max=16)})

SDO_DLBUS_SCHEMA = sensor.sensor_schema(
    accuracy_decimals=1,
    state_class=STATE_CLASS_MEASUREMENT,
).extend({cv.Required(CONF_BUS): cv.int_range(min=1, max=4)})

SDO_OUTPUT_SCHEMA = sensor.sensor_schema(
    accuracy_decimals=1,
    state_class=STATE_CLASS_MEASUREMENT,
).extend({cv.Required(CONF_OUTPUT): cv.int_range(min=1, max=16)})

CONFIG_SCHEMA = cv.Schema({
    cv.GenerateID(): cv.declare_id(UVR16x2CANComponent),
    cv.Required(CONF_CANBUS_ID):  cv.use_id(cg.Component),
    cv.Optional(CONF_NODE_ID, default=1):   cv.uint8_t,
    cv.Optional(CONF_CMI_ID,  default=56):  cv.uint8_t,
    cv.Optional(CONF_DEBUG,     default=False): cv.boolean,
    cv.Optional(CONF_SDO_SNIFF, default=False): cv.boolean,
    cv.Optional(CONF_CMI_TIMEOUT,   default=30):  cv.positive_int,
    cv.Optional(CONF_NODE1_TIMEOUT, default=30):  cv.positive_int,
    cv.Optional(CONF_MPDO_INTERVAL, default=30):  cv.int_range(min=0),
    # SDO poll interval for physical inputs / DL-Bus / outputs
    cv.Optional(CONF_SDO_POLL_INTERVAL, default=60): cv.int_range(min=0),
    # Publish-on-change for CAN channel sensors
    cv.Optional("channel_delta",     default=0.0): cv.float_range(min=0),
    cv.Optional("channel_heartbeat", default=0):   cv.int_range(min=0),
    # Explicit sensor declarations (compile-time, SDO-polled)
    cv.Optional(CONF_PHYSICAL_INPUTS, default=[]): cv.ensure_list(SDO_INPUT_SCHEMA),
    cv.Optional(CONF_DL_BUS,          default=[]): cv.ensure_list(SDO_DLBUS_SCHEMA),
    cv.Optional(CONF_OUTPUTS,         default=[]): cv.ensure_list(SDO_OUTPUT_SCHEMA),
    # CAN network variable channels
    cv.Optional(CONF_CHANNELS,         default=[]): cv.ensure_list(CHANNEL_SCHEMA),
    cv.Optional(CONF_DIGITAL_CHANNELS, default=[]): cv.ensure_list(DIGITAL_CHANNEL_SCHEMA),
    # Discovery text_sensors — split by section to stay under ESPHome's ~255-byte API limit
    cv.Optional(CONF_DISCOVERY_INPUTS): cv.All(
        lambda v: {CONF_NAME: "UVR Discovery Inputs"} if v is True else v,
        text_sensor.text_sensor_schema(entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    ),
    cv.Optional(CONF_DISCOVERY_DL_BUS): cv.All(
        lambda v: {CONF_NAME: "UVR Discovery DL-Bus"} if v is True else v,
        text_sensor.text_sensor_schema(entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    ),
    cv.Optional(CONF_DISCOVERY_OUTPUTS): cv.All(
        lambda v: {CONF_NAME: "UVR Discovery Outputs"} if v is True else v,
        text_sensor.text_sensor_schema(entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    ),
    # Diagnostic sensors
    cv.Optional(CONF_NODE_FRAMES): cv.All(
        lambda v: {CONF_NAME: "CAN Node1 Frames"} if v is True else v,
        sensor.sensor_schema(accuracy_decimals=0, state_class=STATE_CLASS_TOTAL_INCREASING,
                             entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    ),
    cv.Optional(CONF_CHANNEL_UPDATES): cv.All(
        lambda v: {CONF_NAME: "CAN Kanal-Updates"} if v is True else v,
        sensor.sensor_schema(accuracy_decimals=0, state_class=STATE_CLASS_TOTAL_INCREASING,
                             entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    ),
    cv.Optional(CONF_DATA_AGE): cv.All(
        lambda v: {CONF_NAME: "CAN Daten-Alter"} if v is True else v,
        sensor.sensor_schema(unit_of_measurement=UNIT_SECOND, device_class=DEVICE_CLASS_DURATION,
                             accuracy_decimals=0, state_class=STATE_CLASS_MEASUREMENT,
                             entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    ),
    cv.Optional(CONF_NODE1_CONNECTED): cv.All(
        lambda v: {CONF_NAME: "UVR16x2 Verbunden"} if v is True else v,
        binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_CONNECTIVITY,
                                           entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    ),
    cv.Optional(CONF_CMI_CONNECTED): cv.All(
        lambda v: {CONF_NAME: "CMI Verbunden"} if v is True else v,
        binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_CONNECTIVITY,
                                           entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    ),
    cv.Optional(CONF_LAST_NODE_FRAME): cv.All(
        lambda v: {CONF_NAME: "CAN Node1 Letzter Frame"} if v is True else v,
        text_sensor.text_sensor_schema(entity_category=ENTITY_CATEGORY_DIAGNOSTIC),
    ),
}).extend(cv.polling_component_schema("10s"))


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    canbus_comp = await cg.get_variable(config[CONF_CANBUS_ID])
    cg.add(var.set_canbus(canbus_comp))
    cg.add(var.set_node_id(config[CONF_NODE_ID]))
    cg.add(var.set_cmi_id(config[CONF_CMI_ID]))
    cg.add(var.set_debug(config[CONF_DEBUG]))
    cg.add(var.set_sdo_sniff(config[CONF_SDO_SNIFF]))
    cg.add(var.set_cmi_timeout(config[CONF_CMI_TIMEOUT]))
    cg.add(var.set_node1_timeout(config[CONF_NODE1_TIMEOUT]))
    cg.add(var.set_mpdo_interval(config[CONF_MPDO_INTERVAL]))
    cg.add(var.set_sdo_poll_interval(config[CONF_SDO_POLL_INTERVAL]))
    cg.add(var.set_channel_delta(config["channel_delta"]))
    cg.add(var.set_channel_heartbeat(config["channel_heartbeat"]))

    # SDO sensor targets (physical inputs, DL-Bus, outputs)
    for inp in config.get(CONF_PHYSICAL_INPUTS, []):
        sens = await sensor.new_sensor(inp)
        cg.add(var.add_sdo_target(0x2050, inp[CONF_INPUT] - 1, sens))
    for bus in config.get(CONF_DL_BUS, []):
        sens = await sensor.new_sensor(bus)
        cg.add(var.add_sdo_target(0x2150, bus[CONF_BUS] - 1, sens))
    for out in config.get(CONF_OUTPUTS, []):
        sens = await sensor.new_sensor(out)
        cg.add(var.add_sdo_target(0x20D0, out[CONF_OUTPUT] - 1, sens))

    # CAN network variable channels
    for ch in config.get(CONF_CHANNELS, []):
        sens = await sensor.new_sensor(ch)
        cg.add(var.register_channel(ch[CONF_CHANNEL], sens))
    for ch in config.get(CONF_DIGITAL_CHANNELS, []):
        sens = await binary_sensor.new_binary_sensor(ch)
        cg.add(var.register_digital_channel(ch[CONF_CHANNEL], sens))

    # Discovery text_sensors
    if CONF_DISCOVERY_INPUTS in config:
        sens = await text_sensor.new_text_sensor(config[CONF_DISCOVERY_INPUTS])
        cg.add(var.set_discovery_inputs_sensor(sens))
    if CONF_DISCOVERY_DL_BUS in config:
        sens = await text_sensor.new_text_sensor(config[CONF_DISCOVERY_DL_BUS])
        cg.add(var.set_discovery_dl_sensor(sens))
    if CONF_DISCOVERY_OUTPUTS in config:
        sens = await text_sensor.new_text_sensor(config[CONF_DISCOVERY_OUTPUTS])
        cg.add(var.set_discovery_outputs_sensor(sens))

    # Diagnostic sensors
    if CONF_NODE_FRAMES in config:
        sens = await sensor.new_sensor(config[CONF_NODE_FRAMES])
        cg.add(var.set_node_frames_sensor(sens))
    if CONF_CHANNEL_UPDATES in config:
        sens = await sensor.new_sensor(config[CONF_CHANNEL_UPDATES])
        cg.add(var.set_channel_updates_sensor(sens))
    if CONF_DATA_AGE in config:
        sens = await sensor.new_sensor(config[CONF_DATA_AGE])
        cg.add(var.set_data_age_sensor(sens))
    if CONF_NODE1_CONNECTED in config:
        sens = await binary_sensor.new_binary_sensor(config[CONF_NODE1_CONNECTED])
        cg.add(var.set_node1_connected_sensor(sens))
    if CONF_CMI_CONNECTED in config:
        sens = await binary_sensor.new_binary_sensor(config[CONF_CMI_CONNECTED])
        cg.add(var.set_cmi_connected_sensor(sens))
    if CONF_LAST_NODE_FRAME in config:
        sens = await text_sensor.new_text_sensor(config[CONF_LAST_NODE_FRAME])
        cg.add(var.set_last_node_frame_sensor(sens))
