#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "suara_types.h"
#include "audio_integrity.h"
#include "gps_driver.h"
#include "power_monitor.h"
#include "system_health.h"
#include "audio_classifier.h"
#include "object_tracker.h"
#include "sensor_fusion.h"

namespace suara {
namespace telemetry {

static constexpr const char* kLegacyMqttTopic = "kebisingan/alat1";
static constexpr uint32_t    kSchemaV2Version = 2u;

// Exact 31 legacy frequency keys from New_Software/config/telemetry.py
static constexpr const char* kLegacyFrequencyKeys[kOctaveBandCount] = {
    "freq_00020", "freq_00025", "freq_00031_5", "freq_00040", "freq_00050",
    "freq_00063", "freq_00080", "freq_00100",   "freq_00125", "freq_00160",
    "freq_00200", "freq_00250", "freq_00315",   "freq_00400", "freq_00500",
    "freq_00630", "freq_00800", "freq_01000",   "freq_01250", "freq_01600",
    "freq_02000", "freq_02500", "freq_03150",   "freq_04000", "freq_05000",
    "freq_06300", "freq_08000", "freq_10000",   "freq_12500", "freq_16000",
    "freq_20000"
};

struct DeviceContext {
    std::string device_id = "dev_001";
    std::string firmware_version = "2.0.0";
    std::string operating_mode = "FULL_MULTIMODAL";
    int legacy_calib_mode = 0; // 0 = minute streaming, 1 = 1s calibration mode
    gps::GpsFix gps{};
    power::PowerReading power{};
    audio::AudioIntegrityCounters audio_integrity{};
    bool mic_connected = false;
    bool using_right_slot = false;
    int audio_sck_pin = 42;
    int audio_ws_pin = 40;
    int audio_sd_pin = 41;
    uint32_t left_nonzero = 0;
    uint32_t right_nonzero = 0;
    int32_t left_peak_abs = 0;
    int32_t right_peak_abs = 0;
    uint32_t raw_left0 = 0;
    uint32_t raw_right0 = 0;
    health::GovernorState governor_state = health::GovernorState::NORMAL;
    AudioClassificationResult audio_class{};
    TrackerFrameOutput tracker{};
    bool camera_available = false;
    float vision_fps = 0.0f;
    bool mqtt_connected = false;
    std::string mqtt_topic = kLegacyMqttTopic;
    uint64_t mqtt_tx_ok = 0;
    uint64_t mqtt_tx_err = 0;
    uint32_t mqtt_queued = 0;
};

struct LegacySerializationResult {
    bool publishable = false; // False if any required acoustic metric is NaN/invalid (never emits fake 0/14.9 dB)
    std::string topic = kLegacyMqttTopic;
    std::string payload_json;
    std::string reject_reason;
};

// Format QualityFlagBits bitmask as JSON array of strings (e.g. ["UNCALIBRATED","FACTORY_ESTIMATE"])
std::string formatQualityFlagsArray(uint32_t flags);

// Single-source-of-truth serializers reading directly from MeasurementRecord:

// 1. Legacy MQTT serializer (kebisingan/alat1, exact 41 fields)
LegacySerializationResult serializeLegacyMqtt(const MeasurementRecord& rec,
                                              const DeviceContext& ctx,
                                              uint64_t tanda_seq);

// 2. Versioned Schema v2 MQTT serializers (suara/{device_id}/*)
std::string topicV2(const std::string& device_id, const char* channel);
std::string serializeV2Measurement(const MeasurementRecord& rec, const DeviceContext& ctx);
std::string serializeV2Octave(const MeasurementRecord& rec, const DeviceContext& ctx);
std::string serializeV2Event(const FusedEventRecord& ev, const DeviceContext& ctx);
std::string serializeV2Health(const health::ResourceGovernor& gov, const DeviceContext& ctx);
std::string serializeV2Calibration(const CalibrationProfile& cal, const DeviceContext& ctx);
std::string serializeV2Standards(const health::ResourceGovernor& gov, const DeviceContext& ctx);

// 3. Web UI /api/metrics JSON serializer matching exact web-ui contract (#8)
std::string serializeWebMetricsJson(const MeasurementRecord& rec,
                                    const DeviceContext& ctx,
                                    const std::vector<FusedEventRecord>& recent_events,
                                    const char* octave_weighting = "Z",
                                    const char* octave_window = "1s");

// 4. WebSocket binary frame encoder matching web-ui contract (#8)
// 16-byte LE header: magic(0x5355), frame_type(1=FFT,2=Waveform,3=Octave31), flags, seq, fs, count, meta
enum class WsBinaryFrameType : uint8_t {
    FFT_FLOAT32 = 1,
    WAVEFORM_MINMAX_I16 = 2,
    OCTAVE31_FLOAT32 = 3,
};

std::vector<uint8_t> encodeWsBinaryFft(uint32_t seq, uint32_t fs_hz, uint16_t fft_size,
                                       const float* bins, uint16_t bin_count, uint8_t flags);
std::vector<uint8_t> encodeWsBinaryWaveform(uint32_t seq, uint32_t fs_hz, uint16_t samples_per_bin,
                                            const int16_t* minmax_pairs, uint16_t point_count, uint8_t flags);
std::vector<uint8_t> encodeWsBinaryOctave31(uint32_t seq, uint32_t fs_hz,
                                            const float bands[kOctaveBandCount], uint8_t flags);

} // namespace telemetry
} // namespace suara
