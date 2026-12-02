/**
 * ____________________________________________________
 * ESPHome sql_server component
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include "sql_server.h"

#include "esphome/core/log.h"

#ifdef USE_ESP32
#include <esp_pthread.h>
#endif

namespace esphome {
namespace sql_server {

static const char * const TAG = "sql_server";

void SQLServerComponent::setup() {
    // Called from the worker thread; ESPHome's logger accepts that
    auto log = [](tdsl_esphome::log_level level, const std::string & message) {
        switch (level) {
            case tdsl_esphome::log_level::error:
                ESP_LOGE(TAG, "%s", message.c_str());
                break;
            case tdsl_esphome::log_level::warning:
                ESP_LOGW(TAG, "%s", message.c_str());
                break;
            case tdsl_esphome::log_level::info:
                ESP_LOGI(TAG, "%s", message.c_str());
                break;
            case tdsl_esphome::log_level::debug:
                ESP_LOGD(TAG, "%s", message.c_str());
                break;
        }
    };
    worker_.reset(new tdsl_esphome::sql_worker{settings_, log});

#ifdef USE_ESP32
    // std::thread runs on a pthread; the default stack is too small for
    // a login and the log calls
    esp_pthread_cfg_t cfg = esp_pthread_get_default_config();
    cfg.stack_size        = 8192;
    cfg.prio              = 5;
    cfg.thread_name       = "sql_server";
    esp_pthread_set_cfg(&cfg);
#endif
    worker_->start();
#ifdef USE_ESP32
    // Back to the defaults for threads that other code starts
    esp_pthread_cfg_t defaults = esp_pthread_get_default_config();
    esp_pthread_set_cfg(&defaults);
#endif
}

void SQLServerComponent::submit(sql_request request) {
    if (worker_ == nullptr) {
        ESP_LOGW(TAG, "Not set up yet; request skipped");
        return;
    }
    worker_->submit(std::move(request));
}

void SQLServerComponent::on_shutdown() {
    if (worker_ != nullptr) {
        worker_->stop();
    }
}

void SQLServerComponent::dump_config() {
    ESP_LOGCONFIG(TAG,
                  "SQL Server:\n"
                  "  Host: %s:%u\n"
                  "  Database: %s\n"
                  "  Username: %s\n"
                  "  Queue size: %u",
                  settings_.host.c_str(), static_cast<unsigned>(settings_.port),
                  settings_.database.empty() ? "(default)" : settings_.database.c_str(),
                  settings_.username.c_str(), static_cast<unsigned>(settings_.queue_size));
    if (worker_ != nullptr) {
        const auto s = worker_->stats();
        ESP_LOGCONFIG(TAG, "  Connected: %s\n  Succeeded: %u, failed: %u, dropped: %u",
                      YESNO(worker_->is_connected()), static_cast<unsigned>(s.succeeded),
                      static_cast<unsigned>(s.failed), static_cast<unsigned>(s.dropped));
    }
}

} // namespace sql_server
} // namespace esphome
