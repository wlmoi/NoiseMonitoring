#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>

#include "telemetry.h"

namespace suara {
namespace mqtt {

struct MqttConfig {
    bool enabled = false;           // Disabled until broker configured (never hardcoded localhost!)
    std::string broker_uri;         // e.g. "mqtt://broker.example.org:1883" or "mqtts://..."
    uint16_t port = 1883;
    std::string username;
    std::string password;
    bool use_tls = false;
    std::string client_id = "suara-esp32s3-001";
    std::string device_id = "dev_001";
    uint8_t qos = 1;                // QoS 1 default
    bool publish_legacy_topic = true; // kebisingan/alat1
    bool include_gps = true;
    bool publish_v2_topics = true;    // suara/{device_id}/*
    size_t max_offline_queue = 64;    // Bounded offline queue
};

struct QueuedMqttMessage {
    uint64_t seq = 0;
    std::string topic;
    std::string payload;
    uint8_t qos = 1;
    bool retain = false;
};

struct MqttStats {
    bool connected = false;
    uint64_t tx_ok = 0;
    uint64_t tx_err = 0;
    uint64_t dropped_overflow = 0;
    uint64_t rejected_invalid = 0;
    uint32_t queued_count = 0;
};

class MqttService {
public:
    MqttService() = default;
    ~MqttService();

    bool init(const MqttConfig& cfg);
    bool start();
    void stop();

    // Non-blocking enqueue into bounded offline queue (safe to call from telemetry/UI tasks)
    bool enqueue(const std::string& topic, const std::string& payload, uint8_t qos = 1, bool retain = false);

    // High-level publish helper from single-source-of-truth MeasurementRecord
    bool publishMeasurement(const MeasurementRecord& rec, const telemetry::DeviceContext& ctx);

    // Drain queued messages using active ESP-IDF client or optional custom transport callback (for host tests)
    size_t flushQueue(const std::function<bool(const QueuedMqttMessage&)>& custom_sender = nullptr);

    void setConnectedForTest(bool connected) { connected_ = connected; }
    const MqttConfig& config() const { return cfg_; }
    MqttStats stats() const;
    std::string statusJson() const;

private:
    MqttConfig cfg_{};
    bool initialized_ = false;
    bool connected_ = false;
    uint64_t seq_ = 0;
    uint64_t tanda_ = 0;
    uint64_t tx_ok_ = 0;
    uint64_t tx_err_ = 0;
    uint64_t dropped_overflow_ = 0;
    uint64_t rejected_invalid_ = 0;

    mutable std::mutex mtx_;
    std::deque<QueuedMqttMessage> queue_;

#ifdef ESP_PLATFORM
    void* client_handle_ = nullptr;
#endif
};

} // namespace mqtt
} // namespace suara
