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

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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

/// A value of the first row of a result
struct sql_cell {
    enum class kind : uint8_t
    {
        null,
        integer,     // bit, tinyint, smallint, int, bigint
        real,        // real, float, money, smallmoney
        text,        // char, varchar, nchar, nvarchar, text, ntext (as UTF-8)
        bytes,       // binary, varbinary, uniqueidentifier, ... (as hex text)
        unsupported, // e.g. decimal, datetime: CAST them in the query
    };

    kind type{kind::null};
    int64_t int_value{0};
    double real_value{0};
    std::string text;
};

/// The outcome of a request, and the first row it returned
struct sql_result {
    /// Ran without errors
    bool ok{false};
    /// The first error SQL Server reported (its number), 0 for other errors
    uint32_t error_code{0};
    std::string error;
    /// Rows received, over all result sets
    uint32_t row_count{0};
    /// The first row's values, in column order; empty without rows
    std::vector<sql_cell> row;

    bool has_row() const {
        return not row.empty();
    }
    size_t columns() const {
        return row.size();
    }
    /// NULL, or no such column
    bool is_null(size_t i) const {
        return i >= row.size() || row [i].type == sql_cell::kind::null;
    }
    /// NaN for NULL, text that isn't a number, or no such column
    double get_double(size_t i) const {
        if (i >= row.size()) {
            return NAN;
        }
        const sql_cell & c = row [i];
        switch (c.type) {
            case sql_cell::kind::integer:
                return static_cast<double>(c.int_value);
            case sql_cell::kind::real:
                return c.real_value;
            case sql_cell::kind::text: {
                char * end      = nullptr;
                const double v  = std::strtod(c.text.c_str(), &end);
                return (end != c.text.c_str() && *end == '\0') ? v : NAN;
            }
            default:
                return NAN;
        }
    }
    float get_float(size_t i) const {
        return static_cast<float>(get_double(i));
    }
    /// 0 for NULL, text that isn't a number, or no such column
    int64_t get_int(size_t i) const {
        if (i < row.size() && row [i].type == sql_cell::kind::integer) {
            return row [i].int_value; // exact, also beyond 2^53
        }
        const double v = get_double(i);
        return std::isfinite(v) ? static_cast<int64_t>(std::llround(v)) : 0;
    }
    /// Non-zero numbers, and the text "1" or "true", are true
    bool get_bool(size_t i) const {
        if (i < row.size() && row [i].type == sql_cell::kind::text) {
            const std::string & t = row [i].text;
            return t == "1" || t == "true" || t == "TRUE" || t == "True";
        }
        const double v = get_double(i);
        return std::isfinite(v) && v != 0;
    }
    /// The text, or the number written out; "" for NULL
    std::string get_string(size_t i) const {
        if (i >= row.size()) {
            return {};
        }
        const sql_cell & c = row [i];
        char buf [32];
        switch (c.type) {
            case sql_cell::kind::integer:
                return std::to_string(c.int_value);
            case sql_cell::kind::real:
                std::snprintf(buf, sizeof(buf), "%.15g", c.real_value);
                return buf;
            case sql_cell::kind::text:
            case sql_cell::kind::bytes:
                return c.text;
            default:
                return {};
        }
    }
};

struct sql_request {
    std::string query;
    std::vector<sql_value> params;
    /// Called once the request is done (also when it's dropped or
    /// skipped), from whichever thread finishes it: usually the worker's
    std::function<void(sql_result &&)> on_done;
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
    /// Longer text values of a result are cut to this many bytes
    size_t max_text_size = 255;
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

/// Called from the worker thread
using log_fn = std::function<void(log_level, const std::string &)>;

/// What the component needs of a worker, whichever driver it uses
class sql_worker_base {
public:
    virtual ~sql_worker_base() = default;

    /// Starts the worker thread. On ESP32, set the thread's stack size
    /// first (esp_pthread_set_cfg).
    virtual void start()                         = 0;
    virtual void stop()                          = 0;
    /// Queues a request; returns at once. Thread-safe.
    virtual void submit(sql_request request)     = 0;
    virtual sql_stats stats() const              = 0;
    virtual bool is_connected() const            = 0;
    virtual size_t queued() const                = 0;
    /// Waits until the queue is empty and the last request is done.
    /// For tests; don't call it from ESPHome's loop.
    virtual bool wait_idle(uint32_t timeout_ms) = 0;
};

/// A worker that connects with a tdslite driver: tdsl::socket_driver
/// (plain TCP), or tdsl::esp_tls_driver (TLS, ESP-IDF only)
template <typename Driver>
class basic_sql_worker : public sql_worker_base {
public:
    /// Called before each connection attempt, e.g. to set TLS options
    using network_setup_fn = std::function<void(Driver &)>;

    basic_sql_worker(sql_settings settings, log_fn log, network_setup_fn setup = nullptr) :
        settings_(std::move(settings)), log_(std::move(log)), setup_(std::move(setup)) {}

    basic_sql_worker(const basic_sql_worker &)             = delete;
    basic_sql_worker & operator=(const basic_sql_worker &) = delete;

