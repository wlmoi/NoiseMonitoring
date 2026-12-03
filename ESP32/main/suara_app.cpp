#include "suara_app.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include "cJSON.h"
#include <ctime>
#include <cstring>
#include <memory>
#include <new>
#include <sstream>

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#include "driver/uart.h"
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_spiffs.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
static const char* kTag = "suara_app";
#endif

namespace suara {

const char* operatingModeToString(OperatingMode m) {
    switch (m) {
        case OperatingMode::FULL_MULTIMODAL:       return "FULL_MULTIMODAL";
        case OperatingMode::PRECISION_SLM:         return "PRECISION_SLM";
        case OperatingMode::ACOUSTIC_INTELLIGENCE: return "ACOUSTIC_INTELLIGENCE";
        case OperatingMode::TRAFFIC_VISION:        return "TRAFFIC_VISION";
        case OperatingMode::AUTOMATIC_CALIBRATION: return "AUTOMATIC_CALIBRATION";
        case OperatingMode::RECORDING:             return "RECORDING";
        case OperatingMode::DIAGNOSTICS:           return "DIAGNOSTICS";
        case OperatingMode::LOW_POWER_MONITORING:  return "LOW_POWER_MONITORING";
    }
    return "FULL_MULTIMODAL";
}

bool parseOperatingMode(const std::string& name, OperatingMode& out) {
    if (name == "FULL_MULTIMODAL")       { out = OperatingMode::FULL_MULTIMODAL; return true; }
    if (name == "PRECISION_SLM")         { out = OperatingMode::PRECISION_SLM; return true; }
    if (name == "ACOUSTIC_INTELLIGENCE") { out = OperatingMode::ACOUSTIC_INTELLIGENCE; return true; }
    if (name == "TRAFFIC_VISION")        { out = OperatingMode::TRAFFIC_VISION; return true; }
    if (name == "AUTOMATIC_CALIBRATION") { out = OperatingMode::AUTOMATIC_CALIBRATION; return true; }
    if (name == "RECORDING")             { out = OperatingMode::RECORDING; return true; }
    if (name == "DIAGNOSTICS")           { out = OperatingMode::DIAGNOSTICS; return true; }
    if (name == "LOW_POWER_MONITORING")  { out = OperatingMode::LOW_POWER_MONITORING; return true; }
    return false;
}

SuaraApp::SuaraApp() = default;

SuaraApp::~SuaraApp() {
    stop();
    delete vision_clf_;
    vision_clf_ = nullptr;
#ifdef ESP_PLATFORM
    if (dsp_) {
        dsp_->~AcousticEngine();
        heap_caps_free(dsp_);
        dsp_ = nullptr;
    }
    if (vision_bufs_) {
        heap_caps_free(vision_bufs_);
        vision_bufs_ = nullptr;
    }
    heap_caps_free(vision_gray_160x120_);
    heap_caps_free(vision_preview_gray_);
    vision_gray_160x120_ = nullptr;
    vision_preview_gray_ = nullptr;
#else
    delete dsp_;
    dsp_ = nullptr;
    delete vision_bufs_;
    vision_bufs_ = nullptr;
    delete[] vision_gray_160x120_;
    delete[] vision_preview_gray_;
    vision_gray_160x120_ = nullptr;
    vision_preview_gray_ = nullptr;
#endif
}

bool SuaraApp::init(const board::BoardRuntimeConfig& hw_cfg,
                    const std::string& journal_path,
                    const std::string& host_cal_path) {
    hw_cfg_ = hw_cfg;
    host_cal_path_ = host_cal_path;

    bool psram_ok = true;
    bool storage_ok = false;

#ifdef ESP_PLATFORM
    // 1. Initialize NVS (default + dedicated cal_nvs partition)
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_err = nvs_flash_init();
    }
    nvs_flash_init_partition("cal_nvs");

    // 2. Mount SPIFFS storage partition for power-loss-resilient journal
    esp_vfs_spiffs_conf_t spiffs_cfg{};
    spiffs_cfg.base_path = "/storage";
    spiffs_cfg.partition_label = "storage";
    spiffs_cfg.max_files = 8;
    spiffs_cfg.format_if_mount_failed = true;
    storage_ok = (esp_vfs_spiffs_register(&spiffs_cfg) == ESP_OK);

    // 3. Configure BOTH UART0 and USB Serial/JTAG for interactive engineering terminal
    if (!uart_is_driver_installed(UART_NUM_0)) {
        uart_driver_install(UART_NUM_0, 512, 0, 0, nullptr, 0);
    }
    usb_serial_jtag_driver_config_t usb_cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    usb_serial_jtag_driver_install(&usb_cfg);

    // 4. Verify Octal PSRAM and allocate large DSP & Vision working buffers in PSRAM
    psram_ok = (heap_caps_get_total_size(MALLOC_CAP_SPIRAM) > 0);
    const uint32_t big_caps = psram_ok ? MALLOC_CAP_SPIRAM : MALLOC_CAP_INTERNAL;
    if (!dsp_) {
        void* dsp_mem = heap_caps_calloc(1, sizeof(AcousticEngine), big_caps);
        if (!dsp_mem) return false;
        dsp_ = new (dsp_mem) AcousticEngine();
    }
    // Use the classifier workspace reserved in external BSS on this single app instance.
    if (!vision_gray_160x120_) {
        vision_gray_160x120_ = static_cast<uint8_t*>(
            heap_caps_calloc(kVisionMaxPixels, sizeof(uint8_t), big_caps));
    }
    if (!vision_preview_gray_) {
        vision_preview_gray_ = static_cast<uint8_t*>(heap_caps_calloc(kVisionMaxPixels, sizeof(uint8_t), big_caps));
    }
#else
    if (!dsp_) dsp_ = new AcousticEngine();
    if (!vision_bufs_) vision_bufs_ = new VisionWorkingBuffers{};
    if (!vision_gray_160x120_) vision_gray_160x120_ = new uint8_t[kVisionMaxPixels]{};
    if (!vision_preview_gray_) vision_preview_gray_ = new uint8_t[kVisionMaxPixels]{};
    storage_ok = true;
#endif

    vision_clf_ = new VisionClassifier(vision_bufs_);
    auto tracker_config = tracker_.config();
    tracker_config.roi = vision_clf_->config().roi;
    tracker_.set_config(tracker_config);
    audio_clf_.load_default_prototype_model();

    // 5. Open power-loss-resilient journal (trims corrupted tail if any)
    if (!journal_path.empty()) {
        storage_ok = logger_.openJournal(journal_path, nullptr);
    }

    // 6. Initialize Acoustic Engine + load persisted calibration if available (up to 8 SOS sections)
    AcousticEngineConfig dsp_cfg{};
    dsp_cfg.sample_rate_hz = static_cast<double>(kSampleRateHz);
    dsp_cfg.fft_size = static_cast<uint16_t>(kDefaultFftSize);
    dsp_cfg.primary_interval = IntervalId::INT_60S;
    dsp_cfg.integration_mode = IntegrationMode::ROLLING;
    dsp_->init(dsp_cfg);

    logger::CalibrationNvsBlob cal_blob{};
    if (logger::DataLogger::loadCalibrationProfile(cal_blob, host_cal_path_)) {
        CalibrationProfile prof = dsp_->calibration().active_profile();
        prof.sensitivity_dbfs_at_94db = cal_blob.sensitivity_dbfs_at_94db;
        prof.pa_per_norm_unit = cal_blob.gain_linear;
        prof.validation_passed = (cal_blob.verified != 0);
        const uint8_t n_sos = (cal_blob.num_sos_sections <= kMaxCompSosSections)
                                  ? static_cast<uint8_t>(cal_blob.num_sos_sections)
                                  : static_cast<uint8_t>(kMaxCompSosSections);
        prof.comp_sos_count = n_sos;
        prof.comp_enabled = (n_sos > 0);
        for (uint8_t i = 0; i < n_sos; ++i) {
            const double a0 = (std::fabs(cal_blob.sos_coeffs[i][3]) > 1e-12)
                                  ? cal_blob.sos_coeffs[i][3]
                                  : 1.0;
            prof.comp_sos[i].b0 = cal_blob.sos_coeffs[i][0] / a0;
            prof.comp_sos[i].b1 = cal_blob.sos_coeffs[i][1] / a0;
            prof.comp_sos[i].b2 = cal_blob.sos_coeffs[i][2] / a0;
            prof.comp_sos[i].a1 = cal_blob.sos_coeffs[i][4] / a0;
            prof.comp_sos[i].a2 = cal_blob.sos_coeffs[i][5] / a0;
        }
        dsp_->load_calibration_profile(prof);
    }
    active_cal_ = dsp_->calibration().active_profile();

