// Shared state of the on-device test firmwares: check results, shown on the
// log and on the board's OLED. Only touched from ESPHome's loop.
#pragma once

#include <string>

#include "esphome/core/log.h"

#ifdef USE_ESP32
#include <esp_heap_caps.h>
#include <esp_system.h>
#endif

namespace dt {

inline int ok = 0;
inline int fail = 0;
inline std::string phase = "waiting for Wi-Fi";
inline std::string note;  // last failure, or a progress line
inline bool done = false;

inline void pass(const std::string & name) {
    ok++;
    ESP_LOGI("test", "OK: %s", name.c_str());
}

inline void failed(const std::string & name) {
    fail++;
    note = name.substr(0, 21);
    ESP_LOGE("test", "FAIL: %s", name.c_str());
}

inline void check(bool c, const std::string & name, const std::string & detail = "") {
    if (c) {
        pass(name);
    } else {
        failed(detail.empty() ? name : name + " (" + detail + ")");
    }
}

inline void set_phase(const std::string & p) {
    phase = p;
    ESP_LOGI("test", "PHASE: %s", p.c_str());
}

inline void finish() {
    done = true;
    phase = fail == 0 ? "ALL PASSED" : "FAILURES";
    ESP_LOGI("test", "DONE: %d ok, %d failed", ok, fail);
}

}  // namespace dt
