/**
 * ____________________________________________________
 * ESPHome sql_server component: sends queries and stored
 * procedure calls to Microsoft SQL Server, using tdslite.
 *
 * The queries run on a thread of their own (see
 * sql_worker.h), so they never hold up ESPHome's loop.
 *
 * Docs: https://tdslite.github.io/tdslite/latest/how-to/esphome/
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#pragma once

#include "esphome/core/automation.h"
#include "esphome/core/component.h"

#include "sql_worker.h"

#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

namespace esphome {
namespace sql_server {

using tdsl_esphome::sql_request;
using tdsl_esphome::sql_value;

/// Picks the SQL type from the C++ type of a parameter
inline sql_value to_sql_value(bool v) {
    return sql_value::boolean(v);
}
inline sql_value to_sql_value(float v) {
    return sql_value::real(v);
}
inline sql_value to_sql_value(double v) {
    return sql_value::real(static_cast<float>(v));
}
inline sql_value to_sql_value(const std::string & v) {
    return sql_value::text(v);
}
inline sql_value to_sql_value(const char * v) {
    return sql_value::text(v == nullptr ? std::string{} : std::string{v});
}
template <typename T,
          typename std::enable_if<std::is_integral<T>::value && !std::is_same<T, bool>::value,
                                  int>::type = 0>
inline sql_value to_sql_value(T v) {
    return sql_value::integer(static_cast<int64_t>(v));
}

class SQLServerComponent : public Component {
public:
    void set_host(const std::string & v) {
        settings_.host = v;
    }
    void set_port(uint16_t v) {
        settings_.port = v;
    }
    void set_database(const std::string & v) {
        settings_.database = v;
    }
    void set_username(const std::string & v) {
        settings_.username = v;
    }
    void set_password(const std::string & v) {
        settings_.password = v;
    }
    void set_app_name(const std::string & v) {
        settings_.app_name = v;
    }
    void set_queue_size(size_t v) {
        settings_.queue_size = v;
    }

    void setup() override;
    void dump_config() override;
    void on_shutdown() override;
    float get_setup_priority() const override {
        return setup_priority::AFTER_WIFI;
    }

    /// Queues a request for the worker thread; returns at once
    void submit(sql_request request);

    bool is_connected() const {
        return worker_ != nullptr && worker_->is_connected();
    }

protected:
    tdsl_esphome::sql_settings settings_;
    std::unique_ptr<tdsl_esphome::sql_worker> worker_;
};

template <typename... Ts>
class ExecuteAction : public Action<Ts...> {
public:
    explicit ExecuteAction(SQLServerComponent * parent) : parent_(parent) {}

    TEMPLATABLE_VALUE(std::string, query)

    /// A parameter computed by a lambda, at the time the action runs
    template <typename F>
    void add_param(F f) {
        params_.push_back([f](const Ts &... x) { return to_sql_value(f(x...)); });
    }

    /// A parameter that never changes
    void add_constant(sql_value v) {
        params_.push_back([v](const Ts &...) { return v; });
    }

    void play(const Ts &... x) override {
        sql_request request;
        request.query = this->query_.value(x...);
        request.params.reserve(params_.size());
        for (const auto & p : params_) {
            request.params.push_back(p(x...));
        }
        parent_->submit(std::move(request));
    }

protected:
    SQLServerComponent * parent_;
    std::vector<std::function<sql_value(const Ts &...)>> params_;
};

template <typename... Ts>
class IsConnectedCondition : public Condition<Ts...> {
public:
    explicit IsConnectedCondition(SQLServerComponent * parent) : parent_(parent) {}
    bool check(const Ts &...) override {
        return parent_->is_connected();
    }

protected:
    SQLServerComponent * parent_;
};

} // namespace sql_server
} // namespace esphome