    // 7. Initialize Optional Peripherals first so we know if OV5640 camera pins (4-18) are active
    camera::CameraConfig cam_cfg{};
    cam_cfg.enabled = hw_cfg_.camera_enabled;
    cam_cfg.pixel_mode = camera::PixelMode::GRAYSCALE_QVGA;
    bool camera_ok = camera_.init(cam_cfg);

    gps_.init(hw_cfg_.gps_enabled);
    power_.init(hw_cfg_.power_monitor_enabled);
    env_sensor_.init(hw_cfg_.env_sensor_enabled);

    // 8. Initialize Audio Driver (48 kHz 24-bit I2S0 on the configured board pins)
    audio::AudioDriverConfig acfg{};
    acfg.sample_rate_hz = kSampleRateHz;
    acfg.sck_pin = board::kI2sSckPin;
    acfg.ws_pin  = board::kI2sWsPin;
    acfg.sd_pin  = board::kI2sSdPin;
    bool audio_ok = audio_.init(acfg) && audio_.start();
#ifdef ESP_PLATFORM
    if (audio_ok) {
        // Wait >120 ms (INMP441 datasheet wakeup = 85.3 ms / 4096 WS cycles) and inspect 4 blocks
        auto probe_blk = std::make_unique<audio::AudioBlock>();
        for (int i = 0; i < 14; ++i) {
            audio_.readBlock(*probe_blk, 30);
        }
        const auto& sd = audio_.slotDiagnostics();
        if (sd.left_nonzero == 0 && sd.right_nonzero == 0) {
            ESP_LOGW(kTag, "No signal at startup on configured I2S pins (SCLK=%d, WS=%d, SD=%d); keeping board pin routing",
                     audio_.sckPin(), audio_.wsPin(), audio_.sdPin());
        } else {
            ESP_LOGI(kTag, "INMP441 ACTIVE on default pins SCK=%d WS=%d SD=%d (slot=%s Lnz=%lu Rnz=%lu Lpk=%ld Rpk=%ld)",
                     audio_.sckPin(), audio_.wsPin(), audio_.sdPin(),
                     sd.using_right_slot ? "RIGHT" : "LEFT",
                     static_cast<unsigned long>(sd.left_nonzero), static_cast<unsigned long>(sd.right_nonzero),
                     static_cast<long>(sd.left_peak_abs), static_cast<long>(sd.right_peak_abs));
        }
    }
#endif
    device_ctx_.audio_sck_pin = audio_.sckPin();
    device_ctx_.audio_ws_pin  = audio_.wsPin();
    device_ctx_.audio_sd_pin  = audio_.sdPin();

    // 9. Initialize Network (NVS -> Kconfig defaults -> SoftAP fallback), MQTT, Web Server
    net::NetworkConfig ncfg{};
    ncfg.enable_softap_fallback = true;
#ifdef CONFIG_SUARA_AP_SSID
    if (std::strlen(CONFIG_SUARA_AP_SSID) > 0) ncfg.ap_ssid = CONFIG_SUARA_AP_SSID;
#endif
#ifdef CONFIG_SUARA_AP_PASSWORD
    ncfg.ap_password = CONFIG_SUARA_AP_PASSWORD;
#endif
#ifdef CONFIG_SUARA_MDNS_HOSTNAME
    if (std::strlen(CONFIG_SUARA_MDNS_HOSTNAME) > 0) ncfg.mdns_hostname = CONFIG_SUARA_MDNS_HOSTNAME;
#endif
    std::string saved_ssid, saved_pass;
    if (network_.loadCredentialsFromNvs(saved_ssid, saved_pass) && !saved_ssid.empty()) {
        ncfg.sta_ssid = saved_ssid;
        ncfg.sta_password = saved_pass;
        ncfg.enable_sta = true;
    } else {
#ifdef CONFIG_SUARA_WIFI_SSID
        if (std::strlen(CONFIG_SUARA_WIFI_SSID) > 0) {
            ncfg.sta_ssid = CONFIG_SUARA_WIFI_SSID;
#ifdef CONFIG_SUARA_WIFI_PASSWORD
            ncfg.sta_password = CONFIG_SUARA_WIFI_PASSWORD;
#endif
            ncfg.enable_sta = true;
        }
#endif
    }
    network_.init(ncfg);
    network_.start();

    mqtt::MqttConfig mcfg{};
    mcfg.device_id = device_ctx_.device_id;
#ifdef CONFIG_SUARA_CLOUD_MQTT_URI
    mcfg.broker_uri = CONFIG_SUARA_CLOUD_MQTT_URI;
    mcfg.username = CONFIG_SUARA_CLOUD_MQTT_USERNAME;
    mcfg.password = CONFIG_SUARA_CLOUD_MQTT_PASSWORD;
    mcfg.enabled = mcfg.broker_uri.rfind("mqtts://", 0) == 0 &&
                   !mcfg.username.empty() && !mcfg.password.empty();
    mcfg.use_tls = mcfg.enabled;
    mcfg.port = 0;  // Respect the port in the URI.
    mcfg.publish_legacy_topic = false;
    mcfg.include_gps = false;
    if (!mcfg.enabled && !mcfg.broker_uri.empty()) {
        ESP_LOGW(kTag, "Remote MQTT requires an mqtts URI and publisher credentials");
    }
#endif
    mqtt_.init(mcfg);


    device_ctx_.operating_mode = operatingModeToString(mode_.load());
    device_ctx_.camera_available = camera_ok;

    // 10. Wire Terminal & Web Server callbacks to real firmware subsystems
    wireTerminalAndWebCallbacks();
    web_.start();

    // 11. Run Power-On Self-Test (POST)
    post_report_ = governor_.runPost(audio_ok, psram_ok, storage_ok, camera_ok);
    return true;
}

