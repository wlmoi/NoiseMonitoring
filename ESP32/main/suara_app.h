#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "suara_types.h"
#include "acoustic_engine.h"
#include "board_config.h"
#include "audio_integrity.h"
#include "audio_driver.h"
#include "recorder.h"
#include "data_logger.h"
#include "camera_driver.h"
#include "gps_driver.h"
#include "power_monitor.h"
#include "environmental_sensor.h"
#include "soundscape.h"
#include "audio_classifier.h"
#include "vision_classifier.h"
#include "object_tracker.h"
#include "sensor_fusion.h"
#include "telemetry.h"
#include "mqtt_service.h"
#include "network_manager.h"
#include "web_server.h"
#include "terminal.h"
#include "system_health.h"
#include "selftest.h"

namespace suara {

enum class OperatingMode : uint8_t {
    FULL_MULTIMODAL = 0,       // Default: Precision SLM + Audio AI + Vision + Web + MQTT + Logger
    PRECISION_SLM = 1,         // Max headroom: Precision metrology + Web + Logger only
    ACOUSTIC_INTELLIGENCE = 2, // Precision SLM + Audio AI + Tonal/Events (Camera off)
    TRAFFIC_VISION = 3,        // Precision SLM + OV5640 CV + Tracker + Fusion
    AUTOMATIC_CALIBRATION = 4, // 1s cadence calibration workflow
    RECORDING = 5,             // Prioritizes WAV recording + metrology
    DIAGNOSTICS = 6,           // Self-test & bench verification
    LOW_POWER_MONITORING = 7,  // Reduced Web/Vision duty cycle, metrology + logger active
};

const char* operatingModeToString(OperatingMode m);
bool parseOperatingMode(const std::string& name, OperatingMode& out);

class SuaraApp {
public:
    SuaraApp();
    ~SuaraApp();

    // Initialize all subsystems (NVS, storage, audio, DSP, AI, camera, network, web, terminal, governor)
    bool init(const board::BoardRuntimeConfig& hw_cfg = board::BoardRuntimeConfig{},
              const std::string& journal_path = "/storage/suara_journal.bin",
              const std::string& host_cal_path = "");

    // Start FreeRTOS tasks on ESP32-S3 (Core 1 audio/DSP prio 20; Core 0 web/telemetry/AI/vision)
    bool startTasks();
    void stop();

    // Dynamic operating mode switching without reflashing
    bool setOperatingMode(OperatingMode mode);
    OperatingMode operatingMode() const { return mode_.load(); }

    // Portable single-step entry points (also called by FreeRTOS tasks & host integration tests)
    bool stepAudioBlock();
    void stepMaintenance1Hz();
    void broadcastLiveWaveform();
    void stepAudioAi();
    void stepVisionFrame();

    // Direct subsystem accessors for tests & inspection
    AcousticEngine& acousticEngine() { return *dsp_; }
    audio::AudioDriver& audioDriver() { return audio_; }
    recorder::WavRecorder& recorder() { return recorder_; }
    logger::DataLogger& dataLogger() { return logger_; }
    mqtt::MqttService& mqttService() { return mqtt_; }
    web::WebServer& webServer() { return web_; }
    cli::Terminal& terminal() { return terminal_; }
    health::ResourceGovernor& governor() { return governor_; }
    const health::PostReport& postReport() const { return post_report_; }
    const MeasurementRecord& latestRecord() const { return latest_record_; }

private:
    void wireTerminalAndWebCallbacks();
    void appendCurrentJournalRecord();
    std::string buildStatusJson() const;
    std::string buildVisionStatusJson() const;
    bool applyVisionConfig(const std::string& body);
    std::vector<uint8_t> buildVisionPreview() const;
    bool visionPolicyAllowsCapture() const;

    board::BoardRuntimeConfig hw_cfg_{};
    std::atomic<OperatingMode> mode_{OperatingMode::FULL_MULTIMODAL};
    std::atomic<bool> running_{false};
    std::atomic<bool> ai_enabled_{true};
    std::string host_cal_path_;

    audio::AudioDriver audio_;
    AcousticEngine* dsp_ = nullptr; // Allocated in Octal PSRAM on ESP32-S3 (keeps internal DRAM lean)
    recorder::WavRecorder recorder_;
    logger::DataLogger logger_;
    camera::CameraDriver camera_;
    gps::GpsDriver gps_;
    power::PowerMonitor power_;
    env::EnvironmentalSensor env_sensor_;
    soundscape::SoundscapeAnalyzer soundscape_;

    AudioClassifier audio_clf_;
    VisionWorkingBuffers* vision_bufs_ = nullptr;
    VisionClassifier* vision_clf_ = nullptr;
    ObjectTracker tracker_;
    mutable std::mutex vision_mtx_;
    mutable std::mutex vision_preview_mtx_;
    TrackerFrameOutput vision_tracks_{};  // Preview and REST only, guarded by vision_preview_mtx_.
    uint8_t* vision_preview_gray_ = nullptr;
    uint64_t vision_last_frame_us_ = 0;
    uint64_t vision_frames_ = 0;
    uint32_t vision_process_us_ = 0;
    float vision_measured_fps_ = 0.0f;
    int vision_exposure_ = 0;  // Guarded by vision_mtx_.
    std::atomic<int> vision_target_fps_{5};
    std::atomic<health::GovernorState> vision_governor_state_{health::GovernorState::NORMAL};
    SensorFusion fusion_;

    mqtt::MqttService mqtt_;
    net::NetworkManager network_;
    web::WebServer web_;
    cli::Terminal terminal_;
    health::ResourceGovernor governor_;
    health::PostReport post_report_{};

    mutable std::mutex state_mtx_;
    MeasurementRecord latest_record_{};
    CalibrationProfile active_cal_{};
    int mode_b_request_ = 0; // 94/114: start; -1: abort. Guarded by state_mtx_.
    ModeBCalDiagnostics mode_b_status_{};
    bool mode_b_running_ = false; // Guarded by state_mtx_.
    uint64_t mode_b_started_us_ = 0; // Audio task only.
    telemetry::DeviceContext device_ctx_{};
    std::vector<FusedEventRecord> recent_events_;

    // DSP timing metrics
    float last_dsp_ms_ = 0.0f;
    float peak_dsp_ms_ = 0.0f;
    uint64_t dsp_misses_ = 0;
    uint64_t blocks_since_1hz_ = 0;
    uint32_t ws_bin_seq_ = 0;
    uint32_t maint_ticks_ = 0;
    uint8_t fft_unit_code_ = 0; // 0=dB SPL, 1=dBFS, 2=PSD
    uint8_t* vision_gray_160x120_ = nullptr; // Allocated in PSRAM on ESP32-S3
};

} // namespace suara
