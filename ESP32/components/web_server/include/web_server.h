#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "suara_types.h"
#include "board_config.h"
#include "telemetry.h"
#include "mqtt_service.h"
#include "network_manager.h"
#include "recorder.h"
#include "data_logger.h"
#include "camera_driver.h"
#include "soundscape.h"
#include "system_health.h"
#include "terminal.h"

namespace suara {
namespace web {

struct HttpRequest {
    std::string method;       // GET, POST, DELETE
    std::string uri;          // Path without query string
    std::string query;        // Query string after '?'
    std::string body;
    std::string auth_header;  // Authorization header value
    std::string token_header; // X-SUARA-Token header value
};

struct HttpResponse {
    int status_code = 200;
    std::string content_type = "application/json";
    std::string body;
    std::vector<uint8_t> binary_body;
    bool is_binary = false;
    bool is_gzip = false;
};

struct WebServerConfig {
    uint16_t port = 80;
    std::string auth_token = "suara-local-token";
    bool require_auth_on_mutations = true;
};

struct WebServerCallbacks {
    const MeasurementRecord* latest_record = nullptr;
    const CalibrationProfile* active_cal = nullptr;
    const telemetry::DeviceContext* device_ctx = nullptr;
    const std::vector<FusedEventRecord>* recent_events = nullptr;
    recorder::WavRecorder* recorder = nullptr;
    logger::DataLogger* data_logger = nullptr;
    camera::CameraDriver* camera = nullptr;
    soundscape::SoundscapeAnalyzer* soundscape = nullptr;
    mqtt::MqttService* mqtt = nullptr;
    net::NetworkManager* network = nullptr;
    health::ResourceGovernor* governor = nullptr;
    cli::Terminal* terminal = nullptr;

    std::function<std::string()> get_status_json;
    std::function<std::string()> get_settings_json;
    std::function<std::string()> get_calibration_status_json;
    std::function<bool(const std::string& json_body)> apply_metrics_config;
    std::function<std::string(const std::string& json_body)> handle_calibration_step;
    std::function<bool(const std::string& json_body)> apply_vision_config;
    std::function<std::string()> get_vision_status_json;
    std::function<std::vector<uint8_t>()> get_vision_preview;
    std::function<bool(const std::string& json_body)> apply_settings;
    std::function<std::string()> run_selftest_json;
    std::function<void()> request_reboot;
};

class WebServer {
public:
    WebServer() = default;
    ~WebServer();

    bool init(const WebServerConfig& cfg, const WebServerCallbacks& cb);
    bool start();
    void stop();

    // Portable HTTP request dispatcher (serves embedded assets + all REST API routes)
    HttpResponse handleHttpRequest(const HttpRequest& req);

    // Portable WebSocket /ws/terminal message handler
    std::string handleTerminalWsMessage(const std::string& msg, uint64_t ts_ms);

    // Check Bearer / X-SUARA-Token authentication
    bool isAuthorized(const HttpRequest& req) const;

    // Broadcast helpers on ESP_PLATFORM
    void broadcastWsText(const std::string& text_json);
    void broadcastWsBinary(const std::vector<uint8_t>& frame);

    void setAuthToken(const std::string& tok) { cfg_.auth_token = tok; }
    const WebServerConfig& config() const { return cfg_; }
    bool isRunning() const { return running_; }

    static size_t embeddedAssetCount();
    static size_t embeddedAssetsGzipBytes();

private:
    std::string extractQueryParam(const std::string& query, const std::string& key) const;
    static std::string extractJsonStringField(const std::string& json, const std::string& key);

    WebServerConfig cfg_{};
    WebServerCallbacks cb_{};
    bool initialized_ = false;
    bool running_ = false;
    std::string octave_weighting_ = "Z";
    std::string octave_window_ = "1s";

#ifdef ESP_PLATFORM
    void* httpd_handle_ = nullptr;
    mutable std::mutex ws_mtx_;
    std::vector<int> telemetry_ws_fds_;
#endif
};

} // namespace web
} // namespace suara