void SuaraApp::wireTerminalAndWebCallbacks() {
    cli::TerminalContext tctx{};
    tctx.latest_record = &latest_record_;
    tctx.active_cal = &active_cal_;
    tctx.device_ctx = &device_ctx_;
    tctx.audio_driver = &audio_;
    tctx.recorder = &recorder_;
    tctx.data_logger = &logger_;
    tctx.camera = &camera_;
    tctx.gps = &gps_;
    tctx.on_gps_status = [this]() {
        std::lock_guard<std::mutex> lock(state_mtx_);
        return device_ctx_.gps;
    };
    tctx.power = &power_;
    tctx.env_sensor = &env_sensor_;
    tctx.soundscape = &soundscape_;
    tctx.mqtt = &mqtt_;
    tctx.network = &network_;
    tctx.governor = &governor_;
    tctx.audio_classifier = &audio_clf_;
    tctx.object_tracker = &tracker_;
    tctx.sensor_fusion = &fusion_;

    tctx.on_set_interval = [this](const std::string& iv) -> bool {
        if (!dsp_) return false;
        if (iv == "1s")      { dsp_->set_primary_interval(IntervalId::INT_1S); return true; }
        if (iv == "10s")     { dsp_->set_primary_interval(IntervalId::INT_10S); return true; }
        if (iv == "60s")     { dsp_->set_primary_interval(IntervalId::INT_60S); return true; }
        if (iv == "15m")     { dsp_->set_primary_interval(IntervalId::INT_15M); return true; }
        if (iv == "1h")      { dsp_->set_primary_interval(IntervalId::INT_1H); return true; }
        if (iv == "session") { dsp_->set_primary_interval(IntervalId::INT_SESSION); return true; }
        return false;
    };
    tctx.on_set_integration_mode = [this](const std::string& m) -> bool {
        if (!dsp_) return false;
        if (m == "rolling") { dsp_->set_integration_mode(IntegrationMode::ROLLING); return true; }
        if (m == "fixed")   { dsp_->set_integration_mode(IntegrationMode::FIXED); return true; }
        return false;
    };
    tctx.on_reset_session = [this]() -> bool {
        if (!dsp_) return false;
        dsp_->reset_measurements();
        return true;
    };
    tctx.on_calibration_action = [this](const std::string& act) -> bool {
        if (!dsp_) return false;
        if (act == "start") {
            ModeBCalConfig bcfg{};
            return dsp_->start_mode_b_calibration(bcfg, 0);
        }
        if (act == "reset") {
            bool ok = dsp_->rollback_calibration();
            active_cal_ = dsp_->calibration().active_profile();
            return ok;
        }
        return true;
    };
    tctx.on_run_selftest = []() -> std::string {
        return selftest::runBuiltInSelfTest().toText();
    };
    tctx.on_set_ai_enabled = [this](bool en) -> bool {
        ai_enabled_.store(en);
        return true;
    };
    terminal_.bindContext(tctx);

    web::WebServerConfig wcfg{};
    web::WebServerCallbacks wcb{};
    wcb.latest_record = &latest_record_;
    wcb.active_cal = &active_cal_;
    wcb.device_ctx = &device_ctx_;
    wcb.recent_events = &recent_events_;
    wcb.recorder = &recorder_;
    wcb.data_logger = &logger_;
    wcb.camera = &camera_;
    wcb.soundscape = &soundscape_;
    wcb.mqtt = &mqtt_;
    wcb.network = &network_;
    wcb.governor = &governor_;
    wcb.terminal = &terminal_;
    wcb.get_status_json = [this]() { return buildStatusJson(); };
    wcb.get_vision_status_json = [this]() { return buildVisionStatusJson(); };
    wcb.get_vision_preview = [this]() { return buildVisionPreview(); };
    wcb.apply_vision_config = [this](const std::string& body) { return applyVisionConfig(body); };
    wcb.get_calibration_status_json = [this]() {
        std::lock_guard<std::mutex> lock(state_mtx_);
        const auto profile = telemetry::serializeV2Calibration(active_cal_, device_ctx_);
        auto json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>(cJSON_Parse(profile.c_str()), cJSON_Delete);
        if (!json) return std::string("{}");
        const auto& diag = mode_b_status_;
        cJSON_AddBoolToObject(json.get(), "running", mode_b_running_ || mode_b_request_ > 0);
        cJSON_AddBoolToObject(json.get(), "accepted", diag.accepted);
        cJSON_AddStringToObject(json.get(), "message", mode_b_request_ > 0 ? "Calibration queued"
            : diag.status_message[0] ? diag.status_message : "Attach a known 1 kHz SPL reference");
        if (diag.tone_detected && std::isfinite(diag.detected_freq_hz)) {
            cJSON_AddNumberToObject(json.get(), "detected_freq_hz", diag.detected_freq_hz);
        }
        if (diag.tone_detected && std::isfinite(diag.tone_snr_db)) {
            cJSON_AddNumberToObject(json.get(), "detected_snr_db", diag.tone_snr_db);
        }
        if (std::isfinite(diag.validation_error_db) && diag.accepted) {
            cJSON_AddNumberToObject(json.get(), "validation_residual_db", diag.validation_error_db);
        }
        auto encoded = std::unique_ptr<char, decltype(&cJSON_free)>(cJSON_PrintUnformatted(json.get()), cJSON_free);
        return encoded ? std::string(encoded.get()) : std::string("{}");
    };
    wcb.handle_calibration_step = [this](const std::string& body) -> std::string {
        auto json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>(cJSON_Parse(body.c_str()), cJSON_Delete);
        if (!json) return R"({"ok":false,"error":"Invalid calibration request"})";
        const auto* action = cJSON_GetObjectItemCaseSensitive(json.get(), "action");
        if (!cJSON_IsString(action)) return R"({"ok":false,"error":"Missing action"})";
        std::lock_guard<std::mutex> lock(state_mtx_);
        if (std::strcmp(action->valuestring, "abort") == 0) {
            mode_b_request_ = -1;
            return R"({"ok":true,"status":"ABORT_QUEUED"})";
        }
        const auto* spl = cJSON_GetObjectItemCaseSensitive(json.get(), "ref_spl_db");
        const auto* freq = cJSON_GetObjectItemCaseSensitive(json.get(), "ref_freq_hz");
        const auto* confirmed = cJSON_GetObjectItemCaseSensitive(json.get(), "reference_confirmed");
        if (std::strcmp(action->valuestring, "start_mode_b") != 0 || !cJSON_IsTrue(confirmed) ||
            !cJSON_IsNumber(spl) || (spl->valuedouble != 94.0 && spl->valuedouble != 114.0) ||
            !cJSON_IsNumber(freq) || freq->valuedouble != 1000.0) {
            return R"({"ok":false,"error":"Confirm an attached 1 kHz reference at 94 or 114 dB SPL"})";
        }
        if (mode_b_running_ || mode_b_request_ != 0) {
            return R"({"ok":false,"error":"Calibration command already pending or running"})";
        }
        if (!device_ctx_.mic_connected || latest_record_.self_test_active) {
            return R"({"ok":false,"error":"A live microphone signal is required"})";
        }
        mode_b_request_ = spl->valueint;
        return R"({"ok":true,"status":"QUEUED"})";
    };
    wcb.run_selftest_json = []() { return selftest::runBuiltInSelfTest().toJson(); };
    wcb.apply_metrics_config = [this](const std::string& body) -> bool {
        if (!dsp_) return false;
        if (body.find("\"reset_session\":true") != std::string::npos) {
            dsp_->reset_measurements();
        }
        if (body.find("\"interval\":\"1s\"") != std::string::npos) dsp_->set_primary_interval(IntervalId::INT_1S);
        else if (body.find("\"interval\":\"10s\"") != std::string::npos) dsp_->set_primary_interval(IntervalId::INT_10S);
        else if (body.find("\"interval\":\"60s\"") != std::string::npos) dsp_->set_primary_interval(IntervalId::INT_60S);
        else if (body.find("\"interval\":\"15m\"") != std::string::npos) dsp_->set_primary_interval(IntervalId::INT_15M);
        else if (body.find("\"interval\":\"1h\"") != std::string::npos) dsp_->set_primary_interval(IntervalId::INT_1H);
        if (body.find("\"window_mode\":\"fixed\"") != std::string::npos) dsp_->set_integration_mode(IntegrationMode::FIXED);
        else if (body.find("\"window_mode\":\"rolling\"") != std::string::npos) dsp_->set_integration_mode(IntegrationMode::ROLLING);
        if (body.find("\"fft_unit\":\"dbfs\"") != std::string::npos) fft_unit_code_ = 1;
        else if (body.find("\"fft_unit\":\"psd\"") != std::string::npos) fft_unit_code_ = 2;
        else if (body.find("\"fft_unit\":\"dbspl\"") != std::string::npos) fft_unit_code_ = 0;
        if (body.find("\"waveform_source\":\"raw\"") != std::string::npos) dsp_->waveform().set_tap(WaveformTap::RAW_PCM);
        else if (body.find("\"waveform_source\":\"cal\"") != std::string::npos) dsp_->waveform().set_tap(WaveformTap::CALIBRATED_PA);
        else if (body.find("\"waveform_source\":\"a\"") != std::string::npos) dsp_->waveform().set_tap(WaveformTap::A_WEIGHTED);
        else if (body.find("\"waveform_source\":\"c\"") != std::string::npos) dsp_->waveform().set_tap(WaveformTap::C_WEIGHTED);
        size_t tb_pos = body.find("\"waveform_timebase_ms\":");
        if (tb_pos != std::string::npos) {
            double tb = std::strtod(body.c_str() + tb_pos + 23, nullptr);
            if (tb >= 10.0 && tb <= 10000.0) dsp_->waveform().set_timebase_ms(tb);
        }
        return true;
    };
    wcb.apply_settings = [this](const std::string& body) -> bool {
        auto extractStr = [&](const char* key) -> std::string {
            std::string needle = std::string("\"") + key + "\"";
            size_t p = body.find(needle);
            if (p == std::string::npos) return "";
            size_t colon = body.find(':', p + needle.size());
            if (colon == std::string::npos) return "";
            size_t q1 = body.find('"', colon + 1);
            if (q1 == std::string::npos) return "";
            size_t q2 = body.find('"', q1 + 1);
            if (q2 == std::string::npos) return "";
            return body.substr(q1 + 1, q2 - q1 - 1);
        };
        for (const char* mname : {"FULL_MULTIMODAL", "PRECISION_SLM", "ACOUSTIC_INTELLIGENCE",
                                  "TRAFFIC_VISION", "AUTOMATIC_CALIBRATION", "RECORDING",
                                  "DIAGNOSTICS", "LOW_POWER_MONITORING"}) {
            if (body.find(mname) != std::string::npos) {
                OperatingMode m{};
                if (parseOperatingMode(mname, m)) {
                    setOperatingMode(m);
                }
            }
        }
        std::string ssid = extractStr("sta_ssid");
        if (ssid.empty()) ssid = extractStr("wifi_ssid");
        if (!ssid.empty()) {
            std::string pass = extractStr("sta_password");
            if (pass.empty()) pass = extractStr("wifi_password");
            network_.connectSta(ssid, pass);
            network_.saveCredentialsToNvs();
        }
        return true;
    };
    wcb.request_reboot = []() {
#ifdef ESP_PLATFORM
        esp_restart();
#endif
    };
    web_.init(wcfg, wcb);
}

