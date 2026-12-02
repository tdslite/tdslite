# ____________________________________________________
# sql_server sensor: runs a query on an interval, and
# publishes a column of its first row.
#
# SPDX-License-Identifier:    MIT
# ____________________________________________________

from esphome.components import sensor
import esphome.codegen as cg

from . import polling_query_schema, setup_polling_query, sql_server_ns

DEPENDENCIES = ["sql_server"]

SQLServerSensor = sql_server_ns.class_("SQLServerSensor", sensor.Sensor, cg.PollingComponent)

CONFIG_SCHEMA = sensor.sensor_schema(SQLServerSensor).extend(polling_query_schema("60s"))


async def to_code(config):
    var = await sensor.new_sensor(config)
    await setup_polling_query(var, config)
