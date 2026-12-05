/**
 * ____________________________________________________
 * ESPHome sql_server component: sensor, text_sensor and
 * binary_sensor platforms. Each runs a query on an
 * interval, and publishes a column of its first row.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#pragma once

#include "esphome/core/defines.h"
#include "esphome/core/log.h"

#include "sql_server.h"

#ifdef USE_SENSOR
#include "esphome/components/sensor/sensor.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "esphome/components/text_sensor/text_sensor.h"
#endif
#ifdef USE_BINARY_SENSOR
#include "esphome/components/binary_sensor/binary_sensor.h"
#endif

namespace esphome {
namespace sql_server {

/// Runs `query` on each update; one at a time
class SQLServerPollingQuery : public PollingComponent {
public:
    void set_parent(SQLServerComponent * v) {
        parent_ = v;
    }
    void set_query(const std::string & v) {
        query_ = v;
    }
    void set_column(size_t v) {
        column_ = v;
    }

    void update() override {
        if (pending_) {
            // The previous one is still waiting for the server
            ESP_LOGD("sql_server", "'%s': the previous query isn't done; skipped",
                     LOG_STR_ARG(this->log_name()));
            return;
        }
        pending_ = true;
        sql_request request;
        request.query = query_;
        // A query of a sensor only reads, so it can safely run again. It
        // shouldn't wait for the server, though: the sensor would keep
        // showing an old value.
        request.resend_if_lost      = true;
        request.wait_for_connection = false;
        parent_->submit(std::move(request), [this](const SQLResult & result) {
            pending_ = false;
            if (not result.ok) {
                // The same error again (e.g. "Not connected" on every
                // update while the network is down): at debug level only
                if (result.error != last_error_) {
                    ESP_LOGW("sql_server", "'%s': %s", LOG_STR_ARG(this->log_name()),
                             result.error.c_str());
                    last_error_ = result.error;
                } else {
                    ESP_LOGD("sql_server", "'%s': %s", LOG_STR_ARG(this->log_name()),
                             result.error.c_str());
                }
                this->status_set_warning();
            } else {
                last_error_.clear();
                this->status_clear_warning();
            }
            this->publish(result);
        });
    }

    float get_setup_priority() const override {
        return setup_priority::AFTER_WIFI;
    }

protected:
    virtual const LogString * log_name() const = 0;
    /// On errors too: then result.ok is false and the row is empty
    virtual void publish(const SQLResult & result) = 0;

    SQLServerComponent * parent_{nullptr};
    std::string query_;
    size_t column_{0};
    bool pending_{false};
    std::string last_error_;
};

#ifdef USE_SENSOR
/// A number; unknown (NaN) for NULL, no rows, or an error
class SQLServerSensor : public sensor::Sensor, public SQLServerPollingQuery {
public:
    void dump_config() override;

protected:
    const LogString * log_name() const override {
        return this->get_log_name();
    }
    void publish(const SQLResult & result) override {
        // A failed request can still have a row, e.g. SELECT 42; THROW ...
        this->publish_state(result.ok ? result.get_float(column_) : NAN);
    }
};
#endif

#ifdef USE_TEXT_SENSOR
/// Text, or a number written out; kept as it was for NULL, no rows, or
/// an error
class SQLServerTextSensor : public text_sensor::TextSensor, public SQLServerPollingQuery {
public:
    void dump_config() override;

protected:
    const LogString * log_name() const override {
        return this->get_log_name();
    }
    void publish(const SQLResult & result) override {
        if (result.ok && not result.is_null(column_)) {
            this->publish_state(result.get_string(column_));
        }
    }
};
#endif

#ifdef USE_BINARY_SENSOR
/// On for non-zero numbers and "1" or "true"; unknown for NULL, no rows,
/// or an error
class SQLServerBinarySensor : public binary_sensor::BinarySensor, public SQLServerPollingQuery {
public:
    void dump_config() override;

protected:
    const LogString * log_name() const override {
        return this->get_log_name();
    }
    void publish(const SQLResult & result) override {
        if (result.ok && not result.is_null(column_)) {
            this->publish_state(result.get_bool(column_));
        } else {
            this->invalidate_state();
        }
    }
};
#endif

} // namespace sql_server
} // namespace esphome