bool SuaraApp::setOperatingMode(OperatingMode mode) {
    mode_.store(mode);
    device_ctx_.operating_mode = operatingModeToString(mode);
    if (dsp_) {
        if (mode == OperatingMode::AUTOMATIC_CALIBRATION) {
            device_ctx_.legacy_calib_mode = 1;
            dsp_->set_primary_interval(IntervalId::INT_1S);
        } else {
            device_ctx_.legacy_calib_mode = 0;
            dsp_->set_primary_interval(IntervalId::INT_60S);
        }
    }
    return true;
}

bool SuaraApp::stepAudioBlock() {
    if (!dsp_) return false;
    {
        std::lock_guard<std::mutex> lock(state_mtx_);
        const auto now_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
        if (mode_b_request_ < 0 || (mode_b_running_ && now_us - mode_b_started_us_ >= 10000000)) {
            const bool timed_out = mode_b_request_ >= 0;
            dsp_->abort_calibration();
            mode_b_status_ = dsp_->calibration().mode_b_diagnostics();
            mode_b_status_.accepted = false;
            if (timed_out) {
                std::snprintf(mode_b_status_.status_message, sizeof(mode_b_status_.status_message),
                              "Timed out after 10 s; active profile preserved");
            }
            mode_b_running_ = false;
        } else if (mode_b_request_ > 0) {
            ModeBCalConfig cfg{};
            cfg.reference_spl_db = mode_b_request_;
            mode_b_running_ = dsp_->start_mode_b_calibration(cfg);
            mode_b_started_us_ = now_us;
            mode_b_status_ = dsp_->calibration().mode_b_diagnostics();
            if (!mode_b_running_) {
                mode_b_status_.accepted = false;
                std::snprintf(mode_b_status_.status_message, sizeof(mode_b_status_.status_message),
                              "Engine refused to start; active profile preserved");
            }
        }
        mode_b_request_ = 0;
    }
    audio::AudioBlock blk{};
    if (!audio_.readBlock(blk, 50)) {
        return false;
    }

    if (blk.self_test || blk.discontinuity) {
        std::lock_guard<std::mutex> lock(state_mtx_);
        if (mode_b_running_) {
            dsp_->abort_calibration();
            mode_b_running_ = false;
            mode_b_status_ = dsp_->calibration().mode_b_diagnostics();
            mode_b_status_.accepted = false;
            std::snprintf(mode_b_status_.status_message, sizeof(mode_b_status_.status_message),
                          "%s; active profile preserved",
                          blk.self_test ? "Aborted: digital self-test" : "Rejected: missing audio samples");
        }
    }

    // Non-blocking tap to WAV recorder BEFORE DSP (never blocks Core 1 audio path)
    if (recorder_.isRecording()) {
        size_t accepted = recorder_.pushSamplesNonBlocking(blk.samples, blk.count);
        audio_.integrity().markRecorded(static_cast<uint32_t>(accepted));
    }

    const auto& ic = audio_.integrity().counters();
    AudioBlockMeta meta{};
    meta.sequence_number = blk.seq;
    meta.timestamp_us = static_cast<uint64_t>(blk.timestamp_us >= 0 ? blk.timestamp_us : 0);
    meta.sample_rate_hz = blk.sample_rate_hz;
    meta.sample_count = blk.count;
    meta.dropped_samples_total = ic.samples_lost;
    meta.dma_overruns_total = ic.dma_overruns;
    meta.gap_before_block = blk.discontinuity;
    meta.time_synchronized = network_.status().ntp_synced;
    meta.self_test_mode = blk.self_test;

    auto t0 = std::chrono::steady_clock::now();
    const MeasurementRecord& rec = dsp_->process_block(blk.samples, meta, 0, -1);
    auto t1 = std::chrono::steady_clock::now();

    const float exec_ms =
        std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count() / 1000.0f;
    last_dsp_ms_ = exec_ms;
    if (exec_ms > peak_dsp_ms_) peak_dsp_ms_ = exec_ms;
    if (exec_ms > static_cast<float>(audio::kBlockDeadlineMs)) dsp_misses_++;

    audio_.integrity().markProcessed(blk.count);

    {
        std::lock_guard<std::mutex> lock(state_mtx_);
        latest_record_ = rec;
        active_cal_ = dsp_->calibration().active_profile();
        if (mode_b_running_) {
            mode_b_status_ = dsp_->calibration().mode_b_diagnostics();
            const auto state = mode_b_status_.state;
            mode_b_running_ = state == CalWizardState::MODE_B_ACQUIRING ||
                              state == CalWizardState::MODE_B_VALIDATING;
        }
        device_ctx_.audio_integrity = audio_.integrity().counters();
        const auto& sd = audio_.slotDiagnostics();
        device_ctx_.mic_connected = sd.mic_detected;
        device_ctx_.using_right_slot = sd.using_right_slot;
        device_ctx_.audio_sck_pin = audio_.sckPin();
        device_ctx_.audio_ws_pin  = audio_.wsPin();
        device_ctx_.audio_sd_pin  = audio_.sdPin();
        device_ctx_.left_nonzero = sd.left_nonzero;
        device_ctx_.right_nonzero = sd.right_nonzero;
        device_ctx_.left_peak_abs = sd.left_peak_abs;
        device_ctx_.right_peak_abs = sd.right_peak_abs;
        device_ctx_.raw_left0 = sd.sample_left_raw[0];
        device_ctx_.raw_right0 = sd.sample_right_raw[0];
    }

    blocks_since_1hz_++;
    return true;
}

void SuaraApp::stepAudioAi() {
    const OperatingMode m = mode_.load();
    const auto pol = governor_.policy();
    if (!ai_enabled_.load() || !pol.allow_audio_ai ||
        m == OperatingMode::PRECISION_SLM || m == OperatingMode::LOW_POWER_MONITORING) {
        return;
    }

    // Copy only compact scalar/feature fields under lock (never put 4.5 KiB MeasurementRecord on task stack!)
    AudioFeatureInput fin{};
    AcousticObservation aobs{};
    {
        std::lock_guard<std::mutex> lock(state_mtx_);
        if (!latest_record_.features.valid) return;
        const auto& snap = latest_record_;
        fin.timestamp_us = snap.features.timestamp_us;
        fin.valid = snap.features.valid;
        fin.quality_flags = snap.quality_flags;
        fin.laeq_1s = static_cast<float>(snap.features.laeq_1s_db);
        fin.lzeq_1s = static_cast<float>(snap.features.lzeq_1s_db);
        fin.lceq_1s = static_cast<float>(snap.features.lceq_1s_db);
        fin.laf_max = static_cast<float>(snap.time_weighting.laf_max_db);
        fin.lc_peak = static_cast<float>(snap.time_weighting.lc_peak_db);
        for (size_t i = 0; i < kOctaveBandCount; ++i) {
            fin.band_db[i] = snap.features.octave_bands_db[i];
            fin.band_valid[i] = snap.features.octave_bands_valid[i];
        }
        fin.spectral_centroid_hz = snap.features.spectral_centroid_hz;
        fin.spectral_bandwidth_hz = snap.features.spectral_bandwidth_hz;
        fin.spectral_rolloff85_hz = snap.features.spectral_rolloff_85_hz;
        fin.spectral_flatness = snap.features.spectral_flatness;
        fin.spectral_flux = snap.features.spectral_flux;
        fin.spectral_entropy = snap.features.spectral_entropy;
        fin.dominant_freq_hz = snap.features.dominant_freq_hz;
        fin.tonal_prominence_db = snap.features.tonal_prominence_db;
        fin.harmonic_ratio = snap.features.harmonic_ratio;
        fin.crest_factor_db = static_cast<float>(snap.features.crest_factor_db);
        fin.lf_ratio_db = static_cast<float>(snap.features.lc_minus_la_db);
        fin.temporal_modulation_db = snap.features.temporal_modulation_db;
        fin.zero_crossing_rate_hz = snap.features.zero_crossing_rate;

        aobs.timestamp_us = snap.timestamp_us;
        aobs.valid = snap.features.valid;
        aobs.is_event_peak = (snap.laeq_primary_db >= 65.0);
        aobs.quality_flags = snap.quality_flags;
        aobs.laeq_db = static_cast<float>(snap.laeq_primary_db);
        aobs.lzeq_db = static_cast<float>(snap.lzeq_primary_db);
        aobs.lceq_db = static_cast<float>(snap.lceq_primary_db);
        aobs.laf_max_db = static_cast<float>(snap.time_weighting.laf_max_db);
        aobs.lc_peak_db = static_cast<float>(snap.time_weighting.lc_peak_db);
        aobs.dominant_freq_hz = snap.features.dominant_freq_hz;
        aobs.dominant_band_idx = static_cast<int8_t>(snap.octave.dominant_band_index);
    }

    AudioClassificationResult cres = audio_clf_.classify(fin);

    aobs.acoustic_class = cres.predicted_class;
    aobs.acoustic_confidence = cres.confidence;
    aobs.acoustic_ambiguous = cres.ambiguous;
    aobs.acoustic_active_mask = cres.active_classes_mask;

    FusedEventRecord fev{};
    std::lock_guard<std::mutex> lock(state_mtx_);
    device_ctx_.audio_class = cres;
    if (fusion_.push_acoustic(aobs, &fev)) {
        if (recent_events_.size() >= 16) recent_events_.erase(recent_events_.begin());
        recent_events_.push_back(fev);
    }
}

