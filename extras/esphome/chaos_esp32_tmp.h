// Chaos torture for tdslite on ESP32, run from an ESPHome firmware so that
// OTA stays available. Test-only, temporary (not part of the repository).
#pragma once
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_pthread.h>
#include <tdslite-net/socket/tdsl_netimpl_socket.hpp>
#ifdef USE_SQL_SERVER_TLS
#include <tdslite-net/esp-idf/tdsl_netimpl_esp_tls.hpp>
#include "chaos_ca_tmp.h"
#endif
#include <tdslite/tdslite.hpp>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>

namespace chaos {

static const char * const TAG = "chaos";
static const char * const mode_names [] = {"pass", "frag", "flip", "trunc", "rst", "stall",
                                           "drip", "garb", "dup",   "hdr",   "mix"};

struct st_t {
    uint32_t conns, cfail, ok, net, resp, srv, undet, bug;
};

static std::atomic<uint32_t> bugs{0}, total_conns{0}, health_bad{0};

static uint32_t rs = 0x9E3779B9;
static uint32_t rnd() {
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return rs;
}

struct check_t {
    long rows = 0, bad = 0;
};
static void rows_cb(void * u, const tdsl::tds_colmetadata_token & md, const tdsl::tdsl_row & row) {
    auto & c     = *static_cast<check_t *>(u);
    const long i = ++c.rows;
    bool good    = row.size() == 3 && md.columns.size() == 3;
    if (good) {
        good = !row [0].is_null() && row [0].size_bytes() == 4 && row [0].as<tdsl::int32_t>() == i &&
               !row [1].is_null() && row [1].size_bytes() == 8 && row [1].as<tdsl::int64_t>() == 7LL * i;
        const long want = (i % 50) * 2;
        good            = good && !row [2].is_null() && (long) row [2].size_bytes() == want;
        for (long k = 0; good && k < want; k += 2)
            good = row [2].data() [k] == 0x78 && row [2].data() [k + 1] == 0;
    }
    if (!good)
        c.bad++;
}
static long g_one = -1;
static void one_cb(void *, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
    g_one = (row.size() == 1 && row [0].size_bytes() == 4) ? row [0].as<tdsl::int32_t>() : -2;
}
static void info_cb(void *, const tdsl::tds_info_token &) noexcept {}

static bool damaging(int m) {
    return m == 2 || m == 7 || m == 8 || m == 9 || m == 10;
}

template <typename Driver>
struct runner {
    Driver & d;
    std::string host, pass;
    const char * label;
    st_t st [11] = {};
    long seq     = 900000;
    uint32_t health_ok = 0, min_free = 0xFFFFFFFF, min_block = 0xFFFFFFFF;

    bool connect_to(int port) {
        std::u16string h(host.begin(), host.end()), pw(pass.begin(), pass.end());
        typename Driver::wconnection_parameters p;
        p.server_name         = tdsl::wstring_view{tdsl::u16char_view{h.data(), (tdsl::uint32_t) h.size()}};
        p.port                = (tdsl::uint16_t) port;
        p.user_name           = tdsl::wstring_view{tdsl::u16char_view{u"sa", 2}};
        p.password            = tdsl::wstring_view{tdsl::u16char_view{pw.data(), (tdsl::uint32_t) pw.size()}};
        p.db_name             = tdsl::wstring_view{tdsl::u16char_view{u"tempdb", 6}};
        p.app_name            = tdsl::wstring_view{tdsl::u16char_view{u"chaos32", 7}};
        p.packet_size         = (rnd() & 1) ? 512 : 4096;
        p.conn_retry_count    = 1;
        p.conn_retry_delay_ms = 0;
        return d.connect(p) == Driver::e_driver_error_code::success;
    }

    void bug(const char * what, int m, long a, long b) {
        bugs++;
        ESP_LOGE(TAG, "[%s] BUG mode=%s %s (%ld / %ld)", label, mode_names [m], what, a, b);
    }

    bool one_request(int m) {
        auto & s       = st [m];
        const int kind = rnd() % 4;
        if (kind == 0) {
            check_t c;
            const long n = 1 + (long) (rnd() % ((rnd() & 1) ? 40 : 3000));
            char sql [170];
            snprintf(sql, sizeof sql,
                     "SELECT CAST(value AS INT), CAST(value AS BIGINT) * 7, REPLICATE(N'x', value %% 50) "
                     "FROM GENERATE_SERIES(1, %ld)",
                     n);
            auto r = d.execute_query(tdsl::string_view{sql, (tdsl::uint32_t) strlen(sql)}, rows_cb, &c);
            if (r && c.rows == n && c.bad == 0)
                s.ok++;
            else if (r) {
                if (damaging(m))
                    s.undet++;
                else {
                    s.bug++;
                    bug("rows wrong", m, c.rows, n);
                }
            }
            else if (r.network_error) {
                s.net++;
                return false;
            }
            else if (r.response_error)
                s.resp++;
            else
                s.srv++;
            return true;
        }
        if (kind == 1 || kind == 3) {
            const long k = ++seq;
            g_one        = -1;
            bool ok = false, net = false;
            if (kind == 1) {
                char sql [40];
                snprintf(sql, sizeof sql, "SELECT CAST(%ld AS INT)", k);
                auto r = d.execute_query(tdsl::string_view{sql, (tdsl::uint32_t) strlen(sql)}, one_cb);
                ok     = static_cast<bool>(r);
                net    = r.network_error;
            }
            else {
                tdsl::sql_parameter_int pa{(tdsl::int32_t) k};
                tdsl::sql_parameter_binding params [] = {pa};
                auto r = d.execute_rpc(tdsl::string_view{"SELECT @p0"}, params, tdsl::rpc_mode::executesql, one_cb);
                ok     = static_cast<bool>(r);
                net    = !ok && r.error() == tdsl::detail::e_rpc_error_code::network_error;
            }
            if (ok && g_one == k)
                s.ok++;
            else if (ok) {
                if (damaging(m))
                    s.undet++;
                else {
                    s.bug++;
                    bug(kind == 1 ? "query value wrong" : "rpc value wrong", m, g_one, k);
                }
            }
            else if (net) {
                s.net++;
                return false;
            }
            else
                s.resp++;
            return true;
        }
        auto r = d.execute_query("DECLARE @i INT = 0; WHILE @i < 40 BEGIN PRINT REPLICATE(N'm', @i * 40); "
                                 "SET @i += 1; END; SELECT 1/0;");
        if (!r && !r.network_error && !r.response_error)
            s.ok++;
        else if (r) {
            if (damaging(m))
                s.undet++;
            else {
                s.bug++;
                bug("division by zero reported success", m, 0, 0);
            }
        }
        else if (r.network_error) {
            s.net++;
            return false;
        }
        else
            s.resp++;
        return true;
    }

