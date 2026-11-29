/**
 * _________________________________________________
 * End-to-end tdslite test running on a simulated board
 * (AVR in simavr, ESP32 in QEMU), talking to a real SQL
 * Server through simavr_netbridge / qemu_netbridge.
 *
 * @file   main.cpp
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 *
 * Logs "@@PASS" or "@@FAIL <reason>" through the bridge when done.
 */

#include <Arduino.h>
#include <tdslite.h>

#if defined(ESP32)
static long free_ram() {
    return static_cast<long>(ESP.getFreeHeap());
}
#else
#include <MemoryFree.h>
static long free_ram() {
    return static_cast<long>(freeMemory());
}
#endif

#include "serial_bridge_client.hpp"

#ifndef SIM_NETBUF_SIZE
#define SIM_NETBUF_SIZE 2048
#endif
#ifndef SIM_PACKET_SIZE
#define SIM_PACKET_SIZE 1024
#endif
// Resolved by the netbridge on the host
#ifndef SIM_SQL_SERVER
#define SIM_SQL_SERVER "mssql-2022"
#endif

// --------------------------------------------------------------------------------

#define LOG(FMTSTR, ...)                                                                           \
    do {                                                                                           \
        static const char fmt_ [] PROGMEM = FMTSTR;                                                \
        char buf_ [64];                                                                            \
        snprintf_P(buf_, sizeof(buf_), fmt_, ##__VA_ARGS__);                                       \
        serial_bridge_client::log(buf_);                                                           \
    } while (0)

static int failures = 0;

#define CHECK(COND)                                                                                \
    do {                                                                                           \
        if (!(COND)) {                                                                             \
            LOG("  CHECK FAILED (line %d): %s", __LINE__, #COND);                                  \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

// --------------------------------------------------------------------------------

tdsl::uint8_t net_buf [SIM_NETBUF_SIZE] = {};
tdsl::arduino_driver<serial_bridge_client> driver{net_buf};
using driver_t = decltype(driver);

static void info_callback(void *, const tdsl::tds_info_token & token) noexcept {
    char buf [64];
    size_t n = 0;
    for (const char * p = token.is_info() ? "  info: " : "  server error: "; *p; ++p) {
        buf [n++] = *p;
    }
    for (const auto ch : token.msgtext) {
        if (n == sizeof(buf) - 1) {
            break;
        }
        buf [n++] = static_cast<char>(ch);
    }
    buf [n] = '\0';
    serial_bridge_client::log(buf);
}

// --------------------------------------------------------------------------------

struct rows_state {
    tdsl::uint32_t count = 0;
    tdsl::int32_t a_sum  = 0;
    tdsl::int32_t b_sum  = 0;
    bool text_ok         = true;
};

static void collect_rows(void * u, const tdsl::tds_colmetadata_token &, const tdsl::tdsl_row & row) {
    auto & s = *static_cast<rows_state *>(u);
    s.count++;
    s.a_sum += row [0].as<tdsl::int32_t>();
    if (row.size() > 1) {
        s.b_sum += row [1].as<tdsl::int32_t>();
    }
    if (row.size() > 2) {
        // VARCHAR column: 'row<a>'
        const auto t = row [2].as<tdsl::char_view>();
        char expect [16];
        snprintf_P(expect, sizeof(expect), PSTR("row%ld"),
                   static_cast<long>(row [0].as<tdsl::int32_t>()));
        s.text_ok = s.text_ok && t.size() == strlen(expect) &&
                    memcmp(t.data(), expect, t.size()) == 0;
    }
}

// --------------------------------------------------------------------------------

static void test_connect() {
    LOG("[test] connect + login");
    driver.set_info_callback(&info_callback, nullptr);
    driver_t::progmem_connection_parameters params;
    params.server_name         = TDSL_PMEMSTR(SIM_SQL_SERVER);
    params.port                = 1433;
    params.user_name           = TDSL_PMEMSTR("sa");
    params.password            = TDSL_PMEMSTR("2022-tds-lite-test!");
    params.client_name         = TDSL_PMEMSTR("tdslite-sim");
    params.app_name            = TDSL_PMEMSTR("tdslite-sim");
    params.db_name             = TDSL_PMEMSTR("master");
    params.packet_size         = {SIM_PACKET_SIZE};
    params.conn_retry_count    = 3;
    params.conn_retry_delay_ms = 1000;
    const auto r               = driver.connect(params);
    CHECK(driver_t::e_driver_error_code::success == r);
}

static void test_create_insert_select() {
    LOG("[test] create / insert / select");
    auto r = driver.execute_query(
        TDSL_PMEMSTR("CREATE TABLE #t(a INT NOT NULL, b INT NULL, c VARCHAR(16) NOT NULL);"));
    CHECK(static_cast<bool>(r));

    r = driver.execute_query(TDSL_PMEMSTR(
        "INSERT INTO #t VALUES (1, 10, 'row1'), (2, 20, 'row2'), (3, NULL, 'row3');"));
    CHECK(static_cast<bool>(r));
    CHECK(r.affected_rows == 3);

    rows_state s;
    r = driver.execute_query(TDSL_PMEMSTR("SELECT a, b, c FROM #t ORDER BY a;"), collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(r.affected_rows == 3);
    CHECK(s.count == 3);
    CHECK(s.a_sum == 6);
    CHECK(s.b_sum == 30); // NULL reads as 0
    CHECK(s.text_ok);
}

static void test_rpc_with_parameters() {
    LOG("[test] rpc with parameters");
    tdsl::sql_parameter_int p0{2};
    tdsl::sql_parameter_varchar p1{"row2"};
    tdsl::sql_parameter_binding params [] = {p0, p1};
    rows_state s;
    const auto r = driver.execute_rpc(TDSL_PMEMSTR("SELECT a, b, c FROM #t WHERE a = @p0 AND c = @p1"),
                                      params, tdsl::rpc_mode::executesql, collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(s.count == 1);
    CHECK(s.a_sum == 2);
    CHECK(s.b_sum == 20);
    CHECK(s.text_ok);
}

static void test_multi_packet_result() {
    // A result set much larger than the packet size and the network
    // buffer, so it arrives over many TDS packets.
    LOG("[test] multi-packet result set");
    rows_state s;
    const auto r = driver.execute_query(
        TDSL_PMEMSTR("SELECT TOP 500 CAST(ROW_NUMBER() OVER (ORDER BY (SELECT NULL)) AS INT), 7 "
                     "FROM sys.all_objects;"),
        collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(s.count == 500);
    CHECK(s.a_sum == 125250L); // 1 + 2 + ... + 500
    CHECK(s.b_sum == 3500);
}

static void test_server_error_keeps_connection() {
    LOG("[test] server error, then connection still usable");
    auto r = driver.execute_query(TDSL_PMEMSTR("SELECT * FROM #does_not_exist;"));
    CHECK(!static_cast<bool>(r));
    CHECK(!r.network_error);

    rows_state s;
    r = driver.execute_query(TDSL_PMEMSTR("SELECT CAST(42 AS INT);"), collect_rows, &s);
    CHECK(static_cast<bool>(r));
    CHECK(s.count == 1);
    CHECK(s.a_sum == 42);
}

// --------------------------------------------------------------------------------

void setup() {
    Serial.begin(115200);
#ifdef SIM_SYNC_MARKER
    // The boot ROM and the bootloader print text to the same UART. The
    // harness ignores everything until it sees this marker.
    Serial.print(F(SIM_SYNC_MARKER));
    Serial.flush();
#endif
    LOG("tdslite sim test, netbuf %d, packet %d, free RAM %ld", SIM_NETBUF_SIZE,
        SIM_PACKET_SIZE, free_ram());

    test_connect();
    if (failures == 0) {
        test_create_insert_select();
        test_rpc_with_parameters();
        test_multi_packet_result();
        test_server_error_keeps_connection();
    }

    LOG("free RAM at end %ld", free_ram());
    if (failures == 0) {
        LOG("@@PASS");
    }
    else {
        LOG("@@FAIL %d check(s) failed", failures);
    }
}

void loop() {}
