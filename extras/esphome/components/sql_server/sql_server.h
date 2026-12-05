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
#ifdef USE_SQL_SERVER_TLS
#include <tdslite-net/esp-idf/tdsl_netimpl_esp_tls.hpp>
#endif

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <tuple>
#include <string>
#include <type_traits>
#include <vector>

namespace esphome {
namespace sql_server {

using tdsl_esphome::sql_request;
using tdsl_esphome::sql_value;
/// What `on_result`, `on_error` and the lambdas see as `result`
using SQLResult       = tdsl_esphome::sql_result;
using result_callback = std::function<void(const SQLResult &)>;

/// Picks the SQL type from the C++ type of a parameter
inline sql_value to_sql_value(bool v) {
    return sql_value::boolean(v);
}
inline sql_value to_sql_value(float v) {
    return sql_value::real(v);
}
inline sql_value to_sql_value(double v) {
    return sql_value::real8(v);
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
    // Only an unsigned 64-bit value can be beyond BIGINT's range
    if (std::is_unsigned<T>::value && sizeof(T) >= sizeof(int64_t) &&
        static_cast<uint64_t>(v) > static_cast<uint64_t>(INT64_MAX)) {
        return sql_value::invalid("is beyond BIGINT's range");
    }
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

    void set_max_text_size(size_t v) {
        settings_.max_text_size = v;
    }
    void set_connect_timeout(uint32_t ms) {
        settings_.connect_timeout_ms = ms;
    }
    void set_response_timeout(uint32_t ms) {
        settings_.io_timeout_ms = ms;
    }
    /// TLS (TDS 8.0 strict mode): trust these CA certificates (PEM)
    void set_tls_ca_certificate(const std::string & v) {
        tls_ = true;
        tls_ca_pem_ = v;
    }
    /// TLS: trust the public CAs of ESP-IDF's certificate bundle
    void set_tls_use_certificate_bundle(bool v) {
        tls_ = true;
        tls_use_bundle_ = v;
    }
    /// TLS: the name to check the server's certificate against
    void set_tls_server_name(const std::string & v) {
        tls_server_name_ = v;
    }

    void setup() override;
    void loop() override;
    void dump_config() override;
    void on_shutdown() override;
    float get_setup_priority() const override {
        return setup_priority::AFTER_WIFI;
    }

    /// Queues a request for the worker thread; returns at once. `done`,
    /// if given, runs later in ESPHome's loop, with the result.
    void submit(sql_request request, result_callback done = nullptr);

    bool is_connected() const {
        return worker_ != nullptr && worker_->is_connected();
    }

protected:
    /// From any thread: hands a result to loop()
    void complete(result_callback done, SQLResult && result);

    tdsl_esphome::sql_settings settings_;
    std::unique_ptr<tdsl_esphome::sql_worker_base> worker_;
    bool tls_{false};
    bool tls_use_bundle_{false};
    std::string tls_ca_pem_;
    std::string tls_server_name_;

    struct completion {
        result_callback done;
        SQLResult result;
    };
    std::mutex completions_mutex_;
    std::vector<completion> completions_;
    std::atomic<bool> has_completions_{false};
    bool network_up_{false};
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

    // The result is passed by value: the actions of on_result may keep it
    // (e.g. after a delay), and so may a nested sql_server.execute
    Trigger<SQLResult, Ts...> * get_result_trigger() {
        return &result_trigger_;
    }
    Trigger<SQLResult, Ts...> * get_error_trigger() {
        return &error_trigger_;
    }
    /// Set when the action has on_result or on_error
    void set_wants_result(bool v) {
        wants_result_ = v;
    }
    void set_retry(bool v) {
        retry_ = v;
    }
    void set_wait_for_connection(bool v) {
        wait_for_connection_ = v;
    }

    void play(const Ts &... x) override {
        sql_request request;
        request.query               = this->query_.value(x...);
        request.resend_if_lost      = retry_;
        request.wait_for_connection = wait_for_connection_;
        request.params.reserve(params_.size());
        for (const auto & p : params_) {
            request.params.push_back(p(x...));
        }
        if (not wants_result_) {
            parent_->submit(std::move(request));
            return;
        }
        // The triggers run later: keep copies of the action's arguments.
        // Copies, also of those passed by reference, which may be gone by
        // then (e.g. the result of an enclosing sql_server.execute).
        std::tuple<typename std::decay<Ts>::type...> args{x...};
        parent_->submit(std::move(request), [this, args](const SQLResult & result) {
            std::apply(
                [this, &result](const Ts &... a) {
                    (result.ok ? result_trigger_ : error_trigger_).trigger(result, a...);
                },
                args);
        });
    }

protected:
    SQLServerComponent * parent_;
    std::vector<std::function<sql_value(const Ts &...)>> params_;
    bool wants_result_{false};
    bool retry_{false};
    bool wait_for_connection_{true};
    Trigger<SQLResult, Ts...> result_trigger_;
    Trigger<SQLResult, Ts...> error_trigger_;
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