namespace {

uint64_t visionClockUs() {
#ifdef ESP_PLATFORM
    return static_cast<uint64_t>(esp_timer_get_time());
#else
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}

constexpr uint64_t kVisionStaleUs = 2000000;

bool readVisionNumber(const cJSON* object, const char* key, double lower, double upper, double& out) {
    const auto* field = cJSON_GetObjectItemCaseSensitive(object, key);
    if (!cJSON_IsNumber(field) || !std::isfinite(field->valuedouble) ||
        field->valuedouble < lower || field->valuedouble > upper) return false;
    out = field->valuedouble;
    return true;
}

}  // namespace

bool SuaraApp::visionPolicyAllowsCapture() const {
    const auto mode = mode_.load();
    const auto policy = health::ResourceGovernor::policyForState(vision_governor_state_.load());
    return policy.allow_camera && policy.allow_vision_cv && vision_clf_ && vision_gray_160x120_ &&
           (mode == OperatingMode::FULL_MULTIMODAL || mode == OperatingMode::TRAFFIC_VISION);
}

bool SuaraApp::applyVisionConfig(const std::string& body) {
    auto request = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>(
        cJSON_ParseWithOpts(body.c_str(), nullptr, true), cJSON_Delete);
    if (!cJSON_IsObject(request.get()) || !request->child || !vision_clf_) return false;

    std::lock_guard<std::mutex> lock(vision_mtx_);
    auto vision_config = vision_clf_->config();
    auto tracker_config = tracker_.config();
    int target_fps = vision_target_fps_.load();
    int exposure = vision_exposure_;
    bool exposure_changed = false;
    bool geometry_changed = false;
    bool reset_counts = false;
    for (const cJSON* field = request->child; field; field = field->next) {
        if (!field->string) return false;
        const std::string key(field->string);
        double value = 0.0;
        if (key == "target_fps") {
            if (!readVisionNumber(request.get(), "target_fps", 1, 10, value) || std::floor(value) != value) return false;
            target_fps = static_cast<int>(value);
        } else if (key == "exposure") {
            if (!readVisionNumber(request.get(), "exposure", -2, 2, value) || std::floor(value) != value) return false;
            exposure = static_cast<int>(value);
            exposure_changed = exposure != vision_exposure_;
        } else if (key == "roi") {
            double x, y, w, h;
            if (!readVisionNumber(field, "x", 0, 1, x) || !readVisionNumber(field, "y", 0, 1, y) ||
                !readVisionNumber(field, "w", 0, 1, w) || !readVisionNumber(field, "h", 0, 1, h) ||
                x + w > 1.000001 || y + h > 1.000001) return false;
            const int x0 = std::lround(x * kVisionMaxWidth);
            const int y0 = std::lround(y * kVisionMaxHeight);
            const int wpx = std::lround((x + w) * kVisionMaxWidth) - x0;
            const int hpx = std::lround((y + h) * kVisionMaxHeight) - y0;
            if (wpx < 8 || hpx < 8) return false;
            vision_config.roi = {static_cast<uint16_t>(x0), static_cast<uint16_t>(y0),
                                 static_cast<uint16_t>(wpx), static_cast<uint16_t>(hpx)};
            tracker_config.roi = vision_config.roi;
            geometry_changed = true;
        } else if (key == "counting_line") {
            double x1, y1, x2, y2;
            if (!readVisionNumber(field, "x1", 0, 1, x1) || !readVisionNumber(field, "y1", 0, 1, y1) ||
                !readVisionNumber(field, "x2", 0, 1, x2) || !readVisionNumber(field, "y2", 0, 1, y2)) return false;
            if (std::hypot((x2 - x1) * kVisionMaxWidth, (y2 - y1) * kVisionMaxHeight) < 4.0) return false;
            tracker_config.counting_line = {static_cast<float>(x1 * kVisionMaxWidth), static_cast<float>(y1 * kVisionMaxHeight),
                                            static_cast<float>(x2 * kVisionMaxWidth), static_cast<float>(y2 * kVisionMaxHeight), true};
            geometry_changed = true;
        } else if (key == "reset_counts") {
            if (!cJSON_IsTrue(field)) return false;
            reset_counts = true;
        } else {
            return false;
        }
    }
    if (exposure_changed && !camera_.setExposure(true, exposure)) return false;

    vision_exposure_ = exposure;
    vision_target_fps_.store(target_fps);
    if (geometry_changed || exposure_changed) {
        vision_clf_->set_config(vision_config);
        vision_clf_->reset_background();
        tracker_.set_config(tracker_config);
        tracker_.reset_tracks();
    }
    if (reset_counts) tracker_.reset_counts();
    if (geometry_changed || exposure_changed || reset_counts) {
        std::lock_guard<std::mutex> preview_lock(vision_preview_mtx_);
        if (geometry_changed || exposure_changed) {
            vision_last_frame_us_ = 0;
            vision_measured_fps_ = 0.0f;
        }
        vision_tracks_.session_counts = tracker_.session_counts();
    }
    return true;
}

void SuaraApp::stepVisionFrame() {
    if (!visionPolicyAllowsCapture()) {
        std::lock_guard<std::mutex> lock(vision_preview_mtx_);
        vision_last_frame_us_ = 0;
        vision_measured_fps_ = 0.0f;
        return;
    }
    auto camera_status = camera_.status();
    if (camera_status != camera::CameraStatus::READY && camera_status != camera::CameraStatus::CAPTURE_ERROR) return;

    const uint64_t started_us = visionClockUs();
    uint64_t timestamp_us = 0;
    if (!camera_.captureGrayscale2x2(vision_gray_160x120_, kVisionMaxWidth, kVisionMaxHeight, timestamp_us)) return;

    std::lock_guard<std::mutex> config_lock(vision_mtx_);
    if (!visionPolicyAllowsCapture()) return;
    const VisionFrameResult vres = vision_clf_->process_frame(vision_gray_160x120_, kVisionMaxWidth, kVisionMaxHeight, timestamp_us);
    if (!vres.frame_valid) return;
    const TrackerFrameOutput tout = tracker_.update(vres.detections, vres.detection_count, timestamp_us);

    VisualObservation vobs{};
    vobs.timestamp_us = timestamp_us;
    vobs.camera_available = true;
    vobs.frame_valid = true;
    vobs.vision_mode = vres.mode;
    vobs.total_active_tracks = tout.active_track_count;
    vobs.total_new_crossings = tout.frame_new_crossings.total;
    for (size_t i = 0; i < kVisionNumClassesWithUnknown; ++i) {
        vobs.active_by_class[i] = tout.active_by_class[i];
        vobs.new_crossings_by_class[i] = tout.frame_new_crossings.by_class[i];
    }

    float fps;
    {
        std::lock_guard<std::mutex> lock(vision_preview_mtx_);
        const uint64_t delta_us = timestamp_us - vision_last_frame_us_;
        if (vision_last_frame_us_ && delta_us > 0 && delta_us <= kVisionStaleUs) {
            const float instantaneous_fps = 1000000.0f / static_cast<float>(delta_us);
            vision_measured_fps_ += (instantaneous_fps - vision_measured_fps_) * (vision_measured_fps_ ? 0.25f : 1.0f);
        } else {
            vision_measured_fps_ = 0.0f;
        }
        fps = vision_measured_fps_;
        vision_last_frame_us_ = timestamp_us;
        ++vision_frames_;
        vision_process_us_ = static_cast<uint32_t>(visionClockUs() - started_us);
        vision_tracks_ = tout;
        if (vision_preview_gray_) std::memcpy(vision_preview_gray_, vision_gray_160x120_, kVisionMaxPixels);
    }

    FusedEventRecord fev{};
    std::lock_guard<std::mutex> lock(state_mtx_);
    device_ctx_.tracker = tout;
    device_ctx_.vision_fps = fps;
    device_ctx_.camera_available = true;
    if (fusion_.push_visual(vobs, &fev)) {
        if (recent_events_.size() >= 16) recent_events_.erase(recent_events_.begin());
        recent_events_.push_back(fev);
    }
}

