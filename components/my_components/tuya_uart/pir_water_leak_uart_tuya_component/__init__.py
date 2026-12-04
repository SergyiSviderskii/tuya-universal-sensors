# PIR and Water-Leak Sensor Component for Tuya Low-Power MCU (TYWE3S / CBU)

import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import uart, binary_sensor, sensor, text_sensor
from esphome.const import CONF_ID

DEPENDENCIES = ["uart"]

pir_water_leak_uart_tuya_component_ns = cg.esphome_ns.namespace(
    "pir_water_leak_uart_tuya_component"
)
TuComponent = pir_water_leak_uart_tuya_component_ns.class_(
    "TuComponent", cg.Component, uart.UARTDevice
)

# YAML configuration keys
CONF_PIR_LEAK_SENSOR = "pir_leak_sensor"
CONF_PIR_LEAK_BATTERY = "pir_leak_battery"
CONF_PIR_TIME_SENSOR = "pir_time_sensor"
CONF_PIR_SENSITIVITY_SENSOR = "pir_sensitivity_sensor"

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(TuComponent),
            cv.Required(CONF_PIR_LEAK_SENSOR): cv.use_id(binary_sensor.BinarySensor),
            cv.Required(CONF_PIR_LEAK_BATTERY): cv.use_id(sensor.Sensor),
            cv.Optional(CONF_PIR_TIME_SENSOR): cv.use_id(text_sensor.TextSensor),
            cv.Optional(CONF_PIR_SENSITIVITY_SENSOR): cv.use_id(text_sensor.TextSensor),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA)
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)

    sens = await cg.get_variable(config[CONF_PIR_LEAK_SENSOR])
    cg.add(var.set_pir_leak_binary_sensor(sens))

    bat_sens = await cg.get_variable(config[CONF_PIR_LEAK_BATTERY])
    cg.add(var.set_pir_leak_battery(bat_sens))

    if CONF_PIR_TIME_SENSOR in config:
        ts_time = await cg.get_variable(config[CONF_PIR_TIME_SENSOR])
        cg.add(var.set_pir_time_sensor(ts_time))

    if CONF_PIR_SENSITIVITY_SENSOR in config:
        ts_sens = await cg.get_variable(config[CONF_PIR_SENSITIVITY_SENSOR])
        cg.add(var.set_pir_sensitivity_sensor(ts_sens))
