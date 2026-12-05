/**
 * ____________________________________________________
 * ESPHome sql_server component
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#include "sql_server.h"

#include "esphome/components/network/util.h"
#include "esphome/core/application.h"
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
    if (tls_) {
        // The server certificate's validity dates are checked against
        // the clock (CONFIG_MBEDTLS_HAVE_TIME_DATE): wait until it's set
        settings_.wait_for_clock = true;
#ifdef USE_SQL_SERVER_TLS
        // The options point into this component's strings, which live as
        // long as the worker
        tdsl::net::tdsl_esp_tls_options options;
        if (not tls_ca_pem_.empty()) {
            options.ca_pem = tls_ca_pem_.c_str();
        }
        options.use_crt_bundle = tls_use_bundle_;
        if (not tls_server_name_.empty()) {
            options.host_name = tls_server_name_.c_str();
        }
        worker_.reset(new tdsl_esphome::basic_sql_worker<tdsl::esp_tls_driver>{
            settings_, log,
            [options](tdsl::esp_tls_driver & d) { d.network().set_tls_options(options); }});
#else
        ESP_LOGE(TAG, "TLS isn't available on this platform");
        this->mark_failed();
        return;
#endif
    } else {
        worker_.reset(new tdsl_esphome::sql_worker{settings_, log});
    }

#ifdef USE_ESP32
    // std::thread runs on a pthread; the default stack is too small for
    // a login and the log calls
    esp_pthread_cfg_t cfg = esp_pthread_get_default_config();
    cfg.stack_size        = 8192;
    // The loop task's priority: a higher one would let a TLS handshake
    // hold up the loop on a single-core chip
    cfg.prio              = 1;
    cfg.thread_name       = "sql_server";
    esp_pthread_set_cfg(&cfg);
#endif
    // Don't try to connect before the network is up: the attempts would
    // fail, and push the next one out by the backoff
    network_up_ = network::is_connected();
    worker_->set_network_up(network_up_);
    worker_->start();
#ifdef USE_ESP32
    // Back to the defaults for threads that other code starts
    esp_pthread_cfg_t defaults = esp_pthread_get_default_config();
    esp_pthread_set_cfg(&defaults);
#endif
}

void SQLServerComponent::submit(sql_request request, result_callback done) {
    if (worker_ == nullptr) {
        ESP_LOGW(TAG, "Not set up yet; request skipped");
        if (done) {
            SQLResult r;
            r.error = "Not set up yet";
            complete(std::move(done), std::move(r));
        }
        return;
    }
    if (done) {
        // Runs on the worker thread (or here, for a skipped request):
        // never call ESPHome from it, hand the result to loop() instead
        request.on_done = [this, done](SQLResult && result) {
            complete(done, std::move(result));
        };
    }
    worker_->submit(std::move(request));
}

void SQLServerComponent::complete(result_callback done, SQLResult && result) {
    {
        std::lock_guard<std::mutex> lock{completions_mutex_};
        completions_.push_back(completion{std::move(done), std::move(result)});
    }
    has_completions_.store(true, std::memory_order_release);
    App.wake_loop_threadsafe();
}

void SQLServerComponent::loop() {
    if (worker_ != nullptr) {
        const bool up = network::is_connected();
        if (up != network_up_) {
            network_up_ = up;
            worker_->set_network_up(up);
        }
    }
    if (not has_completions_.exchange(false, std::memory_order_acquire)) {
        return;
    }
    std::vector<completion> ready;
    {
        std::lock_guard<std::mutex> lock{completions_mutex_};
        ready.swap(completions_);
    }
    for (auto & c : ready) {
        c.done(c.result);
    }
}

void SQLServerComponent::on_shutdown() {
    // Runs in ESPHome's loop: don't wait out a blocking connect or read.
    // A reboot follows, so the worker outlives a thread left running.
    if (worker_ != nullptr && not worker_->stop(500)) {
        ESP_LOGW(TAG, "The worker is busy; not waiting for it");
    }
}

void SQLServerComponent::dump_config() {
    ESP_LOGCONFIG(TAG,
                  "SQL Server:\n"
                  "  Host: %s:%u\n"
                  "  Database: %s\n"
                  "  Username: %s\n"
                  "  Queue size: %u\n"
                  "  Timeouts: connect %u ms, response %u ms\n"
                  "  TLS: %s",
                  settings_.host.c_str(), static_cast<unsigned>(settings_.port),
                  settings_.database.empty() ? "(default)" : settings_.database.c_str(),
                  settings_.username.c_str(), static_cast<unsigned>(settings_.queue_size),
                  static_cast<unsigned>(settings_.connect_timeout_ms),
                  static_cast<unsigned>(settings_.io_timeout_ms),
                  not tls_            ? "no"
                  : tls_use_bundle_   ? "yes (certificate bundle)"
                                      : "yes (CA certificate)");
    if (worker_ != nullptr) {
        const auto s = worker_->stats();
        ESP_LOGCONFIG(TAG, "  Connected: %s\n  Succeeded: %u, failed: %u, dropped: %u",
                      YESNO(worker_->is_connected()), static_cast<unsigned>(s.succeeded),
                      static_cast<unsigned>(s.failed), static_cast<unsigned>(s.dropped));
    }
}

} // namespace sql_server
} // namespace esphome
