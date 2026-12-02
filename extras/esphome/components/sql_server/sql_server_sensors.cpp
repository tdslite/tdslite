/**
 * ____________________________________________________
 * ESPHome sql_server component: the sensor platforms
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include "sql_server_sensors.h"

namespace esphome {
namespace sql_server {

static const char * const TAG = "sql_server";

#ifdef USE_SENSOR
void SQLServerSensor::dump_config() {
    LOG_SENSOR("", "SQL Server sensor", this);
    ESP_LOGCONFIG(TAG, "  Query: %s", query_.c_str());
}
#endif

#ifdef USE_TEXT_SENSOR
void SQLServerTextSensor::dump_config() {
    LOG_TEXT_SENSOR("", "SQL Server text sensor", this);
    ESP_LOGCONFIG(TAG, "  Query: %s", query_.c_str());
}
#endif

#ifdef USE_BINARY_SENSOR
void SQLServerBinarySensor::dump_config() {
    LOG_BINARY_SENSOR("", "SQL Server binary sensor", this);
    ESP_LOGCONFIG(TAG, "  Query: %s", query_.c_str());
}
#endif

} // namespace sql_server
} // namespace esphome