std::string SuaraApp::buildVisionStatusJson() const {
    const auto camera_status = camera_.status();
    const bool enabled = visionPolicyAllowsCapture();
    const char* model_status = "MODEL_NOT_INSTALLED";
    const char* classifier_mode = "DISABLED";
    VisionRoi roi{};
    CountingLine line{};
    int target_fps;
    int exposure;
    {
        std::lock_guard<std::mutex> lock(vision_mtx_);
        if (vision_clf_) {
            roi = vision_clf_->config().roi;
            classifier_mode = vision_mode_name(vision_clf_->config().mode);
            if (const auto* model = vision_clf_->model()) model_status = vision_model_status_name(model->provenance);
        }
        line = tracker_.config().counting_line;
        target_fps = vision_target_fps_.load();
        exposure = vision_exposure_;
    }

    std::lock_guard<std::mutex> lock(vision_preview_mtx_);
    const bool fresh = enabled && vision_last_frame_us_ && visionClockUs() - vision_last_frame_us_ <= kVisionStaleUs;
    const auto& count = vision_tracks_.session_counts;
    constexpr float width = kVisionMaxWidth, height = kVisionMaxHeight;
    std::ostringstream out;
    out << "{\"camera_status\":\"" << camera_.statusString() << "\",\"available\":"
        << ((camera_status == camera::CameraStatus::READY || camera_status == camera::CameraStatus::CAPTURE_ERROR) ? "true" : "false")
        << ",\"running\":" << (fresh ? "true" : "false") << ",\"capture_allowed\":" << (enabled ? "true" : "false")
        << ",\"fps\":" << (fresh ? vision_measured_fps_ : 0.0f) << ",\"target_fps\":" << target_fps
        << ",\"exposure\":" << exposure << ",\"processed_frames\":" << vision_frames_ << ",\"processing_us\":" << (fresh ? vision_process_us_ : 0)
        << ",\"capture_errors\":" << camera_.captureErrors() << ",\"model_status\":\"" << model_status
        << "\",\"classifier_mode\":\"" << classifier_mode << "\",\"speed_calibrated\":false"
        << ",\"roi\":{\"x\":" << roi.x / width << ",\"y\":" << roi.y / height
        << ",\"w\":" << roi.w / width << ",\"h\":" << roi.h / height << "}"
        << ",\"counting_line\":{\"x1\":" << line.x1 / width << ",\"y1\":" << line.y1 / height
        << ",\"x2\":" << line.x2 / width << ",\"y2\":" << line.y2 / height << "}"
        << ",\"counts\":{\"motorcycle\":" << count.by_class[0] << ",\"car\":" << count.by_class[1]
        << ",\"van\":" << count.by_class[2] << ",\"heavy_vehicle\":" << count.by_class[3]
        << ",\"unknown\":" << count.by_class[4] << ",\"total\":" << count.total << "},\"tracks\":[";
    bool first_track = true;
    if (fresh) {
        for (const auto& track : vision_tracks_.tracks) {
            if (!track.active || track.missed_frames) continue;
            if (!first_track) out << ',';
            first_track = false;
            out << "{\"id\":" << track.track_id << ",\"label\":\"" << vehicle_class_name(track.label)
                << "\",\"confidence\":" << track.confidence << ",\"state\":\"" << (track.confirmed ? "CONFIRMED" : "TENTATIVE")
                << "\",\"bbox\":{\"x\":" << track.x / width << ",\"y\":" << track.y / height
                << ",\"w\":" << track.w / width << ",\"h\":" << track.h / height << "}}";
        }
    }
    out << "]}";
    return out.str();
}

std::vector<uint8_t> SuaraApp::buildVisionPreview() const {
    if (!vision_preview_gray_ || !visionPolicyAllowsCapture()) return {};
    std::lock_guard<std::mutex> lock(vision_preview_mtx_);
    if (!vision_last_frame_us_ || visionClockUs() - vision_last_frame_us_ > kVisionStaleUs) return {};
    // Uncompressed 8-bit BMP with a gray palette and top-down rows.
    static_assert(kVisionMaxWidth % 4 == 0, "BMP rows must be aligned");
    constexpr size_t header_size = 54, palette_size = 256 * 4, pixel_offset = header_size + palette_size;
    std::vector<uint8_t> bmp(pixel_offset + kVisionMaxPixels, 0);
    const auto put32 = [&](size_t offset, uint32_t value) {
        for (unsigned i = 0; i < 4; ++i) bmp[offset + i] = static_cast<uint8_t>(value >> (i * 8));
    };
    bmp[0] = 'B'; bmp[1] = 'M';
    put32(2, bmp.size()); put32(10, pixel_offset); put32(14, 40);
    put32(18, kVisionMaxWidth); put32(22, static_cast<uint32_t>(-static_cast<int32_t>(kVisionMaxHeight)));
    bmp[26] = 1; bmp[28] = 8;
    put32(34, kVisionMaxPixels); put32(46, 256);
    for (size_t gray = 0; gray < 256; ++gray) {
        const size_t at = header_size + gray * 4;
        bmp[at] = bmp[at + 1] = bmp[at + 2] = static_cast<uint8_t>(gray);
    }
    std::memcpy(bmp.data() + pixel_offset, vision_preview_gray_, kVisionMaxPixels);
    return bmp;
}

void SuaraApp::appendCurrentJournalRecord() {
    logger::JournalRecord jr{};
    jr.timestamp_ms = latest_record_.timestamp_us / 1000u;
    jr.quality_flags = latest_record_.quality_flags;
    jr.interval_s = (device_ctx_.legacy_calib_mode == 1) ? 1u : 60u;
    jr.laeq_db = static_cast<float>(latest_record_.laeq_primary_db);
    jr.lzeq_db = static_cast<float>(latest_record_.lzeq_primary_db);
    jr.lceq_db = static_cast<float>(latest_record_.lceq_primary_db);
    jr.laf_db  = static_cast<float>(latest_record_.time_weighting.laf_db);
    jr.las_db  = static_cast<float>(latest_record_.time_weighting.las_db);
    jr.lcpeak_db = static_cast<float>(latest_record_.time_weighting.lc_peak_db);
    jr.l10_db  = static_cast<float>(latest_record_.statistics.la10_db);
    jr.l50_db  = static_cast<float>(latest_record_.statistics.la50_db);
    jr.l90_db  = static_cast<float>(latest_record_.statistics.la90_db);
    jr.l95_db  = static_cast<float>(latest_record_.statistics.la95_db);
    jr.uncertainty_db = static_cast<float>(latest_record_.uncertainty.expanded_u_db);
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        jr.bands_z_db[i] = static_cast<float>(latest_record_.octave.leq_1s_z_db[i]);
    }
    jr.valid_mask = 0;
    if (std::isfinite(latest_record_.laeq_primary_db)) jr.valid_mask |= 0x01u;
    if (std::isfinite(latest_record_.lzeq_primary_db)) jr.valid_mask |= 0x02u;
    if (std::isfinite(latest_record_.lceq_primary_db)) jr.valid_mask |= 0x04u;
    if (std::isfinite(latest_record_.time_weighting.laf_db)) jr.valid_mask |= 0x08u;
    if (std::isfinite(latest_record_.time_weighting.lc_peak_db)) jr.valid_mask |= 0x10u;
    if (latest_record_.octave.valid) jr.valid_mask |= 0x20u;

    jr.gps_valid = device_ctx_.gps.valid ? 1 : 0;
    jr.lat_deg = device_ctx_.gps.latitude_deg;
    jr.lon_deg = device_ctx_.gps.longitude_deg;
    jr.cal_mode = static_cast<uint8_t>(active_cal_.mode);
    jr.audio_class_id = static_cast<uint8_t>(device_ctx_.audio_class.predicted_class);
    jr.vehicle_count_total = static_cast<uint8_t>(device_ctx_.tracker.session_counts.total & 0xFFu);
    std::snprintf(jr.cal_profile_id, sizeof(jr.cal_profile_id), "CAL_%u",
                  static_cast<unsigned>(active_cal_.profile_id));

    if (!logger_.append(jr) && dsp_) {
        dsp_->set_storage_failure_flag(true);
    }
}

