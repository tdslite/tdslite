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
#include <array>
#include <chrono>
#include <climits>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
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
        real,    // REAL (4 bytes)
        real8,   // FLOAT (8 bytes)
        integer, // BIGINT
        boolean, // BIT
        text,    // NVARCHAR, from UTF-8
        invalid, // can't be sent; text_value says why. Fails the request.
    };

    kind type{kind::integer};
    double real_value{0};
    int64_t int_value{0};
    std::string text_value;

    static sql_value real(float v) {
        sql_value r;
        r.type       = kind::real;
        r.real_value = v;
        return r;
    }
    static sql_value real8(double v) {
        sql_value r;
        r.type       = kind::real8;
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
    static sql_value invalid(std::string why) {
        sql_value r;
        r.type       = kind::invalid;
        r.text_value = std::move(why);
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
        text,        // nchar, nvarchar, ntext (as UTF-8); char, varchar, text
                     // (the bytes as stored: UTF-8 only with a UTF-8 collation)
        bytes,       // binary, varbinary (as hex text); uniqueidentifier (as a GUID)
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
    /// When the connection is lost after sending, the server may or may
    /// not have run the request. Send it again (up to 3 times in all)?
    /// Only for requests that can safely run twice, such as SELECTs.
    bool resend_if_lost = false;
    /// While the server is unreachable: wait for a connection (true), or
    /// fail at once (false)
    bool wait_for_connection = true;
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
    /// The longest wait for each read or write: a query that takes
    /// longer counts as a lost connection
    uint32_t io_timeout_ms = 10000;
    /// Waits between failed connection attempts: doubled after each
    /// failure, from min to max
    uint32_t reconnect_min_ms = 2000;
    uint32_t reconnect_max_ms = 60000;
    /// Longer text values of a result are cut to this many bytes
    size_t max_text_size = 255;
    /// Don't connect before the clock is set (e.g. by SNTP): with TLS,
    /// the server certificate's validity dates are checked against it
    bool wait_for_clock = false;
};

/// A clock earlier than this hasn't been set (2024-01-01 UTC)
constexpr time_t k_clock_set_after = 1704067200;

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
    static constexpr uint32_t forever = UINT32_MAX;

    virtual void start() = 0;
    /// Fails the waiting requests, and waits up to `wait_ms` for the
    /// thread to end: it can be in a blocking connect or read. If it
    /// doesn't end in time, the thread is detached and this returns
    /// false; the worker must then outlive it (e.g. a reboot follows).
    virtual bool stop(uint32_t wait_ms = forever) = 0;
    /// Queues a request; returns at once. Thread-safe.
    virtual void submit(sql_request request)     = 0;
    /// Whether the device's network is up. While it's down, the worker
    /// doesn't try to connect, and fails the requests that don't wait at
    /// once. When it comes back, the worker connects at once, without
    /// waiting out the backoff. Thread-safe; the default is up.
    virtual void set_network_up(bool up)         = 0;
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
        exited_  = false;
        thread_  = std::thread{[this] {
            run();
            std::lock_guard<std::mutex> lock{mutex_};
            exited_ = true;
            idle_.notify_all();
        }};
    }

    bool stop(uint32_t wait_ms = forever) override {
        std::deque<sql_request> waiting;
        {
            std::lock_guard<std::mutex> lock{mutex_};
            running_ = false;
            waiting.swap(queue_);
        }
        wake_.notify_all();
        for (auto & r : waiting) {
            fail(r, "Stopped");
        }
        if (not thread_.joinable()) {
            return true;
        }
        bool exited = true;
        {
            std::unique_lock<std::mutex> lock{mutex_};
            if (wait_ms == forever) {
                idle_.wait(lock, [this] { return exited_; });
            } else {
                exited = idle_.wait_for(lock, std::chrono::milliseconds{wait_ms},
                                        [this] { return exited_; });
            }
        }
        if (exited) {
            thread_.join();
        } else {
            thread_.detach();
        }
        return exited;
    }

    void submit(sql_request request) override {
        for (size_t i = 0; i < request.params.size(); i++) {
            const sql_value & p = request.params [i];
            std::string why;
            if ((p.type == sql_value::kind::real || p.type == sql_value::kind::real8) &&
                not std::isfinite(p.real_value)) {
                // e.g. a sensor without a reading. SQL Server can't store
                // NaN or infinity, and would reject the whole request.
                why = "is not a number (NaN or infinity)";
            } else if (p.type == sql_value::kind::invalid) {
                why = p.text_value;
            }
            if (not why.empty()) {
                const std::string message = "Parameter @p" + std::to_string(i) + " " + why;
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
        uint32_t to_log  = 0;
        {
            std::lock_guard<std::mutex> lock{mutex_};
            if (queue_.size() >= settings_.queue_size) {
                dropped = std::move(queue_.front());
                queue_.pop_front();
                has_dropped = true;
                stats_.dropped++;
                // One warning a second at most: a log line per request
                // would hold up the caller, ESPHome's loop, for a burst
                unlogged_drops_++;
                const auto now = clock::now();
                if (now - last_drop_log_ >= std::chrono::seconds{1}) {
                    to_log          = unlogged_drops_;
                    unlogged_drops_ = 0;
                    last_drop_log_  = now;
                }
            }
            queue_.push_back(std::move(request));
        }
        wake_.notify_one();
        if (has_dropped) {
            log_drops(to_log);
            fail(dropped, "Dropped: the queue was full");
        }
    }

    void set_network_up(bool up) override {
        {
            std::lock_guard<std::mutex> lock{mutex_};
            if (network_up_ == up) {
                return;
            }
            network_up_ = up;
            if (up) {
                network_returned_ = true;
            } else {
                // The connection didn't survive it, most likely: the worker
                // closes it now, rather than lose the next request to it
                drop_connection_ = true;
                connected_       = false;
            }
        }
        wake_.notify_all();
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
    using clock = std::chrono::steady_clock;

    void log(log_level level, const std::string & message) const {
        if (log_) {
            log_(level, message);
        }
    }

    void log_drops(uint32_t n) const {
        if (n == 0) {
            return;
        }
        log(log_level::warning,
            "Queue full (" + std::to_string(settings_.queue_size) + " requests): dropped " +
                (n == 1 ? std::string{"the oldest"}
                        : std::to_string(n) + " requests, the oldest first"));
    }

    /// Logs the drops not logged yet (submit() logs once a second at most)
    void flush_drop_log() {
        uint32_t n = 0;
        {
            std::lock_guard<std::mutex> lock{mutex_};
            n               = unlogged_drops_;
            unlogged_drops_ = 0;
            if (n != 0) {
                last_drop_log_ = clock::now();
            }
        }
        log_drops(n);
    }

    /// The TLS backend's reason for a rejected certificate, and mbedTLS'
    /// error code; nothing for plain TCP
    template <typename N>
    static auto tls_detail(const N & n, int) -> decltype(n.last_verify_flags(), std::string{}) {
        std::string out;
        const int f = n.last_verify_flags();
        if (f == 0 && static_cast<int>(n.last_connect_error()) == -10) {
            out += " (not signed by a CA you trust, issued for another name than server_name "
                   "or host, or expired)";
        }
        if (f != 0) {
            // MBEDTLS_X509_BADCERT_*
            if (f & 0x08) {
                out += ", not signed by a CA you trust";
            }
            if (f & 0x04) {
                out += ", issued for another name than server_name (or host)";
            }
            if (f & 0x01) {
                out += ", expired";
            }
            if (f & 0x0200) {
                out += ", not valid yet (is the clock set?)";
            }
        }
        if (n.last_mbedtls_error() != 0) {
            char buf [32];
            std::snprintf(buf, sizeof(buf), " (mbedTLS -0x%04x)",
                          static_cast<unsigned>(-n.last_mbedtls_error()));
            out += buf;
        }
        return out;
    }
    template <typename N>
    static std::string tls_detail(const N &, long) {
        return {};
    }

    /// Why the network layer couldn't connect
    std::string describe_connect_failure() {
        const auto & n = driver_.network();
        const int code = static_cast<int>(n.last_connect_error());
        std::string why;
        switch (code) {
            case -1:
                why = "the host name is too long";
                break;
            case -2:
                why = "the host name could not be resolved";
                break;
            case -3:
                why = "no connection (no answer, or refused: is SQL Server listening on TCP "
                      "there?)";
                break;
            case -5:
                why = "timed out";
                break;
            case -9:
                why = "TLS handshake failed (does the server support TDS 8.0 strict mode?)";
                break;
            case -10:
                why = "TLS: the server's certificate was rejected";
                break;
            case -11:
                why = "TLS settings not accepted (does the CA certificate parse?)";
                break;
            case -13:
                why = "TLS could not start (not enough memory?)";
                break;
            default:
                why = "network error " + std::to_string(code);
                break;
        }
        return why + tls_detail(n, 0);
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
                size_t size  = v.size();
                if (size > settings_.max_text_size) {
                    // Under a UTF-8 collation, don't cut a character in
                    // two: back off past its continuation bytes (at most 3),
                    // to the lead byte. Other code pages: cut where asked.
                    size           = settings_.max_text_size;
                    const auto byte = [&v](size_t i) {
                        return static_cast<unsigned char>(v.data() [i]);
                    };
                    size_t cut = size;
                    for (int i = 0; i < 3 && cut > 0 && (byte(cut) & 0xC0) == 0x80; i++) {
                        cut--;
                    }
                    if (cut != size && (byte(cut) & 0xC0) == 0xC0) {
                        size = cut;
                    }
                }
                c.text.assign(v.data(), size);
                break;
            }
            case t::NCHARTYPE:
            case t::NVARCHARTYPE:
            case t::NTEXTTYPE:
                c.type = sql_cell::kind::text;
                c.text = to_utf8(f.as<tdsl::u16le_view>(), settings_.max_text_size);
                break;
            case t::GUIDTYPE:
                if (n == 16) {
                    // The usual text form. The first three groups are
                    // little-endian on the wire.
                    static const int order [16] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
                    static const char hex [] = "0123456789ABCDEF";
                    c.type                   = sql_cell::kind::bytes;
                    for (int i = 0; i < 16; i++) {
                        if (i == 4 || i == 6 || i == 8 || i == 10) {
                            c.text += '-';
                        }
                        c.text += hex [f.data() [order [i]] >> 4];
                        c.text += hex [f.data() [order [i]] & 0x0F];
                    }
                    break;
                }
                // fall through
            case t::BIGBINARYTYPE:
            case t::BIGVARBINTYPE:
            case t::IMAGETYPE: {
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
        if (token.number == 3989) {
            // A transaction left open over a strict TLS connection: every
            // later request in this session fails like this
            w.session_broken_ = true;
        }
        if (token.number == 596 || token.class_ >= 20) {
            // The server ended the session: a KILL (596), or a fatal error
            // (severity 20 and up). The connection closes after this.
            w.session_ended_ = true;
        }
        const std::string text = to_utf8(token.msgtext, 512);
        if (w.result_.error.empty()) {
            w.result_.error_code = token.number;
            w.result_.error      = text;
        }
        w.log(log_level::error, "SQL Server error " + std::to_string(token.number) + ": " + text);
    }

    bool connect() {
        clock_wait_ = settings_.wait_for_clock && ::time(nullptr) < k_clock_set_after;
        if (clock_wait_) {
            const std::string why =
                "waiting for the clock to be set (e.g. by SNTP): the server certificate's "
                "validity dates are checked against it";
            if (connect_error_ != why) {
                connect_error_ = why;
                log(log_level::warning, "Not connecting yet: " + why);
            }
            return false;
        }
        driver_.network().set_socket_timeouts(settings_.connect_timeout_ms,
                                              settings_.io_timeout_ms);
        driver_.set_info_callback(&on_server_message, this);
        if (setup_) {
            setup_(driver_);
        }

        // As UTF-16, so that a non-ASCII password, user or database name
        // arrives as it is: a narrow string is sent a byte per character
        const std::u16string host = to_utf16(settings_.host), db = to_utf16(settings_.database),
                             user = to_utf16(settings_.username),
                             password = to_utf16(settings_.password),
                             app      = to_utf16(settings_.app_name);
        typename Driver::wconnection_parameters params;
        params.server_name         = wview(host);
        params.port                = settings_.port;
        params.db_name             = wview(db);
        params.user_name           = wview(user);
        params.password            = wview(password);
        params.app_name            = wview(app);
        params.packet_size         = 4096;
        params.conn_retry_count    = 1;
        params.conn_retry_delay_ms = 0;
        const auto result          = driver_.connect(params);
        if (not(result == Driver::e_driver_error_code::success)) {
            std::string why;
            if (result == Driver::e_driver_error_code::connection_failed) {
                why = describe_connect_failure();
            } else if (result == Driver::e_driver_error_code::login_failed) {
                why = "login failed (see SQL Server's error above, if any)";
            } else {
                why = "error " + std::to_string(static_cast<int>(result));
            }
            connect_error_ = "could not connect to " + settings_.host + ":" +
                             std::to_string(settings_.port) + ": " + why;
            log(log_level::warning, connect_error_);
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
        /// A response item larger than the network buffer: the server ran
        /// the request, and tdslite closed the connection
        response_too_large,
    };

    /// UTF-8 to UTF-16, for NVARCHAR parameters. Invalid bytes become
    /// U+FFFD.
    static std::u16string to_utf16(const std::string & in) {
        std::u16string out;
        out.reserve(in.size());
        const auto * p   = reinterpret_cast<const unsigned char *>(in.data());
        const auto * end = p + in.size();
        while (p < end) {
            uint32_t cp  = 0xFFFD;
            size_t extra = 0;
            if (*p < 0x80) {
                cp = *p;
            } else if ((*p & 0xE0) == 0xC0) {
                cp = *p & 0x1F, extra = 1;
            } else if ((*p & 0xF0) == 0xE0) {
                cp = *p & 0x0F, extra = 2;
            } else if ((*p & 0xF8) == 0xF0) {
                cp = *p & 0x07, extra = 3;
            }
            p++;
            if (extra != 0) {
                size_t i = 0;
                for (; i < extra && p < end && (*p & 0xC0) == 0x80; i++, p++) {
                    cp = (cp << 6) | (*p & 0x3F);
                }
                static const uint32_t min [4] = {0, 0x80, 0x800, 0x10000};
                if (i != extra || cp < min [extra] || cp > 0x10FFFF ||
                    (cp >= 0xD800 && cp < 0xE000)) {
                    cp = 0xFFFD; // truncated, overlong, or not a character
                }
            }
            if (cp >= 0x10000) {
                cp -= 0x10000;
                out += static_cast<char16_t>(0xD800 + (cp >> 10));
                out += static_cast<char16_t>(0xDC00 + (cp & 0x3FF));
            } else {
                out += static_cast<char16_t>(cp);
            }
        }
        return out;
    }

    /// For an error without a message from the server
    void set_error(const std::string & message) {
        if (result_.error.empty()) {
            result_.error = message;
            log(log_level::error, message);
        }
    }

    static constexpr const char * no_message =
        "SQL Server reported an error, without a message (e.g. the request was cancelled)";

    static tdsl::wstring_view wview(const std::u16string & s) {
        return tdsl::wstring_view{
            tdsl::u16char_view{s.data(), static_cast<tdsl::uint32_t>(s.size())}};
    }

    outcome execute(const sql_request & request) {
        server_errors_ = 0;
        result_        = sql_result{};
        // As UTF-16, as SQL Server reads it: a narrow string would be sent
        // a byte per character, which breaks any non-ASCII text in it
        const std::u16string command = to_utf16(request.query);
        if (request.params.empty()) {
            const auto r = driver_.execute_query(wview(command), &on_row, this);
            if (r.response_too_large) {
                return outcome::response_too_large;
            }
            if (r.network_error) {
                return outcome::connection_lost;
            }
            if (r && server_errors_ == 0) {
                return outcome::succeeded;
            }
            if (r.request_too_large) {
                set_error("Request rejected by tdslite: too large for the 4 KB network buffer "
                          "(a query can be about 2000 characters long)");
            } else if (r.response_error) {
                set_error("Response not understood by tdslite");
            } else {
                set_error(no_message);
            }
            return outcome::failed;
        }

        // The bindings point at the parameter values, so these must not
        // move once bound: reserve the vectors first.
        const size_t n = request.params.size();
        std::vector<tdsl::sql_parameter_float4> reals;
        std::vector<std::array<tdsl::uint8_t, 8>> reals8;
        std::vector<tdsl::sql_parameter_bigint> integers;
        std::vector<tdsl::sql_parameter_bit> booleans;
        std::vector<std::u16string> texts;
        reals.reserve(n);
        reals8.reserve(n);
        integers.reserve(n);
        booleans.reserve(n);
        texts.reserve(n);
        std::vector<tdsl::sql_parameter_binding> bindings;
        bindings.reserve(n);
        for (const sql_value & p : request.params) {
            switch (p.type) {
                case sql_value::kind::real:
                    reals.emplace_back(static_cast<float>(p.real_value));
                    bindings.push_back(reals.back());
                    break;
                case sql_value::kind::real8: {
                    // tdslite has no FLOAT parameter type, since double
                    // is 4 bytes on AVR. Here it's 8: bind the bytes.
                    static_assert(sizeof(double) == 8, "FLOAT parameters need an 8-byte double");
                    uint64_t bits = 0;
                    std::memcpy(&bits, &p.real_value, 8);
                    reals8.emplace_back();
                    for (int i = 0; i < 8; i++) {
                        reals8.back() [i] = static_cast<tdsl::uint8_t>(bits >> (8 * i)); // LE
                    }
                    tdsl::sql_parameter_binding b = {};
                    b.type      = tdsl::detail::e_tds_data_type::FLT8TYPE;
                    b.type_size = 8;
                    b.value     = tdsl::byte_view{reals8.back().data(), 8};
                    bindings.push_back(b);
                    break;
                }
                case sql_value::kind::integer:
                    integers.emplace_back(p.int_value);
                    bindings.push_back(integers.back());
                    break;
                case sql_value::kind::boolean:
                    booleans.emplace_back(static_cast<tdsl::uint8_t>(p.int_value));
                    bindings.push_back(booleans.back());
                    break;
                case sql_value::kind::text: {
                    // NVARCHAR, so that any text arrives as it was. tdslite
                    // sends the UTF-16 code units as they're in memory:
                    // little-endian, on the platforms this builds for.
                    texts.push_back(to_utf16(p.text_value));
                    bindings.push_back(tdsl::sql_parameter_nvarchar{wview(texts.back())});
                    break;
                }
                case sql_value::kind::invalid:
                    // submit() fails these before they're queued
                    set_error("Parameter " + p.text_value);
                    return outcome::failed;
            }
        }
        const auto r = driver_.execute_rpc(
            wview(command),
            tdsl::span<tdsl::sql_parameter_binding>{bindings.data(),
                                                    static_cast<tdsl::uint32_t>(n)},
            Driver::sql_command_rpc_mode::executesql, &on_row, this);
        if (r) {
            // With SET NOCOUNT ON, some errors in a procedure come with a
            // successful result; the info callback has seen them
            return server_errors_ == 0 ? outcome::succeeded : outcome::failed;
        }
        using rpc_error = tdsl::detail::e_rpc_error_code;
        switch (r.error()) {
            case rpc_error::network_error:
                return outcome::connection_lost;
            case rpc_error::response_too_large:
                return outcome::response_too_large;
            case rpc_error::server_error:
                set_error(no_message); // unless the server sent one
                break;
            case rpc_error::invalid_response:
                set_error("Response not understood by tdslite");
                break;
            default:
                set_error("Request rejected by tdslite (error " +
                          std::to_string(static_cast<int>(r.error())) +
                          "): too large for the 4 KB network buffer? The query and its "
                          "text parameters must fit in about 2000 characters together");
                break;
        }
        return outcome::failed;
    }

    /// Lost connections in a row, while sending the same request, before
    /// the request is given up: it may be what breaks the connection
    static constexpr int max_attempts = 3;

    /// Completes the request, counting it as failed
    void give_up(sql_request & request, const std::string & message) {
        {
            std::lock_guard<std::mutex> lock{mutex_};
            stats_.failed++;
        }
        fail(request, message);
    }

    /// While there's no connection: fails the requests that don't wait for
    /// one, `request` (the one being sent) included
    void fail_requests_that_dont_wait(sql_request & request, bool & have_request) {
        const std::string message = "Not connected: " + connect_error_;
        if (have_request && not request.wait_for_connection) {
            have_request = false;
            give_up(request, message);
        }
        std::vector<sql_request> failed;
        {
            std::lock_guard<std::mutex> lock{mutex_};
            for (auto it = queue_.begin(); it != queue_.end();) {
                if (not it->wait_for_connection) {
                    failed.push_back(std::move(*it));
                    it = queue_.erase(it);
                } else {
                    ++it;
                }
            }
        }
        for (auto & r : failed) {
            give_up(r, message);
        }
    }

    void run() {
        uint32_t backoff = settings_.reconnect_min_ms;
        // When the next connection attempt is due
        clock::time_point next_connect = clock::now();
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
                    wake_.wait(lock, [this] {
                        return not running_ || not queue_.empty() || drop_connection_;
                    });
                }
                if (not running_) {
                    break;
                }
                if (not have_request && queue_.empty()) {
                    // Woken to close the connection: the network went down
                    drop_connection_ = false;
                    lock.unlock();
                    close_for_network();
                    continue;
                }
                if (not have_request) {
                    request = std::move(queue_.front());
                    queue_.pop_front();
                    busy_        = true;
                    have_request = true;
                    attempts     = 0;
                }
            }

            bool network_up = true;
            bool drop       = false;
            {
                std::lock_guard<std::mutex> lock{mutex_};
                network_up = network_up_;
                drop       = drop_connection_;
                drop_connection_ = false;
                if (network_returned_) {
                    network_returned_ = false;
                    backoff           = settings_.reconnect_min_ms;
                    next_connect      = clock::now();
                }
            }
            if (drop) {
                close_for_network();
            }
            // The server may have ended the session while it was idle (a
            // KILL, a restart, a fatal error). The request isn't sent yet:
            // reconnect, rather than lose it to a closed connection.
            if (is_connected_unlocked() && driver_.network().peer_closed()) {
                driver_.network().do_disconnect();
                set_connected(false);
                {
                    std::lock_guard<std::mutex> lock{mutex_};
                    stats_.reconnects++;
                }
                log(log_level::info, "The server closed the connection; reconnecting");
                next_connect = clock::now();
            }

            if (not is_connected_unlocked()) {
                if (not network_up) {
                    connect_error_ = "the network is down";
                } else if (clock::now() >= next_connect) {
                    if (connect()) {
                        set_connected(true);
                        backoff = settings_.reconnect_min_ms;
                    } else if (clock_wait_) {
                        // Not a failed attempt: check the clock again soon
                        next_connect = clock::now() + std::chrono::seconds{1};
                    } else {
                        next_connect = clock::now() + std::chrono::milliseconds{backoff};
                        backoff = backoff * 2 > settings_.reconnect_max_ms ? settings_.reconnect_max_ms
                                                                           : backoff * 2;
                    }
                }
                if (not is_connected_unlocked()) {
                    fail_requests_that_dont_wait(request, have_request);
                    if (have_request) {
                        // Until the next attempt (or the network's return);
                        // requests that don't wait are failed as they come
                        flush_drop_log();
                        const auto until = network_up ? next_connect
                                                      : clock::now() + std::chrono::hours{1};
                        std::unique_lock<std::mutex> lock{mutex_};
                        wake_.wait_until(lock, until, [this] {
                            return not running_ || network_returned_ ||
                                   std::any_of(queue_.begin(), queue_.end(), [](const sql_request & r) {
                                       return not r.wait_for_connection;
                                   });
                        });
                    }
                    continue;
                }
            }

            session_broken_      = false;
            session_ended_       = false;
            const outcome result = execute(request);
            if (session_ended_ && result != outcome::connection_lost) {
                // Like a lost connection: the server may have run part of
                // the request. The server's error stays the result's.
                driver_.network().do_disconnect();
                set_connected(false);
                {
                    std::lock_guard<std::mutex> lock{mutex_};
                    stats_.reconnects++;
                }
                next_connect = clock::now();
                if (request.resend_if_lost && ++attempts < max_attempts) {
                    log(log_level::warning,
                        "The server ended the session; reconnecting, to send the request again");
                    continue;
                }
                log(log_level::warning, "The server ended the session; reconnecting");
            }
            if (session_broken_) {
                log(log_level::warning,
                    "Error 3989: a transaction was left open over TLS, which breaks the "
                    "session. Reconnecting. Begin and end a transaction in one request.");
                driver_.network().do_disconnect();
                set_connected(false);
                next_connect = clock::now();
            }
            if (result == outcome::response_too_large) {
                // tdslite closed the connection. Not sent again: the server
                // ran the request, and running it again would end the same way.
                set_connected(false);
                {
                    std::lock_guard<std::mutex> lock{mutex_};
                    stats_.reconnects++;
                }
                next_connect  = clock::now(); // reconnect at once
                result_       = sql_result{};
                result_.error = "Response too large for the network buffer: a row of the "
                                "result, the column list or a message is longer than the "
                                "buffer (the server ran the request). Select shorter values, "
                                "e.g. LEFT(x, 1000), or fewer columns";
                log(log_level::error, result_.error);
            }
            if (result == outcome::connection_lost) {
                // tdslite has closed the connection already (a failed
                // receive, a fatal server error); closing it again is harmless
                driver_.network().do_disconnect();
                set_connected(false);
                {
                    std::lock_guard<std::mutex> lock{mutex_};
                    stats_.reconnects++;
                }
                next_connect = clock::now(); // reconnect at once
                if (request.resend_if_lost && ++attempts < max_attempts) {
                    log(log_level::warning, "Connection lost; reconnecting, to send the request again");
                    continue;
                }
                result_       = sql_result{};
                result_.error = request.resend_if_lost
                                    ? "Connection lost " + std::to_string(max_attempts) +
                                          " times sending this request"
                                    : std::string{"Connection lost: the server may or may not have "
                                                  "run the request"};
                log(log_level::error, result_.error);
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
            flush_drop_log();
            if (request.on_done) {
                result_.ok = result == outcome::succeeded;
                request.on_done(std::move(result_));
            }
            result_ = sql_result{};
        }
        if (have_request) {
            fail(request, "Stopped");
        }
    }

    /// The network went down: close the connection (is_connected() is
    /// false already)
    void close_for_network() {
        if (driver_.network().is_connected()) {
            driver_.network().do_disconnect();
            log(log_level::info, "The network is down; closed the connection");
        }
        set_connected(false);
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
    bool exited_    = true;
    bool network_up_       = true;
    bool network_returned_ = false; // since the worker last looked
    bool drop_connection_  = false; // the network went down
    uint32_t unlogged_drops_ = 0;
    clock::time_point last_drop_log_{};
    std::thread thread_;

    // Only used by the worker thread
    int server_errors_   = 0;
    bool session_broken_ = false;
    bool session_ended_  = false;
    sql_result result_;
    std::string connect_error_;
    // The last connect() waited for the clock, rather than failing
    bool clock_wait_ = false;
    tdsl::uint8_t net_buf_ [4096] = {};
    Driver driver_{net_buf_};
};

/// Plain TCP
using sql_worker = basic_sql_worker<tdsl::socket_driver>;

} // namespace tdsl_esphome
