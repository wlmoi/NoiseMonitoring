#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "suara_types.h"
#include "board_config.h"
#include "audio_driver.h"
#include "audio_integrity.h"
#include "recorder.h"
#include "data_logger.h"
#include "camera_driver.h"
#include "gps_driver.h"
#include "power_monitor.h"
#include "environmental_sensor.h"
#include "soundscape.h"
#include "telemetry.h"
#include "mqtt_service.h"
#include "network_manager.h"
#include "system_health.h"
#include "audio_classifier.h"
#include "object_tracker.h"
#include "sensor_fusion.h"

namespace suara {
namespace cli {

enum class OutputSeverity : uint8_t {
    INFO = 0,
    OK = 1,
    WARN = 2,
    ERR = 3,
    DEBUG = 4,
};

struct CommandResult {
    bool ok = true;
    OutputSeverity severity = OutputSeverity::OK;
    std::string text;
};

struct TerminalContext {
    const MeasurementRecord* latest_record = nullptr;
    const CalibrationProfile* active_cal = nullptr;
    const telemetry::DeviceContext* device_ctx = nullptr;
    audio::AudioDriver* audio_driver = nullptr;
    recorder::WavRecorder* recorder = nullptr;
    logger::DataLogger* data_logger = nullptr;
    camera::CameraDriver* camera = nullptr;
    gps::GpsDriver* gps = nullptr;
    power::PowerMonitor* power = nullptr;
    env::EnvironmentalSensor* env_sensor = nullptr;
    soundscape::SoundscapeAnalyzer* soundscape = nullptr;
    mqtt::MqttService* mqtt = nullptr;
    net::NetworkManager* network = nullptr;
    health::ResourceGovernor* governor = nullptr;
    AudioClassifier* audio_classifier = nullptr;
    ObjectTracker* object_tracker = nullptr;
    SensorFusion* sensor_fusion = nullptr;

    // Action hooks wired to suara_app (or test stubs on host)
    std::function<bool(const std::string& interval)> on_set_interval;
    std::function<bool(const std::string& mode)> on_set_integration_mode;
    std::function<bool(const std::string& weighting)> on_set_weighting;
    std::function<bool(uint16_t fft_size)> on_set_fft_size;
    std::function<bool()> on_reset_session;
    std::function<bool(const std::string& action)> on_calibration_action;
    std::function<gps::GpsFix()> on_gps_status;
    std::function<std::string()> on_run_selftest;
    std::function<std::string()> on_run_benchmark;
    std::function<void()> on_reboot;
    std::function<bool(bool enable)> on_set_ai_enabled;
};

class Terminal {
public:
    Terminal();

    void bindContext(const TerminalContext& ctx) { ctx_ = ctx; }
    const TerminalContext& context() const { return ctx_; }

    // Execute a single command line (shared by WebSocket /ws/terminal and USB Serial/JTAG)
    CommandResult execute(const std::string& line, bool usb_serial = false);

    // Format CommandResult as WebSocket /ws/terminal JSON frame
    static std::string formatWsOutputJson(const CommandResult& res, uint64_t ts_ms);

    // List all registered top-level command names (for tab-completion / help)
    std::vector<std::string> registeredCommands() const;

    // Poll USB Serial/JTAG console (no-op on host)
    void pollUsbSerial();

private:
    struct CommandEntry {
        std::string name;
        std::string usage;
        std::string description;
        std::function<CommandResult(const std::vector<std::string>&)> handler;
    };

    void registerBuiltinCommands();
    static std::vector<std::string> tokenize(const std::string& line);
    static const char* severityString(OutputSeverity s);

    TerminalContext ctx_{};
    std::vector<CommandEntry> commands_;
    std::string serial_rx_buf_;
};

} // namespace cli
} // namespace suara