    void health_check() {
        const long k = ++seq;
        if (!connect_to(14400)) {
            health_bad++;
            ESP_LOGW(TAG, "[%s] HEALTH connect failed (%u)", label, (unsigned) health_bad.load());
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            return;
        }
        char sql [40];
        snprintf(sql, sizeof sql, "SELECT CAST(%ld AS INT)", k);
        g_one  = -1;
        auto r = d.execute_query(tdsl::string_view{sql, (tdsl::uint32_t) strlen(sql)}, one_cb);
        if (r && g_one == k)
            health_ok++;
        else {
            health_bad++;
            ESP_LOGE(TAG, "[%s] HEALTH bad: ok=%d got %ld want %ld", label, (int) static_cast<bool>(r), g_one, k);
        }
        d.network().do_disconnect();
    }

    void stats() {
        ESP_LOGI(TAG, "[%s] STATS t=%us conns=%u bugs=%u health=%u/%u free=%u min_free=%u min_block=%u", label,
                 (unsigned) (esp_timer_get_time() / 1000000), (unsigned) total_conns.load(),
                 (unsigned) bugs.load(), (unsigned) health_ok, (unsigned) health_bad.load(),
                 (unsigned) esp_get_free_heap_size(), (unsigned) min_free, (unsigned) min_block);
        for (int m = 0; m < 11; m++) {
            const auto & s = st [m];
            if (s.conns)
                ESP_LOGI(TAG, "[%s]   %-5s c=%u cf=%u ok=%u net=%u resp=%u srv=%u undet=%u bug=%u", label,
                         mode_names [m], (unsigned) s.conns, (unsigned) s.cfail, (unsigned) s.ok, (unsigned) s.net,
                         (unsigned) s.resp, (unsigned) s.srv, (unsigned) s.undet, (unsigned) s.bug);
        }
    }

    void run() {
        d.set_info_callback(info_cb);
        for (;;) {
            int m = (int) (rnd() % 11);
            if (m == 6 && (rnd() % 4))
                m = 10;
            auto & s = st [m];
            s.conns++;
            total_conns++;
            if (!connect_to(14400 + m)) {
                s.cfail++;
                std::this_thread::sleep_for(std::chrono::milliseconds(50 + rnd() % 200));
            }
            else {
                const int n = 1 + rnd() % 4;
                for (int i = 0; i < n; i++)
                    if (!one_request(m))
                        break;
                d.network().do_disconnect();
            }
            const uint32_t f = esp_get_free_heap_size();
            const uint32_t b = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
            if (f < min_free)
                min_free = f;
            if (b < min_block)
                min_block = b;
            if (total_conns % 5 == 0)
                health_check();
            if (total_conns % 20 == 0)
                stats();
        }
    }
};

static tdsl::uint8_t net_buf [8192];

inline void start_plain(const std::string & host, const std::string & pass) {
    esp_pthread_cfg_t cfg = esp_pthread_get_default_config();
    cfg.stack_size        = 12288;
    cfg.prio              = 1;
    cfg.thread_name       = "chaos";
    esp_pthread_set_cfg(&cfg);
    std::thread([host, pass] {
        rs ^= (uint32_t) esp_timer_get_time();
        static tdsl::socket_driver d{net_buf};
        d.network().set_socket_timeouts(4000, 5000);
        static runner<tdsl::socket_driver> r{d, host, pass, "plain"};
        r.run();
    }).detach();
}

#ifdef USE_SQL_SERVER_TLS
inline void start_tls(const std::string & host, const std::string & pass, const std::string &) {
    esp_pthread_cfg_t cfg = esp_pthread_get_default_config();
    cfg.stack_size        = 12288;
    cfg.prio              = 1;
    cfg.thread_name       = "chaos";
    esp_pthread_set_cfg(&cfg);
    std::thread([host, pass] {
        rs ^= (uint32_t) esp_timer_get_time();
        while (::time(nullptr) < 1704067200) // certificate dates need the clock
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        static tdsl::esp_tls_driver d{net_buf};
        tdsl::net::tdsl_esp_tls_options o;
        o.ca_pem = chaos_ca_pem;
        d.network().set_tls_options(o);
        d.network().set_socket_timeouts(6000, 6000);
        static runner<tdsl::esp_tls_driver> r{d, host, pass, "tls"};
        r.run();
    }).detach();
}
#endif

} // namespace chaos