    ~basic_sql_worker() override {
        stop();
    }

    void start() override {
        std::lock_guard<std::mutex> lock{mutex_};
        if (thread_.joinable()) {
            return;
        }
        running_ = true;
        thread_  = std::thread{[this] { run(); }};
    }

    void stop() override {
        {
            std::lock_guard<std::mutex> lock{mutex_};
            running_ = false;
        }
        wake_.notify_all();
        if (thread_.joinable()) {
            thread_.join();
        }
    }

    void submit(sql_request request) override {
        for (size_t i = 0; i < request.params.size(); i++) {
            const sql_value & p = request.params [i];
            if (p.type == sql_value::kind::real && not std::isfinite(p.real_value)) {
                // e.g. a sensor without a reading. SQL Server can't store
                // NaN or infinity, and would reject the whole request.
                const std::string message =
                    "Parameter @p" + std::to_string(i) + " is not a number (NaN or infinity)";
                {
                    std::lock_guard<std::mutex> lock{mutex_};
                    stats_.dropped++;
                }
                log(log_level::warning, message + "; request skipped");
                fail(request, message);
                return;
            }
        }
        sql_request dropped;
        bool has_dropped = false;
        {
            std::lock_guard<std::mutex> lock{mutex_};
            if (queue_.size() >= settings_.queue_size) {
                dropped = std::move(queue_.front());
                queue_.pop_front();
                has_dropped = true;
                stats_.dropped++;
            }
            queue_.push_back(std::move(request));
        }
        wake_.notify_one();
        if (has_dropped) {
            log(log_level::warning, "Queue full (" + std::to_string(settings_.queue_size) +
                                        " requests): dropped the oldest");
            fail(dropped, "Dropped: the queue was full");
        }
    }

    sql_stats stats() const override {
        std::lock_guard<std::mutex> lock{mutex_};
        return stats_;
    }

    bool is_connected() const override {
        std::lock_guard<std::mutex> lock{mutex_};
        return connected_;
    }

    size_t queued() const override {
        std::lock_guard<std::mutex> lock{mutex_};
        return queue_.size();
    }

