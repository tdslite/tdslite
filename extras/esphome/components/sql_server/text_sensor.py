# ____________________________________________________
# sql_server text_sensor: runs a query on an interval, and
# publishes a column of its first row.
#
# SPDX-License-Identifier:    MIT
# ____________________________________________________

from esphome.components import text_sensor
import esphome.codegen as cg

from . import polling_query_schema, setup_polling_query, sql_server_ns

DEPENDENCIES = ["sql_server"]

SQLServerTextSensor = sql_server_ns.class_("SQLServerTextSensor", text_sensor.TextSensor, cg.PollingComponent)

CONFIG_SCHEMA = text_sensor.text_sensor_schema(SQLServerTextSensor).extend(polling_query_schema("60s"))


async def to_code(config):
    var = await text_sensor.new_text_sensor(config)
    await setup_polling_query(var, config)
