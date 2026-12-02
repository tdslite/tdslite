/**
 * ____________________________________________________
 * The SQL Server worker of the ESPHome sql_server component
 *
 * ESPHome runs all components in one loop, which must not
 * block. tdslite waits for each response, so the queries
 * run here instead: a thread that owns the connection and
 * works through a bounded queue of requests. It connects
 * on demand, and reconnects with a backoff when the
 * connection drops.
 *
 * This file doesn't depend on ESPHome, so it can be tested
 * on a desktop against a real server (see
 * extras/esphome/test/sql_worker_test.cpp).
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#pragma once

// ESPHome defines PROGMEM outside Arduino too, without the functions that
// read from it (memcpy_P, pgm_read_byte_near). The component doesn't need
// tdslite's flash strings.
#ifndef TDSL_FORCE_DISABLE_PROGMEM_STRING_VIEW
#define TDSL_FORCE_DISABLE_PROGMEM_STRING_VIEW
#endif

#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace tdsl_esphome {

/// A query parameter: @p0, @p1, ... in the query text, in order
struct sql_value {
    enum class kind : uint8_t
    {
        real,    // sql_parameter_float4 (REAL)
        integer, // sql_parameter_bigint (BIGINT)
        boolean, // sql_parameter_bit (BIT)
        text,    // sql_parameter_varchar (VARCHAR)
    };

    kind type{kind::integer};
    float real_value{0};
    int64_t int_value{0};
    std::string text_value;

    static sql_value real(float v) {
        sql_value r;
        r.type       = kind::real;
        r.real_value = v;
        return r;
    }
    static sql_value integer(int64_t v) {
        sql_value r;
        r.type      = kind::integer;
        r.int_value = v;
        return r;
    }
    static sql_value boolean(bool v) {
        sql_value r;
        r.type      = kind::boolean;
        r.int_value = v ? 1 : 0;
        return r;
    }
    static sql_value text(std::string v) {
        sql_value r;
        r.type       = kind::text;
        r.text_value = std::move(v);
        return r;
    }
};

struct sql_request {
    std::string query;
    std::vector<sql_value> params;
};

struct sql_settings {
    std::string host;
    uint16_t port = 1433;
    std::string database;
    std::string username;
    std::string password;
    std::string app_name = "esphome";
    /// Requests waiting beyond this are dropped, the oldest first
    size_t queue_size = 16;
    uint32_t connect_timeout_ms = 5000;
    uint32_t io_timeout_ms      = 10000;
    /// Waits between failed connection attempts: doubled after each
    /// failure, from min to max
    uint32_t reconnect_min_ms = 2000;
    uint32_t reconnect_max_ms = 60000;
};

/// Counters, for diagnostics
struct sql_stats {
    uint32_t succeeded = 0;
    uint32_t failed    = 0; // server errors, requests tdslite rejected, and
                            // requests given up after losing the connection
    uint32_t dropped   = 0; // queue full, or a parameter SQL Server can't store
    uint32_t reconnects = 0;
};

enum class log_level : uint8_t
{
    error,
    warning,
    info,
    debug,
};

class sql_worker {
public:
    /// Called from the worker thread
    using log_fn = std::function<void(log_level, const std::string &)>;

    sql_worker(sql_settings settings, log_fn log) :
        settings_(std::move(settings)), log_(std::move(log)) {}

    sql_worker(const sql_worker &)             = delete;
    sql_worker & operator=(const sql_worker &) = delete;

    ~sql_worker() {
        stop();
    }

    /// Starts the worker thread. On ESP32, set the thread's stack size
    /// first (esp_pthread_set_cfg).
    void start() {
        std::lock_guard<std::mutex> lock{mutex_};
        if (thread_.joinable()) {
            return;
        }
        running_ = true;
        thread_  = std::thread{[this] { run(); }};
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lock{mutex_};
            running_ = false;
        }
        wake_.notify_all();
        if (thread_.joinable()) {
            thread_.join();
        }
    }

    /// Queues a request; returns at once. Thread-safe.
    void submit(sql_request request) {
        for (size_t i = 0; i < request.params.size(); i++) {
            const sql_value & p = request.params [i];
            if (p.type == sql_value::kind::real && not std::isfinite(p.real_value)) {
                // e.g. a sensor without a reading. SQL Server can't store
                // NaN or infinity, and would reject the whole request.
                std::lock_guard<std::mutex> lock{mutex_};
                stats_.dropped++;
                log(log_level::warning, "Parameter @p" + std::to_string(i) +
                                            " is not a number (NaN or infinity); request skipped");
                return;
            }
        }
        {
            std::lock_guard<std::mutex> lock{mutex_};
            if (queue_.size() >= settings_.queue_size) {
                queue_.pop_front();
                stats_.dropped++;
                log(log_level::warning, "Queue full (" + std::to_string(settings_.queue_size) +
                                            " requests): dropped the oldest");
            }
            queue_.push_back(std::move(request));
        }
        wake_.notify_one();
    }

    sql_stats stats() const {
        std::lock_guard<std::mutex> lock{mutex_};
        return stats_;
    }

    bool is_connected() const {
        std::lock_guard<std::mutex> lock{mutex_};
        return connected_;
    }

    size_t queued() const {
        std::lock_guard<std::mutex> lock{mutex_};
        return queue_.size();
    }

    /// Waits until the queue is empty and the last request is done.
    /// For tests; don't call it from ESPHome's loop.
    bool wait_idle(uint32_t timeout_ms) {
        std::unique_lock<std::mutex> lock{mutex_};
        return idle_.wait_for(lock, std::chrono::milliseconds{timeout_ms},
                              [this] { return queue_.empty() && not busy_; });
    }

private:
    void log(log_level level, const std::string & message) const {
        if (log_) {
            log_(level, message);
        }
    }

    static tdsl::string_view view(const std::string & s) {
        return tdsl::string_view{s.data(), static_cast<tdsl::uint32_t>(s.size())};
    }

    static void on_server_message(void * self, const tdsl::tds_info_token & token) noexcept {
        auto & w = *static_cast<sql_worker *>(self);
        if (not token.is_error()) {
            return;
        }
        w.server_errors_++;
        // The message text is UTF-16; keep the ASCII part for the log
        std::string text;
        for (const char16_t c : token.msgtext) {
            text += c < 0x80 ? static_cast<char>(c) : '?';
        }
        w.log(log_level::error, "SQL Server error " + std::to_string(token.number) + ": " + text);
    }

    bool connect() {
        driver_.network().set_socket_timeouts(settings_.connect_timeout_ms,
                                              settings_.io_timeout_ms);
        driver_.set_info_callback(&on_server_message, this);

        tdsl::socket_driver::connection_parameters params;
        params.server_name         = view(settings_.host);
        params.port                = settings_.port;
        params.db_name             = view(settings_.database);
        params.user_name           = view(settings_.username);
        params.password            = view(settings_.password);
        params.app_name            = view(settings_.app_name);
        params.packet_size         = 4096;
        params.conn_retry_count    = 1;
        params.conn_retry_delay_ms = 0;
        const auto result          = driver_.connect(params);
        if (not(result == tdsl::socket_driver::e_driver_error_code::success)) {
            log(log_level::warning, "Could not connect to " + settings_.host + ":" +
                                        std::to_string(settings_.port) + " (error " +
                                        std::to_string(static_cast<int>(result)) + ")");
            return false;
        }
        log(log_level::info, "Connected to " + settings_.host + ", database " +
                                 (settings_.database.empty() ? "(default)" : settings_.database));
        return true;
    }

    enum class outcome
    {
        succeeded,
        failed,
        connection_lost,
    };

    outcome execute(const sql_request & request) {
        server_errors_ = 0;
        if (request.params.empty()) {
            const auto r = driver_.execute_query(view(request.query));
            if (r.network_error) {
                return outcome::connection_lost;
            }
            return (r && server_errors_ == 0) ? outcome::succeeded : outcome::failed;
        }

        // The bindings point at the parameter objects, so these must not
        // move once bound: reserve the vectors first.
        const size_t n = request.params.size();
        std::vector<tdsl::sql_parameter_float4> reals;
        std::vector<tdsl::sql_parameter_bigint> integers;
        std::vector<tdsl::sql_parameter_bit> booleans;
        std::vector<tdsl::sql_parameter_varchar> texts;
        reals.reserve(n);
        integers.reserve(n);
        booleans.reserve(n);
        texts.reserve(n);
        std::vector<tdsl::sql_parameter_binding> bindings;
        bindings.reserve(n);
        for (const sql_value & p : request.params) {
            switch (p.type) {
                case sql_value::kind::real:
                    reals.emplace_back(p.real_value);
                    bindings.push_back(reals.back());
                    break;
                case sql_value::kind::integer:
                    integers.emplace_back(p.int_value);
                    bindings.push_back(integers.back());
                    break;
                case sql_value::kind::boolean:
                    booleans.emplace_back(static_cast<tdsl::uint8_t>(p.int_value));
                    bindings.push_back(booleans.back());
                    break;
                case sql_value::kind::text:
                    texts.emplace_back(view(p.text_value));
                    bindings.push_back(texts.back());
                    break;
            }
        }
        const auto r = driver_.execute_rpc(
            view(request.query),
            tdsl::span<tdsl::sql_parameter_binding>{bindings.data(),
                                                    static_cast<tdsl::uint32_t>(n)});
        if (r) {
            // With SET NOCOUNT ON, some errors in a procedure come with a
            // successful result; the info callback has seen them
            return server_errors_ == 0 ? outcome::succeeded : outcome::failed;
        }
        if (r.error() == tdsl::detail::e_rpc_error_code::network_error) {
            return outcome::connection_lost;
        }
        if (not(r.error() == tdsl::detail::e_rpc_error_code::server_error)) {
            log(log_level::error,
                "Request rejected by tdslite (error " +
                    std::to_string(static_cast<int>(r.error())) +
                    "): e.g. too large for the network buffer, or a text parameter too long");
        }
        return outcome::failed;
    }

    /// Sleeps up to `ms`, waking early when stopped
    void pause(uint32_t ms) {
        std::unique_lock<std::mutex> lock{mutex_};
        wake_.wait_for(lock, std::chrono::milliseconds{ms}, [this] { return not running_; });
    }

    /// Lost connections in a row, while sending the same request, before
    /// the request is given up: it may be what breaks the connection
    static constexpr int max_attempts = 3;

    void run() {
        uint32_t backoff = settings_.reconnect_min_ms;
        // The request being sent. It's off the queue, so that a full queue
        // drops waiting requests, never this one.
        sql_request request;
        bool have_request = false;
        int attempts      = 0;
        for (;;) {
            {
                std::unique_lock<std::mutex> lock{mutex_};
                if (not have_request) {
                    busy_ = false;
                    if (queue_.empty()) {
                        idle_.notify_all();
                    }
                    wake_.wait(lock, [this] { return not running_ || not queue_.empty(); });
                }
                if (not running_) {
                    return;
                }
                if (not have_request) {
                    request = std::move(queue_.front());
                    queue_.pop_front();
                    busy_        = true;
                    have_request = true;
                    attempts     = 0;
                }
            }

            if (not is_connected_unlocked()) {
                if (not connect()) {
                    pause(backoff);
                    backoff = backoff * 2 > settings_.reconnect_max_ms ? settings_.reconnect_max_ms
                                                                       : backoff * 2;
                    continue;
                }
                set_connected(true);
                backoff = settings_.reconnect_min_ms;
            }

            const outcome result = execute(request);
            if (result == outcome::connection_lost) {
                set_connected(false);
                {
                    std::lock_guard<std::mutex> lock{mutex_};
                    stats_.reconnects++;
                }
                if (++attempts < max_attempts) {
                    // The server may or may not have run it. Reconnect,
                    // and send it again.
                    log(log_level::warning, "Connection lost; reconnecting");
                    continue;
                }
                log(log_level::error, "Connection lost " + std::to_string(max_attempts) +
                                          " times sending the same request; request skipped");
            }

            std::lock_guard<std::mutex> lock{mutex_};
            have_request = false;
            if (result == outcome::succeeded) {
                stats_.succeeded++;
            } else {
                stats_.failed++;
            }
        }
    }

    bool is_connected_unlocked() const {
        std::lock_guard<std::mutex> lock{mutex_};
        return connected_;
    }

    void set_connected(bool v) {
        std::lock_guard<std::mutex> lock{mutex_};
        connected_ = v;
    }

    sql_settings settings_;
    log_fn log_;

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable idle_;
    std::deque<sql_request> queue_;
    sql_stats stats_;
    bool running_   = false;
    bool busy_      = false;
    bool connected_ = false;
    std::thread thread_;

    // Only used by the worker thread
    int server_errors_ = 0;
    tdsl::uint8_t net_buf_ [4096] = {};
    tdsl::socket_driver driver_{net_buf_};
};

} // namespace tdsl_esphome