void SuaraApp::stepMaintenance1Hz() {
#ifdef ESP_PLATFORM
    {
        IntervalLeq interval{};
        double dominant_hz = 0.0;
        uint64_t sequence = 0;
        uint32_t flags = 0;
        bool live_measurement = false;
        bool mic_connected = false;
        {
            std::lock_guard<std::mutex> lock(state_mtx_);
            interval = latest_record_.intervals[static_cast<size_t>(IntervalId::INT_1S)];
            sequence = latest_record_.sequence_number;
            flags = latest_record_.quality_flags;
            live_measurement = !latest_record_.self_test_active;
            mic_connected = device_ctx_.mic_connected;
            const auto& fft = latest_record_.fft_summary;
            if (mic_connected && fft.valid && fft.peak_count > 0) {
                dominant_hz = fft.peaks[0].frequency_hz;
            }
        }
        if (live_measurement) {
            char laeq[20] = "N/A";
            char lzeq[20] = "N/A";
            char lceq[20] = "N/A";
            char peak_hz[20] = "N/A";
            if (std::isfinite(dominant_hz) && dominant_hz > 0.0) {
                std::snprintf(peak_hz, sizeof(peak_hz), "%.2f", dominant_hz);
            }
            if (mic_connected && interval.valid) {
                if (std::isfinite(interval.laeq_db)) std::snprintf(laeq, sizeof(laeq), "%.2f", interval.laeq_db);
                if (std::isfinite(interval.lzeq_db)) std::snprintf(lzeq, sizeof(lzeq), "%.2f", interval.lzeq_db);
                if (std::isfinite(interval.lceq_db)) std::snprintf(lceq, sizeof(lceq), "%.2f", interval.lceq_db);
            }
            std::printf(
                "SUARA_1S uptime_ms=%lld seq=%llu LAeq_dBA=%s LZeq_dBZ=%s LCeq_dBC=%s dominant_Hz=%s mic=%s coverage_pct=%.1f clip=%u gap=%u\r\n",
                static_cast<long long>(esp_timer_get_time() / 1000),
                static_cast<unsigned long long>(sequence), laeq, lzeq, lceq, peak_hz,
                mic_connected ? "SIGNAL" : "NO_SIGNAL", interval.coverage_ratio * 100.0,
                (flags & QF_DIGITAL_CLIPPING) != 0 ? 1u : 0u,
                (flags & (QF_SAMPLE_LOSS | QF_DMA_OVERRUN)) != 0 ? 1u : 0u);
            std::fflush(stdout);
        }
    }
#endif
    // 1. Flush any pending WAV recorder samples in background (off Core 1)
    recorder_.flushPending(nullptr);

    // 2. Sample optional GPS / Power / Env sensors & refresh Wi-Fi RSSI
#ifdef ESP_PLATFORM
    const int64_t gps_now_ms = esp_timer_get_time() / 1000;
#else
    const int64_t gps_now_ms = static_cast<int64_t>(governor_.lastSnapshot().uptime_ms);
    gps_.poll(gps_now_ms);
#endif
    power::PowerReading pwr{};
    power_.sample(pwr);
    network_.pollSta();
    if (network_.status().sta_connected) {
        network_.refreshRssi();
    }

    // 3. Update Resource Governor
    auto mstats = mqtt_.stats();
    auto snap = governor_.captureSystemSnapshot(
        last_dsp_ms_, peak_dsp_ms_, dsp_misses_, 0, 0, mstats.queued_count);
    auto gstate = governor_.update(snap);
    vision_governor_state_.store(gstate);
    float current_vision_fps = 0.0f;
    {
        std::lock_guard<std::mutex> lock(vision_preview_mtx_);
        if (visionPolicyAllowsCapture() && vision_last_frame_us_ &&
            visionClockUs() - vision_last_frame_us_ <= kVisionStaleUs) {
            current_vision_fps = vision_measured_fps_;
        }
    }

    {
        std::lock_guard<std::mutex> lock(state_mtx_);
        device_ctx_.gps = gps_.getFix(gps_now_ms);
        device_ctx_.power = pwr;
        device_ctx_.governor_state = gstate;
        device_ctx_.vision_fps = current_vision_fps;
        device_ctx_.mqtt_connected = mstats.connected;
        device_ctx_.mqtt_tx_ok = mstats.tx_ok;
        device_ctx_.mqtt_tx_err = mstats.tx_err;
        device_ctx_.mqtt_queued = mstats.queued_count;
    }

    // 4. Spatial soundscape aggregation (strictly GPS-gated)
    soundscape_.addObservation(device_ctx_.gps.valid,
                               device_ctx_.gps.latitude_deg,
                               device_ctx_.gps.longitude_deg,
                               latest_record_.laeq_primary_db,
                               latest_record_.lzeq_primary_db);

    // 5. Append to power-loss-resilient journal & enqueue MQTT telemetry
    if (!latest_record_.self_test_active) {
        appendCurrentJournalRecord();
        if (mqtt_.config().enabled) {
#ifdef ESP_PLATFORM
            // The broker certificate requires a synchronized system clock.
            static bool clock_started = false;
            static bool mqtt_started = false;
            if (network_.status().sta_connected && !clock_started) {
                esp_sntp_config_t clock = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
                clock_started = esp_netif_sntp_init(&clock) == ESP_OK;
            }
            if (network_.status().sta_connected && !mqtt_started && std::time(nullptr) >= 1700000000) {
                mqtt_started = mqtt_.start();
            }
            if (mqtt_started) {
                mqtt_.publishMeasurement(latest_record_, device_ctx_);
                mqtt_.flushQueue(nullptr);
            }
#endif
        }
    }

    // 6. Broadcast WebSocket telemetry frames to connected browsers
    maint_ticks_++;
    std::string metrics_msg = "{\"type\":\"metrics\",\"data\":" +
                              telemetry::serializeWebMetricsJson(latest_record_, device_ctx_, recent_events_) +
                              "}";
    web_.broadcastWsText(metrics_msg);

    const bool allow_full_bin = (governor_.state() != health::GovernorState::PRECISION_PROTECTION);
    const bool allow_throttled_bin = allow_full_bin || ((maint_ticks_ % 2u) == 0u);
    uint8_t base_flags = 0;
    if (active_cal_.mode != CalibrationMode::MODE_A_FACTORY_ESTIMATE && active_cal_.validation_passed) {
        base_flags |= 0x01u; // calibrated
    }
    if ((latest_record_.quality_flags & QF_DIGITAL_CLIPPING) != 0) base_flags |= 0x02u;
    if ((latest_record_.quality_flags & (QF_SAMPLE_LOSS | QF_DMA_OVERRUN)) != 0) base_flags |= 0x04u;

    if (allow_throttled_bin && dsp_) {
        // 6a. Fast 31-band 1/3-octave binary frame (frame_type = 3)
        if (latest_record_.octave.valid) {
            float oct31[kOctaveBandCount];
            for (size_t i = 0; i < kOctaveBandCount; ++i) {
                oct31[i] = static_cast<float>(latest_record_.octave.leq_1s_z_db[i]);
            }
            auto oct_bin = telemetry::encodeWsBinaryOctave31(++ws_bin_seq_, kSampleRateHz, oct31, base_flags);
            web_.broadcastWsBinary(oct_bin);
        }

        // 6b. Narrowband FFT binary frame (frame_type = 1, 0x5355 LE header)
        const auto& fft = dsp_->fft();
        if (fft.snapshot().valid && fft.bin_count() > 0) {
            const float* bins_ptr = fft.mag_db_spl();
            if (fft_unit_code_ == 1) bins_ptr = fft.mag_dbfs();
            else if (fft_unit_code_ == 2) bins_ptr = fft.psd_db_spl_hz();
            const uint8_t fft_flags = static_cast<uint8_t>(base_flags | ((fft_unit_code_ & 0x03u) << 4));
            auto fft_bin = telemetry::encodeWsBinaryFft(
                ++ws_bin_seq_, kSampleRateHz, fft.fft_size(), bins_ptr, fft.bin_count(), fft_flags);
            web_.broadcastWsBinary(fft_bin);
        }

    }

    // 7. Poll interactive USB Serial/JTAG terminal
    terminal_.pollUsbSerial();
}