    bool wait_idle(uint32_t timeout_ms) override {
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

    /// Completes a request that didn't run
    static void fail(sql_request & request, const std::string & message) {
        if (request.on_done) {
            sql_result r;
            r.error = message;
            request.on_done(std::move(r));
        }
    }

    static void append_utf8(std::string & out, uint32_t cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    /// UTF-16 (as SQL Server sends nvarchar and messages) to UTF-8
    template <typename U16>
    static std::string to_utf8(const U16 & text, size_t max_bytes) {
        std::string out;
        uint32_t high = 0;
        for (const char16_t c : text) {
            uint32_t cp = c;
            if (cp >= 0xD800 && cp < 0xDC00) {
                high = cp;
                continue;
            }
            if (cp >= 0xDC00 && cp < 0xE000) {
                if (high == 0) {
                    continue; // a lone low surrogate
                }
                cp   = 0x10000 + ((high - 0xD800) << 10) + (cp - 0xDC00);
                high = 0;
            } else if (high != 0) {
                high = 0; // a lone high surrogate
            }
            std::string ch;
            append_utf8(ch, cp);
            if (out.size() + ch.size() > max_bytes) {
                break; // cut at a character boundary
            }
            out += ch;
        }
        return out;
    }

    sql_cell convert(const tdsl::tdsl_field & f) const {
        using t = tdsl::detail::e_tds_data_type;
        sql_cell c;
        if (f.is_null()) {
            return c;
        }
        const size_t n = f.size_bytes();
        switch (f.column_info().type) {
            case t::BITTYPE:
            case t::BITNTYPE:
                c.type      = sql_cell::kind::integer;
                c.int_value = f.as<bool>() ? 1 : 0;
                break;
            case t::INT1TYPE:
            case t::INT2TYPE:
            case t::INT4TYPE:
            case t::INT8TYPE:
            case t::INTNTYPE:
                c.type = sql_cell::kind::integer;
                switch (n) {
                    case 1:
                        c.int_value = f.as<tdsl::uint8_t>();
                        break;
                    case 2:
                        c.int_value = f.as<tdsl::int16_t>();
                        break;
                    case 4:
                        c.int_value = f.as<tdsl::int32_t>();
                        break;
                    default:
                        c.int_value = f.as<tdsl::int64_t>();
                        break;
                }
                break;
            case t::FLT4TYPE:
            case t::FLT8TYPE:
            case t::FLTNTYPE:
                c.type = sql_cell::kind::real;
                if (n == 4) {
                    c.real_value = f.as<float>();
                } else {
                    static_assert(sizeof(double) == 8, "float columns need an 8-byte double");
                    c.real_value = f.as<double>();
                }
                break;
            case t::MONEYTYPE:
            case t::MONEY4TYPE:
            case t::MONEYNTYPE: {
                const auto m = f.as<tdsl::sql_money>();
                c.type       = sql_cell::kind::real;
                c.real_value = static_cast<double>(m.integer()) +
                               static_cast<double>(m.fraction()) / 10000.0;
                break;
            }
            case t::BIGCHARTYPE:
            case t::BIGVARCHRTYPE:
            case t::TEXTTYPE: {
                const auto v = f.as<tdsl::char_view>();
                c.type       = sql_cell::kind::text;
                c.text.assign(v.data(), std::min<size_t>(v.size(), settings_.max_text_size));
                break;
            }
            case t::NCHARTYPE:
            case t::NVARCHARTYPE:
            case t::NTEXTTYPE:
                c.type = sql_cell::kind::text;
                c.text = to_utf8(f.as<tdsl::u16le_view>(), settings_.max_text_size);
                break;
            case t::BIGBINARYTYPE:
            case t::BIGVARBINTYPE:
            case t::IMAGETYPE:
            case t::GUIDTYPE: {
                static const char hex [] = "0123456789ABCDEF";
                c.type                   = sql_cell::kind::bytes;
                for (size_t i = 0; i < n && c.text.size() + 2 <= settings_.max_text_size; i++) {
                    c.text += hex [f.data() [i] >> 4];
                    c.text += hex [f.data() [i] & 0x0F];
                }
                break;
            }
            default:
                c.type = sql_cell::kind::unsupported;
                break;
        }
        return c;
    }

    static void on_row(void * self, const tdsl::tds_colmetadata_token &,
                       const tdsl::tdsl_row & row) noexcept {
        auto & w = *static_cast<basic_sql_worker *>(self);
        if (w.result_.row_count++ != 0) {
            return; // only the first row is kept
        }
        w.result_.row.reserve(row.size());
        for (const auto & field : row) {
            w.result_.row.push_back(w.convert(field));
        }
    }

    static tdsl::string_view view(const std::string & s) {
        return tdsl::string_view{s.data(), static_cast<tdsl::uint32_t>(s.size())};
    }

    static void on_server_message(void * self, const tdsl::tds_info_token & token) noexcept {
        auto & w = *static_cast<basic_sql_worker *>(self);
        if (not token.is_error()) {
            return;
        }
        w.server_errors_++;
        const std::string text = to_utf8(token.msgtext, 512);
        if (w.result_.error.empty()) {
            w.result_.error_code = token.number;
            w.result_.error      = text;
        }
        w.log(log_level::error, "SQL Server error " + std::to_string(token.number) + ": " + text);
    }

    bool connect() {
        driver_.network().set_socket_timeouts(settings_.connect_timeout_ms,
                                              settings_.io_timeout_ms);
        driver_.set_info_callback(&on_server_message, this);
        if (setup_) {
            setup_(driver_);
        }

        typename Driver::connection_parameters params;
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
        if (not(result == Driver::e_driver_error_code::success)) {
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
        result_        = sql_result{};
        if (request.params.empty()) {
            const auto r = driver_.execute_query(view(request.query), &on_row, this);
            if (r.network_error) {
                return outcome::connection_lost;
            }
            if (r && server_errors_ == 0) {
                return outcome::succeeded;
            }
            if (result_.error.empty()) {
                result_.error = r.request_too_large
                                    ? "Request rejected by tdslite: too large for the network buffer"
                                    : "Response not understood by tdslite: e.g. a column type it "
                                      "doesn't read";
                log(log_level::error, result_.error);
            }
            return outcome::failed;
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
                                                    static_cast<tdsl::uint32_t>(n)},
            Driver::sql_command_rpc_mode::executesql, &on_row, this);
        if (r) {
            // With SET NOCOUNT ON, some errors in a procedure come with a
            // successful result; the info callback has seen them
            return server_errors_ == 0 ? outcome::succeeded : outcome::failed;
        }
        if (r.error() == tdsl::detail::e_rpc_error_code::network_error) {
            return outcome::connection_lost;
        }
        if (not(r.error() == tdsl::detail::e_rpc_error_code::server_error)) {
            const std::string message =
                "Request rejected by tdslite (error " +
                std::to_string(static_cast<int>(r.error())) +
                "): e.g. too large for the network buffer, or a text parameter too long";
            log(log_level::error, message);
            if (result_.error.empty()) {
                result_.error = message;
            }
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
                result_       = sql_result{};
                result_.error = "Connection lost " + std::to_string(max_attempts) +
                                " times sending this request";
                log(log_level::error, result_.error + "; request skipped");
            }

            {
                std::lock_guard<std::mutex> lock{mutex_};
                if (result == outcome::succeeded) {
                    stats_.succeeded++;
                } else {
                    stats_.failed++;
                }
            }
            have_request = false;
            if (request.on_done) {
                result_.ok = result == outcome::succeeded;
                request.on_done(std::move(result_));
            }
            result_ = sql_result{};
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
    network_setup_fn setup_;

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
    sql_result result_;
    tdsl::uint8_t net_buf_ [4096] = {};
    Driver driver_{net_buf_};
};

/// Plain TCP
using sql_worker = basic_sql_worker<tdsl::socket_driver>;

} // namespace tdsl_esphome
