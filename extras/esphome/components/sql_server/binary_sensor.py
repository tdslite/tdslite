# ____________________________________________________
# sql_server binary_sensor: runs a query on an interval, and
# publishes a column of its first row.
#
# SPDX-License-Identifier:    MIT
# ____________________________________________________

from esphome.components import binary_sensor
import esphome.codegen as cg

from . import polling_query_schema, setup_polling_query, sql_server_ns

DEPENDENCIES = ["sql_server"]

SQLServerBinarySensor = sql_server_ns.class_("SQLServerBinarySensor", binary_sensor.BinarySensor, cg.PollingComponent)

CONFIG_SCHEMA = binary_sensor.binary_sensor_schema(SQLServerBinarySensor).extend(polling_query_schema("60s"))


async def to_code(config):
    var = await binary_sensor.new_binary_sensor(config)
    await setup_polling_query(var, config)