void SuaraApp::broadcastLiveWaveform() {
    if (!dsp_) return;
    uint8_t flags = 0;
    double pa_per_norm_unit = 1.0;
    {
        std::lock_guard<std::mutex> lock(state_mtx_);
        if (active_cal_.mode != CalibrationMode::MODE_A_FACTORY_ESTIMATE && active_cal_.validation_passed) {
            flags |= 0x01u;
        }
        if ((latest_record_.quality_flags & QF_DIGITAL_CLIPPING) != 0) flags |= 0x02u;
        if ((latest_record_.quality_flags & (QF_SAMPLE_LOSS | QF_DMA_OVERRUN)) != 0) flags |= 0x04u;
        pa_per_norm_unit = active_cal_.pa_per_norm_unit;
    }
    // Peak-preserving min/max Waveform envelope binary frame (frame_type = 2)
    // Heap-allocate WaveformSnapshot (~8.3 KiB) to avoid blowing telemetry_task stack!
    auto wsnap = std::make_unique<WaveformSnapshot>(dsp_->waveform().snapshot(256));
    if (wsnap && wsnap->point_count > 0) {
        std::vector<int16_t> pairs;
        pairs.reserve(static_cast<size_t>(wsnap->point_count) * 2u);
        const double full_scale = (wsnap->tap == WaveformTap::RAW_PCM)
                                      ? 1.0
                                      : std::max(1.0, pa_per_norm_unit);
        auto toI16 = [full_scale](float v) -> int16_t {
            if (!std::isfinite(v)) return 0;
            double norm = static_cast<double>(v) / full_scale;
            if (norm > 1.0) norm = 1.0;
            if (norm < -1.0) norm = -1.0;
            long iv = std::lround(norm * 32767.0);
            if (iv > 32767) iv = 32767;
            if (iv < -32768) iv = -32768;
            return static_cast<int16_t>(iv);
        };
        for (uint16_t i = 0; i < wsnap->point_count; ++i) {
            pairs.push_back(toI16(wsnap->points[i].min_val));
            pairs.push_back(toI16(wsnap->points[i].max_val));
        }
        uint8_t wf_flags = flags;
        if (wsnap->any_clipped) wf_flags |= 0x02u;
        if (wsnap->any_gap) wf_flags |= 0x04u;
        const uint16_t samps_per_bin = static_cast<uint16_t>(
            std::max(1.0, (wsnap->timebase_ms * 0.001 * kSampleRateHz) / wsnap->point_count));
        auto wf_bin = telemetry::encodeWsBinaryWaveform(
            ++ws_bin_seq_, kSampleRateHz, samps_per_bin, pairs.data(), wsnap->point_count, wf_flags);
        web_.broadcastWsBinary(wf_bin);
    }
}

std::string SuaraApp::buildStatusJson() const {
    const char* cal_mode_str = "MODE_A_FACTORY_ESTIMATE";
    if (active_cal_.mode == CalibrationMode::MODE_B_SINGLE_POINT_1KHZ) {
        cal_mode_str = "MODE_B_SINGLE_POINT_1KHZ";
    } else if (active_cal_.mode == CalibrationMode::MODE_C_FREQUENCY_RESPONSE_EQ) {
        cal_mode_str = "MODE_C_FREQUENCY_RESPONSE_EQ";
    }
    std::ostringstream oss;
    oss << "{"
        << "\"device_id\":\"" << device_ctx_.device_id << "\","
        << "\"fw_version\":\"" << board::kFirmwareVersion << "\","
        << "\"board\":\"" << board::kBoardProfileName << "\","
        << "\"mode\":\"" << operatingModeToString(mode_.load()) << "\","
        << "\"cal_mode\":\"" << cal_mode_str << "\","
        << "\"cal_profile_id\":" << active_cal_.profile_id << ","
        << "\"uptime_s\":" << (governor_.lastSnapshot().uptime_ms / 1000u) << ","
        << "\"governor_state\":\"" << health::governorStateToString(governor_.state()) << "\","
        << "\"post_status\":" << (post_report_.overall_ok ? "\"PASS\"" : "\"WARN\"") << ","
        << "\"camera_status\":\"" << camera_.statusString() << "\","
        << "\"wifi\":" << network_.statusJson() << ","
        << "\"mqtt\":" << mqtt_.statusJson() << ","
        << "\"quality_flags\":" << telemetry::formatQualityFlagsArray(latest_record_.quality_flags)
        << "}";
    return oss.str();
}

bool SuaraApp::startTasks() {
    running_.store(true);
#ifdef ESP_PLATFORM
    // Core 1, Priority 20: Dedicated Real-Time Audio DMA + Acoustic DSP pipeline
    xTaskCreatePinnedToCore(
        [](void* arg) {
            auto* app = static_cast<SuaraApp*>(arg);
            while (app->running_.load()) {
                app->stepAudioBlock();
                // Yield 1 tick if DSP overran deadline so IDLE1 WDT stays fed during overload
                if (app->last_dsp_ms_ >= static_cast<float>(audio::kBlockDeadlineMs)) {
                    vTaskDelay(1);
                }
            }
            vTaskDelete(nullptr);
        },
        "audio_dsp_task", 12288, this, 20, nullptr, 1);

    // Core 0, Priority 8: 1 Hz Maintenance, Data Logger, MQTT Flush, Recorder Writer
    // Polls interactive serial console every 50 ms for snappy CLI response
    xTaskCreatePinnedToCore(
        [](void* arg) {
            auto* app = static_cast<SuaraApp*>(arg);
            int64_t next_maintenance_us = 0;
            int64_t next_waveform_us = 0;
            while (app->running_.load()) {
                app->terminal_.pollUsbSerial();
                const int64_t now_us = esp_timer_get_time();
                app->gps_.poll(now_us / 1000);
                if (now_us >= next_waveform_us) {
                    const bool protecting_dsp =
                        app->governor_.state() == health::GovernorState::PRECISION_PROTECTION;
                    next_waveform_us = now_us + (protecting_dsp ? 500000 : 250000);
                    app->broadcastLiveWaveform();
                }
                if (now_us >= next_maintenance_us) {
                    next_maintenance_us = now_us + 1000000;
                    app->stepMaintenance1Hz();
                }
                vTaskDelay(pdMS_TO_TICKS(50));
            }
            vTaskDelete(nullptr);
        },
        "telemetry_task", 20480, this, 8, nullptr, 0);

    // Core 0, Priority 6: Edge Audio Classification + Sensor Fusion
    xTaskCreatePinnedToCore(
        [](void* arg) {
            auto* app = static_cast<SuaraApp*>(arg);
            while (app->running_.load()) {
                app->stepAudioAi();
                vTaskDelay(pdMS_TO_TICKS(500));
            }
            vTaskDelete(nullptr);
        },
        "audio_ai_task", 8192, this, 6, nullptr, 0);

    // Core 0, Priority 5: Governor-Gated OV5640 Traffic Vision + Tracking
    xTaskCreatePinnedToCore(
        [](void* arg) {
            auto* app = static_cast<SuaraApp*>(arg);
            while (app->running_.load()) {
                const uint64_t started_us = esp_timer_get_time();
                app->stepVisionFrame();
                const uint64_t period_us = 1000000u / app->vision_target_fps_.load();
                const uint64_t elapsed_us = esp_timer_get_time() - started_us;
                const uint32_t wait_ms = elapsed_us < period_us ? (period_us - elapsed_us + 999) / 1000 : 0;
                vTaskDelay(std::max<TickType_t>(1, pdMS_TO_TICKS(wait_ms)));
            }
            vTaskDelete(nullptr);
        },
        "vision_task", 10240, this, 5, nullptr, 0);

    ESP_LOGI(kTag, "SUARA FreeRTOS tasks started (Core 1 audio_dsp prio 20, Core 0 services)");
#endif
    return true;
}

void SuaraApp::stop() {
    running_.store(false);
    web_.stop();
    mqtt_.stop();
    audio_.stop();
    camera_.deinit();
    logger_.closeJournal();
}

} // namespace suara
