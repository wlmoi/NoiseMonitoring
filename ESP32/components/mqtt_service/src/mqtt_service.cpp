#include "mqtt_service.h"

#include <sstream>

#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "esp_crt_bundle.h"
#include "mqtt_client.h"
static const char* kTag = "mqtt_service";
#endif

namespace suara {
namespace mqtt {

MqttService::~MqttService() {
    stop();
}

bool MqttService::init(const MqttConfig& cfg) {
    stop();
    cfg_ = cfg;
    if (cfg_.max_offline_queue < 4) cfg_.max_offline_queue = 64;
    initialized_ = true;
    return true;
}

bool MqttService::start() {
    if (!initialized_ || !cfg_.enabled || cfg_.broker_uri.empty()) {
        return false;
    }

#ifdef ESP_PLATFORM
    std::string lwt_topic = telemetry::topicV2(cfg_.device_id, "status");
    esp_mqtt_client_config_t mcfg{};
    mcfg.broker.address.uri = cfg_.broker_uri.c_str();
    if (cfg_.use_tls) {
        mcfg.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
    }
    if (cfg_.port > 0) {
        mcfg.broker.address.port = cfg_.port;
    }
    mcfg.credentials.client_id = cfg_.client_id.c_str();
    if (!cfg_.username.empty()) {
        mcfg.credentials.username = cfg_.username.c_str();
    }
    if (!cfg_.password.empty()) {
        mcfg.credentials.authentication.password = cfg_.password.c_str();
    }
    mcfg.session.last_will.topic = lwt_topic.c_str();
    mcfg.session.last_will.msg = "{\"status\":\"offline\"}";
    mcfg.session.last_will.qos = 1;
    mcfg.session.last_will.retain = 1;
    mcfg.network.disable_auto_reconnect = false;

    esp_mqtt_client_handle_t client = esp_mqtt_client_init(&mcfg);
    if (!client) {
        ESP_LOGE(kTag, "esp_mqtt_client_init failed");
        return false;
    }
    esp_mqtt_client_register_event(
        client, MQTT_EVENT_ANY,
        [](void* arg, esp_event_base_t, int32_t event_id, void*) {
            auto* self = static_cast<MqttService*>(arg);
            if (event_id == MQTT_EVENT_CONNECTED) {
                self->connected_ = true;
                std::string online_topic = telemetry::topicV2(self->cfg_.device_id, "status");
                self->enqueue(online_topic, "{\"status\":\"online\"}", 1, true);
            } else if (event_id == MQTT_EVENT_DISCONNECTED) {
                self->connected_ = false;
            }
        },
        this);
    esp_mqtt_client_start(client);
    client_handle_ = client;
    return true;
#else
    return true;
#endif
}

void MqttService::stop() {
#ifdef ESP_PLATFORM
    if (client_handle_) {
        auto client = static_cast<esp_mqtt_client_handle_t>(client_handle_);
        esp_mqtt_client_stop(client);
        esp_mqtt_client_destroy(client);
        client_handle_ = nullptr;
    }
#endif
    connected_ = false;
}

bool MqttService::enqueue(const std::string& topic, const std::string& payload, uint8_t qos, bool retain) {
    if (topic.empty() || payload.empty()) return false;
    std::lock_guard<std::mutex> lock(mtx_);
    if (queue_.size() >= cfg_.max_offline_queue) {
        queue_.pop_front(); // Drop oldest to bound memory strictly
        dropped_overflow_++;
    }
    QueuedMqttMessage msg{};
    msg.seq = ++seq_;
    msg.topic = topic;
    msg.payload = payload;
    msg.qos = qos;
    msg.retain = retain;
    queue_.push_back(std::move(msg));
    return true;
}

bool MqttService::publishMeasurement(const MeasurementRecord& rec, const telemetry::DeviceContext& ctx) {
    bool any_enqueued = false;
    if (cfg_.publish_legacy_topic) {
        auto legacy = telemetry::serializeLegacyMqtt(rec, ctx, ++tanda_);
        if (legacy.publishable) {
            any_enqueued |= enqueue(legacy.topic, legacy.payload_json, cfg_.qos, false);
        } else {
            rejected_invalid_++;
        }
    }
    if (cfg_.publish_v2_topics) {
        auto published = ctx;
        if (!cfg_.include_gps) published.gps.valid = false;
        const std::string m_json = telemetry::serializeV2Measurement(rec, published);
        const std::string o_json = telemetry::serializeV2Octave(rec, ctx);
        any_enqueued |= enqueue(telemetry::topicV2(cfg_.device_id, "measurement"), m_json, cfg_.qos, false);
        any_enqueued |= enqueue(telemetry::topicV2(cfg_.device_id, "octave"), o_json, cfg_.qos, false);
    }
    return any_enqueued;
}

size_t MqttService::flushQueue(const std::function<bool(const QueuedMqttMessage&)>& custom_sender) {
    size_t sent = 0;
    while (true) {
        QueuedMqttMessage msg;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (queue_.empty()) break;
            if (!custom_sender && !connected_) break;
            msg = queue_.front();
        }

        bool ok = false;
        if (custom_sender) {
            ok = custom_sender(msg);
        } else {
#ifdef ESP_PLATFORM
            if (client_handle_ && connected_) {
                int mid = esp_mqtt_client_publish(
                    static_cast<esp_mqtt_client_handle_t>(client_handle_),
                    msg.topic.c_str(), msg.payload.c_str(),
                    static_cast<int>(msg.payload.size()),
                    msg.qos, msg.retain ? 1 : 0);
                ok = (mid >= 0);
            }
#endif
        }

        if (ok) {
            std::lock_guard<std::mutex> lock(mtx_);
            if (!queue_.empty()) queue_.pop_front();
            tx_ok_++;
            sent++;
        } else {
            tx_err_++;
            break;
        }
    }
    return sent;
}

MqttStats MqttService::stats() const {
    std::lock_guard<std::mutex> lock(mtx_);
    MqttStats s{};
    s.connected = connected_;
    s.tx_ok = tx_ok_;
    s.tx_err = tx_err_;
    s.dropped_overflow = dropped_overflow_;
    s.rejected_invalid = rejected_invalid_;
    s.queued_count = static_cast<uint32_t>(queue_.size());
    return s;
}

std::string MqttService::statusJson() const {
    const MqttStats s = stats();
    std::ostringstream oss;
    oss << "{\"enabled\":" << (cfg_.enabled ? "true" : "false")
        << ",\"connected\":" << (s.connected ? "true" : "false")
        << ",\"broker_uri\":\"" << cfg_.broker_uri << "\""
        << ",\"qos\":" << static_cast<int>(cfg_.qos)
        << ",\"legacy_topic\":\"" << telemetry::kLegacyMqttTopic << "\""
        << ",\"tx_ok\":" << s.tx_ok
        << ",\"tx_err\":" << s.tx_err
        << ",\"dropped_overflow\":" << s.dropped_overflow
        << ",\"rejected_invalid\":" << s.rejected_invalid
        << ",\"queued\":" << s.queued_count << "}";
    return oss.str();
}

} // namespace mqtt
} // namespace suara
