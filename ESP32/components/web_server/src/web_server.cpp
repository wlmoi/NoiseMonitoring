#include "web_server.h"
#include "selftest.h"

#if __has_include("web_assets_embed.h")
#include "web_assets_embed.h"
#define SUARA_HAS_EMBEDDED_WEB_ASSETS 1
#else
#define SUARA_HAS_EMBEDDED_WEB_ASSETS 0
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <sstream>

#ifdef ESP_PLATFORM
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"
static const char* kTag = "web_server";
#endif

namespace suara {
namespace web {

WebServer::~WebServer() {
    stop();
}

size_t WebServer::embeddedAssetCount() {
#if SUARA_HAS_EMBEDDED_WEB_ASSETS
    return SUARA_WEB_ASSETS_COUNT;
#else
    return 0;
#endif
}

size_t WebServer::embeddedAssetsGzipBytes() {
#if SUARA_HAS_EMBEDDED_WEB_ASSETS
    return SUARA_WEB_ASSETS_TOTAL_GZIP_BYTES;
#else
    return 0;
#endif
}

bool WebServer::init(const WebServerConfig& cfg, const WebServerCallbacks& cb) {
    cfg_ = cfg;
    cb_ = cb;
    initialized_ = true;
    return true;
}

bool WebServer::isAuthorized(const HttpRequest& req) const {
    if (!cfg_.require_auth_on_mutations || cfg_.auth_token.empty()) {
        return true;
    }
    if (req.token_header == cfg_.auth_token) {
        return true;
    }
    const std::string prefix = "Bearer ";
    if (req.auth_header.size() > prefix.size() &&
        req.auth_header.compare(0, prefix.size(), prefix) == 0) {
        return req.auth_header.substr(prefix.size()) == cfg_.auth_token;
    }
    return false;
}

std::string WebServer::extractQueryParam(const std::string& query, const std::string& key) const {
    if (query.empty() || key.empty()) return "";
    const std::string needle = key + "=";
    size_t pos = 0;
    while (pos < query.size()) {
        size_t amp = query.find('&', pos);
        std::string pair = (amp == std::string::npos) ? query.substr(pos) : query.substr(pos, amp - pos);
        if (pair.compare(0, needle.size(), needle) == 0) {
            return pair.substr(needle.size());
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return "";
}

std::string WebServer::extractJsonStringField(const std::string& json, const std::string& key) {
    const std::string needle = "\"" + key + "\"";
    size_t p = json.find(needle);
    if (p == std::string::npos) return "";
    size_t colon = json.find(':', p + needle.size());
    if (colon == std::string::npos) return "";
    size_t q1 = json.find('"', colon + 1);
    if (q1 == std::string::npos) return "";
    size_t q2 = json.find('"', q1 + 1);
    if (q2 == std::string::npos) return "";
    return json.substr(q1 + 1, q2 - q1 - 1);
}

std::string WebServer::handleTerminalWsMessage(const std::string& msg, uint64_t ts_ms) {
    if (!cb_.terminal) {
        return "{\"type\":\"out\",\"severity\":\"error\",\"ts_ms\":" + std::to_string(ts_ms) +
               ",\"ok\":false,\"text\":\"Terminal subsystem not bound\"}";
    }
    std::string cmd = msg;
    if (!msg.empty() && msg[0] == '{') {
        std::string extracted = extractJsonStringField(msg, "cmd");
        if (!extracted.empty()) {
            cmd = extracted;
        }
    }
    cli::CommandResult res = cb_.terminal->execute(cmd);
    return cli::Terminal::formatWsOutputJson(res, ts_ms);
}

HttpResponse WebServer::handleHttpRequest(const HttpRequest& req) {
    HttpResponse resp{};
    const bool is_mutating = (req.method == "POST" || req.method == "DELETE" || req.method == "PUT");

    // Auth guard on all mutating / control / calibration / recording / reboot APIs
    if (is_mutating && req.uri.compare(0, 5, "/api/") == 0 && !isAuthorized(req)) {
        resp.status_code = 401;
        resp.body = "{\"error\":\"UNAUTHORIZED\",\"message\":\"Provide Authorization: Bearer <token> or X-SUARA-Token header\"}";
        return resp;
    }

    // 1. Static precompressed embedded web UI assets
    if (req.method == "GET" && req.uri.compare(0, 5, "/api/") != 0) {
#if SUARA_HAS_EMBEDDED_WEB_ASSETS
        const suara_web_asset_t* asset = suara_web_find_asset(req.uri.c_str());
        if (!asset && req.uri == "/index.htm") {
            asset = suara_web_find_asset("/index.html");
        }
        if (asset) {
            resp.status_code = 200;
            resp.content_type = asset->mime_type;
            resp.is_binary = true;
            resp.is_gzip = (asset->is_gzip != 0);
            resp.binary_body.assign(asset->data, asset->data + asset->length);
            return resp;
        }
#endif
        resp.status_code = 404;
        resp.body = "{\"error\":\"NOT_FOUND\"}";
        return resp;
    }

    // 2. REST API Endpoints
    if (req.method == "GET" && req.uri == "/api/status") {
        if (cb_.get_status_json) {
            resp.body = cb_.get_status_json();
        } else {
            std::ostringstream oss;
            oss << "{\"device_id\":\"" << (cb_.device_ctx ? cb_.device_ctx->device_id : "dev_001") << "\""
                << ",\"fw_version\":\"" << board::kFirmwareVersion << "\""
                << ",\"mode\":\"" << (cb_.device_ctx ? cb_.device_ctx->operating_mode : "FULL_MULTIMODAL") << "\""
                << ",\"governor_state\":\""
                << (cb_.governor ? health::governorStateToString(cb_.governor->state()) : "NORMAL") << "\""
                << ",\"camera_status\":\"" << (cb_.camera ? cb_.camera->statusString() : "CAMERA_UNAVAILABLE") << "\""
                << ",\"quality_flags\":"
                << (cb_.latest_record ? telemetry::formatQualityFlagsArray(cb_.latest_record->quality_flags) : "[]")
                << "}";
            resp.body = oss.str();
        }
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/metrics") {
        if (cb_.latest_record && cb_.device_ctx) {
            static const std::vector<FusedEventRecord> kEmptyEvents;
            const auto& evs = cb_.recent_events ? *cb_.recent_events : kEmptyEvents;
            resp.body = telemetry::serializeWebMetricsJson(
                *cb_.latest_record, *cb_.device_ctx, evs,
                octave_weighting_.c_str(), octave_window_.c_str());
        } else {
            resp.status_code = 503;
            resp.body = "{\"error\":\"METRICS_UNAVAILABLE\"}";
        }
        return resp;
    }

    if (req.method == "POST" && req.uri == "/api/metrics/config") {
        std::string w = extractJsonStringField(req.body, "octave_weighting");
        if (w == "A" || w == "C" || w == "Z") octave_weighting_ = w;
        std::string win = extractJsonStringField(req.body, "octave_window");
        if (win == "1s" || win == "60s" || win == "session") octave_window_ = win;
        bool ok = cb_.apply_metrics_config ? cb_.apply_metrics_config(req.body) : true;
        resp.status_code = ok ? 200 : 400;
        resp.body = ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"INVALID_CONFIG\"}";
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/calibration/status") {
        if (cb_.get_calibration_status_json) {
            resp.body = cb_.get_calibration_status_json();
        } else if (cb_.active_cal && cb_.device_ctx) {
            resp.body = telemetry::serializeV2Calibration(*cb_.active_cal, *cb_.device_ctx);
        } else {
            resp.body = "{\"profile_id\":0,\"mode\":0,\"validation_passed\":false}";
        }
        return resp;
    }

    if (req.method == "POST" && req.uri == "/api/calibration/step") {
        if (cb_.handle_calibration_step) {
            resp.body = cb_.handle_calibration_step(req.body);
        } else {
            resp.status_code = 503;
            resp.body = "{\"ok\":false,\"error\":\"CALIBRATION_UNAVAILABLE\"}";
        }
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/calibration/export") {
        if (cb_.active_cal && cb_.device_ctx) {
            resp.body = telemetry::serializeV2Calibration(*cb_.active_cal, *cb_.device_ctx);
        } else {
            resp.body = "{}";
        }
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/standards") {
        resp.body = cb_.governor ? cb_.governor->standardsJson() : "{\"standards\":[]}";
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/requirements") {
        resp.body = cb_.governor ? cb_.governor->requirementsJson() : "{\"requirements\":[]}";
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/intelligence") {
        std::ostringstream oss;
        oss << "{\"history\":" << (cb_.data_logger ? cb_.data_logger->exportJson() : "{\"records\":[]}")
            << ",\"tonal_detected\":"
            << ((cb_.latest_record && cb_.latest_record->tonal.tonal_detected) ? "true" : "false")
            << ",\"tonal_prominence_db\":";
        if (cb_.latest_record && std::isfinite(cb_.latest_record->tonal.prominence_db)) {
            oss << cb_.latest_record->tonal.prominence_db;
        } else {
            oss << "null";
        }
        oss << "}";
        resp.body = oss.str();
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/camera/frame") {
        if (cb_.get_vision_preview) {
            resp.binary_body = cb_.get_vision_preview();
            if (!resp.binary_body.empty()) {
                resp.content_type = "image/bmp";
                resp.is_binary = true;
            } else {
                resp.status_code = 503;
                resp.body = R"({"error":"NO_FRESH_VISION_FRAME"})";
            }
            return resp;
        }
        if (cb_.camera && cb_.camera->status() == camera::CameraStatus::READY) {
            camera::CameraFrame frame{};
            if (cb_.camera->capture(frame) && frame.valid && !frame.data.empty()) {
                resp.status_code = 200;
                resp.content_type = (frame.mode == camera::PixelMode::JPEG_QVGA)
                                        ? "image/jpeg"
                                        : "application/octet-stream";
                resp.is_binary = true;
                resp.binary_body = std::move(frame.data);
                return resp;
            }
        }
        resp.status_code = 503;
        resp.body = "{\"error\":\"CAMERA_UNAVAILABLE\"}";
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/vision/status") {
        if (cb_.get_vision_status_json) {
            resp.body = cb_.get_vision_status_json();
            return resp;
        }
        std::ostringstream oss;
        oss << "{\"camera_status\":\"" << (cb_.camera ? cb_.camera->statusString() : "CAMERA_UNAVAILABLE") << "\""
            << ",\"available\":" << ((cb_.device_ctx && cb_.device_ctx->camera_available) ? "true" : "false")
            << ",\"fps\":" << (cb_.device_ctx ? cb_.device_ctx->vision_fps : 0.0f)
            << ",\"speed_calibrated\":false}";
        resp.body = oss.str();
        return resp;
    }

    if (req.method == "POST" && req.uri == "/api/vision/config") {
        const bool ok = cb_.apply_vision_config && cb_.apply_vision_config(req.body);
        resp.status_code = ok ? 200 : 400;
        resp.body = ok ? R"({"ok":true})" : R"({"ok":false,"error":"INVALID_VISION_CONFIG"})";
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/soundscape") {
        resp.body = cb_.soundscape ? cb_.soundscape->toJson() : "{\"cells\":[],\"profiles\":[]}";
        return resp;
    }

    if (req.method == "POST" && req.uri == "/api/soundscape/assessment") {
        if (!cb_.soundscape) {
            resp.status_code = 503;
            resp.body = "{\"error\":\"SOUNDSCAPE_UNAVAILABLE\"}";
            return resp;
        }
        soundscape::NoiseAssessmentInput in{};
        std::string pid = extractJsonStringField(req.body, "profile_id");
        if (!pid.empty()) in.profile_id = pid;
        if (cb_.latest_record) {
            in.measured_laeq_db = cb_.latest_record->laeq_primary_db;
            in.expanded_uncertainty_db = std::isfinite(cb_.latest_record->uncertainty.expanded_u_db)
                                             ? cb_.latest_record->uncertainty.expanded_u_db
                                             : 2.0;
            in.measurement_duration_s =
                cb_.latest_record->intervals[static_cast<size_t>(cb_.latest_record->primary_interval)].elapsed_s;
            in.quality_flags = cb_.latest_record->quality_flags;
            in.calibrated_verified = (cb_.active_cal && cb_.active_cal->validation_passed);
            in.environmental_verified = ((cb_.latest_record->quality_flags & QF_ENVIRONMENT_UNVERIFIED) == 0);
        }
        auto res = cb_.soundscape->evaluateAssessment(in);
        resp.body = soundscape::SoundscapeAnalyzer::assessmentToJson(res);
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/recordings") {
        if (!cb_.recorder) {
            resp.body = "{\"recording\":false,\"recordings\":[]}";
            return resp;
        }
        auto cap = recorder::WavRecorder::computeCapacity(1536u * 1024u, 8u * 1024u * 1024u, false);
        resp.body = cb_.recorder->listRecordingsJson(cap);
        return resp;
    }

    if (req.method == "POST" && req.uri == "/api/recordings/start") {
        if (!cb_.recorder) {
            resp.status_code = 503;
            resp.body = "{\"error\":\"RECORDER_UNAVAILABLE\"}";
            return resp;
        }
        recorder::RecordingStartRequest rreq{};
        rreq.max_duration_s = 10;
        rreq.target = recorder::StorageTarget::PSRAM_BUFFER;
        if (cb_.latest_record) {
            rreq.quality_flags = cb_.latest_record->quality_flags;
            rreq.start_timestamp_ms = cb_.latest_record->timestamp_us / 1000u;
        }
        bool ok = cb_.recorder->start(rreq);
        resp.status_code = ok ? 200 : 409;
        resp.body = ok ? "{\"ok\":true,\"recording\":true}" : "{\"ok\":false,\"error\":\"START_FAILED\"}";
        return resp;
    }

    if (req.method == "POST" && req.uri == "/api/recordings/stop") {
        if (!cb_.recorder) {
            resp.status_code = 503;
            resp.body = "{\"error\":\"RECORDER_UNAVAILABLE\"}";
            return resp;
        }
        recorder::RecordingMetadata meta{};
        bool ok = cb_.recorder->stop(&meta);
        resp.body = ok ? recorder::WavRecorder::serializeMetadataJson(meta)
                       : "{\"ok\":false,\"recording\":false}";
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/recordings/download") {
        if (cb_.recorder && !cb_.recorder->psramWavData().empty()) {
            resp.status_code = 200;
            resp.content_type = "audio/wav";
            resp.is_binary = true;
            resp.binary_body = cb_.recorder->psramWavData();
            return resp;
        }
        resp.status_code = 404;
        resp.body = "{\"error\":\"RECORDING_NOT_FOUND\"}";
        return resp;
    }

    if (req.method == "DELETE" && req.uri == "/api/recordings") {
        std::string id = extractQueryParam(req.query, "id");
        bool ok = (cb_.recorder && !id.empty()) ? cb_.recorder->deleteRecording(id) : false;
        resp.status_code = ok ? 200 : 404;
        resp.body = ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"NOT_FOUND\"}";
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/history") {
        std::string fmt = extractQueryParam(req.query, "format");
        if (fmt == "csv") {
            resp.content_type = "text/csv; charset=utf-8";
            resp.body = cb_.data_logger ? cb_.data_logger->exportCsv() : "";
        } else {
            resp.body = cb_.data_logger ? cb_.data_logger->exportJson() : "{\"records\":[]}";
        }
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/resources") {
        std::ostringstream oss;
        oss << "{\"resources\":" << (cb_.governor ? cb_.governor->resourcesJson() : "{}")
            << ",\"pins\":" << board::formatPinTableJson()
            << ",\"web_assets\":{\"count\":" << embeddedAssetCount()
            << ",\"gzip_bytes\":" << embeddedAssetsGzipBytes() << "}}";
        resp.body = oss.str();
        return resp;
    }

    if (req.method == "POST" && req.uri == "/api/selftest") {
        if (cb_.run_selftest_json) {
            resp.body = cb_.run_selftest_json();
        } else {
            resp.body = selftest::runBuiltInSelfTest().toJson();
        }
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/settings") {
        if (cb_.get_settings_json) {
            resp.body = cb_.get_settings_json();
        } else {
            std::ostringstream oss;
            oss << "{\"device_id\":\"" << (cb_.device_ctx ? cb_.device_ctx->device_id : "dev_001") << "\""
                << ",\"mode\":\"" << (cb_.device_ctx ? cb_.device_ctx->operating_mode : "FULL_MULTIMODAL") << "\""
                << ",\"network\":" << (cb_.network ? cb_.network->statusJson() : "{}")
                << ",\"mqtt\":" << (cb_.mqtt ? cb_.mqtt->statusJson() : "{}") << "}";
            resp.body = oss.str();
        }
        return resp;
    }

    if (req.method == "POST" && req.uri == "/api/settings") {
        bool ok = cb_.apply_settings ? cb_.apply_settings(req.body) : true;
        resp.status_code = ok ? 200 : 400;
        resp.body = ok ? "{\"ok\":true}" : "{\"ok\":false}";
        return resp;
    }

    if (req.method == "POST" && req.uri == "/api/system/reboot") {
        if (cb_.request_reboot) cb_.request_reboot();
        resp.body = "{\"ok\":true,\"message\":\"Reboot scheduled\"}";
        return resp;
    }

    if (req.method == "GET" && req.uri == "/api/report") {
        std::ostringstream oss;
        oss << "{\"report_type\":\"ENGINEERING_REPORT_NOT_ACCREDITED_CERTIFICATE\","
            << "\"fw_version\":\"" << board::kFirmwareVersion << "\","
            << "\"board\":\"" << board::kBoardProfileName << "\","
            << "\"standards\":" << (cb_.governor ? cb_.governor->standardsJson() : "{}") << ","
            << "\"resources\":" << (cb_.governor ? cb_.governor->resourcesJson() : "{}") << ","
            << "\"history\":" << (cb_.data_logger ? cb_.data_logger->exportJson() : "{\"records\":[]}") << "}";
        resp.body = oss.str();
        return resp;
    }

    resp.status_code = 404;
    resp.body = "{\"error\":\"ENDPOINT_NOT_FOUND\"}";
    return resp;
}

bool WebServer::start() {
    if (!initialized_) return false;
#ifdef ESP_PLATFORM
    httpd_config_t hcfg = HTTPD_DEFAULT_CONFIG();
    hcfg.server_port = cfg_.port;
    hcfg.uri_match_fn = httpd_uri_match_wildcard;
    hcfg.max_uri_handlers = 16;
    hcfg.max_open_sockets = 12;
    hcfg.lru_purge_enable = true;
    hcfg.stack_size = 10240;

    httpd_handle_t srv = nullptr;
    if (httpd_start(&srv, &hcfg) != ESP_OK) {
        ESP_LOGE(kTag, "httpd_start failed");
        return false;
    }

    auto dispatchHttp = [](httpd_req_t* r) -> esp_err_t {
        auto* self = static_cast<WebServer*>(r->user_ctx);
        HttpRequest req{};
        if (r->method == HTTP_GET) req.method = "GET";
        else if (r->method == HTTP_POST) req.method = "POST";
        else if (r->method == HTTP_DELETE) req.method = "DELETE";
        else req.method = "GET";

        std::string full_uri(r->uri);
        size_t qpos = full_uri.find('?');
        if (qpos != std::string::npos) {
            req.uri = full_uri.substr(0, qpos);
            req.query = full_uri.substr(qpos + 1);
        } else {
            req.uri = full_uri;
        }

        char hdr_buf[128];
        if (httpd_req_get_hdr_value_str(r, "Authorization", hdr_buf, sizeof(hdr_buf)) == ESP_OK) {
            req.auth_header = hdr_buf;
        }
        if (httpd_req_get_hdr_value_str(r, "X-SUARA-Token", hdr_buf, sizeof(hdr_buf)) == ESP_OK) {
            req.token_header = hdr_buf;
        }

        if (r->content_len > 0 && r->content_len <= 4096) {
            req.body.resize(r->content_len);
            int got = httpd_req_recv(r, req.body.data(), r->content_len);
            if (got > 0) req.body.resize(static_cast<size_t>(got));
        }

        HttpResponse resp = self->handleHttpRequest(req);
        char status_str[32];
        std::snprintf(status_str, sizeof(status_str), "%d %s",
                      resp.status_code, resp.status_code == 200 ? "OK" : "ERROR");
        httpd_resp_set_status(r, status_str);
        httpd_resp_set_type(r, resp.content_type.c_str());
        if (resp.is_gzip) {
            httpd_resp_set_hdr(r, "Content-Encoding", "gzip");
            httpd_resp_set_hdr(r, "Cache-Control", "no-store, no-cache, must-revalidate");
        } else {
            httpd_resp_set_hdr(r, "Cache-Control", "no-store");
        }
        if (resp.is_binary) {
            return httpd_resp_send(r, reinterpret_cast<const char*>(resp.binary_body.data()),
                                   static_cast<ssize_t>(resp.binary_body.size()));
        }
        return httpd_resp_send(r, resp.body.data(), static_cast<ssize_t>(resp.body.size()));
    };

    // WebSocket /ws/telemetry
    httpd_uri_t ws_tel{};
    ws_tel.uri = "/ws/telemetry";
    ws_tel.method = HTTP_GET;
    ws_tel.is_websocket = true;
    ws_tel.user_ctx = this;
    ws_tel.handler = [](httpd_req_t* r) -> esp_err_t {
        auto* self = static_cast<WebServer*>(r->user_ctx);
        if (r->method == HTTP_GET) {
            int fd = httpd_req_to_sockfd(r);
            std::lock_guard<std::mutex> lock(self->ws_mtx_);
            if (std::find(self->telemetry_ws_fds_.begin(), self->telemetry_ws_fds_.end(), fd) ==
                self->telemetry_ws_fds_.end()) {
                self->telemetry_ws_fds_.push_back(fd);
            }
            return ESP_OK;
        }
        httpd_ws_frame_t pkt{};
        pkt.type = HTTPD_WS_TYPE_TEXT;
        httpd_ws_recv_frame(r, &pkt, 0);
        return ESP_OK;
    };
    httpd_register_uri_handler(srv, &ws_tel);

    // WebSocket /ws/terminal
    httpd_uri_t ws_term{};
    ws_term.uri = "/ws/terminal";
    ws_term.method = HTTP_GET;
    ws_term.is_websocket = true;
    ws_term.user_ctx = this;
    ws_term.handler = [](httpd_req_t* r) -> esp_err_t {
        if (r->method == HTTP_GET) return ESP_OK;
        auto* self = static_cast<WebServer*>(r->user_ctx);
        httpd_ws_frame_t pkt{};
        if (httpd_ws_recv_frame(r, &pkt, 0) != ESP_OK || pkt.len == 0 || pkt.len > 1024) {
            return ESP_OK;
        }
        std::string payload(pkt.len, '\0');
        pkt.payload = reinterpret_cast<uint8_t*>(payload.data());
        if (httpd_ws_recv_frame(r, &pkt, pkt.len) == ESP_OK) {
            std::string reply = self->handleTerminalWsMessage(
                payload, static_cast<uint64_t>(esp_timer_get_time() / 1000));
            httpd_ws_frame_t out{};
            out.type = HTTPD_WS_TYPE_TEXT;
            out.payload = reinterpret_cast<uint8_t*>(reply.data());
            out.len = reply.size();
            httpd_ws_send_frame(r, &out);
        }
        return ESP_OK;
    };
    httpd_register_uri_handler(srv, &ws_term);

    // Wildcard GET / POST / DELETE handlers for REST + embedded SPA
    httpd_uri_t get_any{"/*", HTTP_GET, dispatchHttp, this, false, false, nullptr};
    httpd_uri_t post_any{"/api/*", HTTP_POST, dispatchHttp, this, false, false, nullptr};
    httpd_uri_t del_any{"/api/*", HTTP_DELETE, dispatchHttp, this, false, false, nullptr};
    httpd_register_uri_handler(srv, &get_any);
    httpd_register_uri_handler(srv, &post_any);
    httpd_register_uri_handler(srv, &del_any);

    httpd_handle_ = srv;
#endif
    running_ = true;
    return true;
}

void WebServer::stop() {
#ifdef ESP_PLATFORM
    if (httpd_handle_) {
        httpd_stop(static_cast<httpd_handle_t>(httpd_handle_));
        httpd_handle_ = nullptr;
        std::lock_guard<std::mutex> lock(ws_mtx_);
        telemetry_ws_fds_.clear();
    }
#endif
    running_ = false;
}

#ifdef ESP_PLATFORM
namespace {
struct WsBroadcastJob {
    WebServer* server;
    httpd_handle_t hd;
    httpd_ws_type_t type;
    std::vector<uint8_t> payload;
};
} // namespace
#endif

void WebServer::broadcastWsText(const std::string& text_json) {
#ifdef ESP_PLATFORM
    if (!httpd_handle_ || text_json.empty()) return;
    {
        std::lock_guard<std::mutex> lock(ws_mtx_);
        if (telemetry_ws_fds_.empty()) return;
    }
    auto* job = new WsBroadcastJob{
        this,
        static_cast<httpd_handle_t>(httpd_handle_),
        HTTPD_WS_TYPE_TEXT,
        std::vector<uint8_t>(text_json.begin(), text_json.end())
    };
    auto worker = [](void* arg) {
        auto* j = static_cast<WsBroadcastJob*>(arg);
        if (!j) return;
        std::vector<int> fds;
        {
            std::lock_guard<std::mutex> lock(j->server->ws_mtx_);
            fds = j->server->telemetry_ws_fds_;
        }
        httpd_ws_frame_t pkt{};
        pkt.type = j->type;
        pkt.payload = j->payload.data();
        pkt.len = j->payload.size();
        std::vector<int> dead_fds;
        for (int fd : fds) {
            if (httpd_ws_get_fd_info(j->hd, fd) != HTTPD_WS_CLIENT_WEBSOCKET ||
                httpd_ws_send_frame_async(j->hd, fd, &pkt) != ESP_OK) {
                dead_fds.push_back(fd);
            }
        }
        if (!dead_fds.empty()) {
            std::lock_guard<std::mutex> lock(j->server->ws_mtx_);
            for (int dfd : dead_fds) {
                j->server->telemetry_ws_fds_.erase(
                    std::remove(j->server->telemetry_ws_fds_.begin(),
                                j->server->telemetry_ws_fds_.end(), dfd),
                    j->server->telemetry_ws_fds_.end());
            }
        }
        delete j;
    };
    if (httpd_queue_work(job->hd, worker, job) != ESP_OK) {
        delete job;
    }
#else
    (void)text_json;
#endif
}

void WebServer::broadcastWsBinary(const std::vector<uint8_t>& frame) {
#ifdef ESP_PLATFORM
    if (!httpd_handle_ || frame.empty()) return;
    {
        std::lock_guard<std::mutex> lock(ws_mtx_);
        if (telemetry_ws_fds_.empty()) return;
    }
    auto* job = new WsBroadcastJob{
        this,
        static_cast<httpd_handle_t>(httpd_handle_),
        HTTPD_WS_TYPE_BINARY,
        frame
    };
    auto worker = [](void* arg) {
        auto* j = static_cast<WsBroadcastJob*>(arg);
        if (!j) return;
        std::vector<int> fds;
        {
            std::lock_guard<std::mutex> lock(j->server->ws_mtx_);
            fds = j->server->telemetry_ws_fds_;
        }
        httpd_ws_frame_t pkt{};
        pkt.type = j->type;
        pkt.payload = j->payload.data();
        pkt.len = j->payload.size();
        std::vector<int> dead_fds;
        for (int fd : fds) {
            if (httpd_ws_get_fd_info(j->hd, fd) != HTTPD_WS_CLIENT_WEBSOCKET ||
                httpd_ws_send_frame_async(j->hd, fd, &pkt) != ESP_OK) {
                dead_fds.push_back(fd);
            }
        }
        if (!dead_fds.empty()) {
            std::lock_guard<std::mutex> lock(j->server->ws_mtx_);
            for (int dfd : dead_fds) {
                j->server->telemetry_ws_fds_.erase(
                    std::remove(j->server->telemetry_ws_fds_.begin(),
                                j->server->telemetry_ws_fds_.end(), dfd),
                    j->server->telemetry_ws_fds_.end());
            }
        }
        delete j;
    };
    if (httpd_queue_work(job->hd, worker, job) != ESP_OK) {
        delete job;
    }
#else
    (void)frame;
#endif
}

} // namespace web
} // namespace suara
