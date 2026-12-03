#include "system_health.h"
#include "board_config.h"

#include <algorithm>
#include <iomanip>
#include <sstream>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#endif

namespace suara {
namespace health {

const char* governorStateToString(GovernorState s) {
    switch (s) {
        case GovernorState::NORMAL:               return "NORMAL";
        case GovernorState::RESOURCE_WARNING:     return "RESOURCE_WARNING";
        case GovernorState::RESOURCE_CONSTRAINED: return "RESOURCE_CONSTRAINED";
        case GovernorState::PRECISION_PROTECTION: return "PRECISION_PROTECTION";
        case GovernorState::RECOVERY:             return "RECOVERY";
    }
    return "NORMAL";
}

const char* evidenceStateToString(EvidenceState s) {
    switch (s) {
        case EvidenceState::NOT_IMPLEMENTED:                return "NOT_IMPLEMENTED";
        case EvidenceState::IMPLEMENTED_UNVERIFIED:         return "IMPLEMENTED_UNVERIFIED";
        case EvidenceState::UNIT_TESTED:                    return "UNIT_TESTED";
        case EvidenceState::NUMERICALLY_VERIFIED:           return "NUMERICALLY_VERIFIED";
        case EvidenceState::SIMULATED_ONLY:                 return "SIMULATED_ONLY";
        case EvidenceState::SOFTWARE_BUILT_HARDWARE_PENDING:return "SOFTWARE_BUILT_HARDWARE_PENDING";
        case EvidenceState::HARDWARE_TESTED:                return "HARDWARE_TESTED";
        case EvidenceState::PHYSICALLY_CALIBRATED:          return "PHYSICALLY_CALIBRATED";
        case EvidenceState::STANDARDS_CONFORMITY_VERIFIED:  return "STANDARDS_CONFORMITY_VERIFIED";
        case EvidenceState::NOT_APPLICABLE:                 return "NOT_APPLICABLE";
    }
    return "IMPLEMENTED_UNVERIFIED";
}

ResourceGovernor::ResourceGovernor() : thresh_() {
    initRegistries();
}

ResourceGovernor::ResourceGovernor(const Thresholds& thresh) : thresh_(thresh) {
    initRegistries();
}

void ResourceGovernor::reset() {
    state_ = GovernorState::NORMAL;
    pending_target_ = GovernorState::NORMAL;
    pending_ticks_ = 0;
    recovery_ticks_ = 0;
    transitions_ = 0;
}

void ResourceGovernor::initRegistries() {
    standards_ = {
        {"IEC 61672-1", "Electroacoustics - Sound level meters (Design Target)",
         "Independent A/C/Z weighting, Fast/Slow, Leq, LCpeak, overload/under-range flags",
         EvidenceState::NUMERICALLY_VERIFIED,
         "Digital DSP chain targets Class 1 tolerances; physical INMP441 MEMS hardware (~61 dBA SNR) cannot achieve full Class 1 conformity without accredited transducer & type approval."},
        {"IEC 61672-2/-3", "Pattern evaluation & periodic testing",
         "Accredited laboratory acoustic & environmental tests",
         EvidenceState::SOFTWARE_BUILT_HARDWARE_PENDING,
         "Requires accredited laboratory testing on physical hardware."},
        {"IEC 61260-1", "Electroacoustics - Octave-band and fractional-octave-band filters",
         "31-band 1/3-octave exact base-10 (20 Hz-20 kHz, validated 63 Hz-8 kHz)",
         EvidenceState::NUMERICALLY_VERIFIED,
         "Continuous multirate order-6 Butterworth filter bank verified numerically; extended 20-50 Hz & 10-20 kHz flagged as microphone-limited."},
        {"IEC 60942", "Electroacoustics - Sound calibrators",
         "94 dB / 114 dB 1 kHz Class 1 acoustic calibrator workflow",
         EvidenceState::IMPLEMENTED_UNVERIFIED,
         "On-device Mode B auto-calibration workflow implemented; physical calibrator verification pending hardware bring-up."},
        {"JCGM 100 / 106", "GUM Uncertainty & Guard-Band Decision Rules",
         "Expanded uncertainty (k=2) and ILAC G8 screening guard bands",
         EvidenceState::NUMERICALLY_VERIFIED,
         "Propagates sensitivity, frequency-response, ADC, and environmental terms."},
        {"ISO 1996-1/-2", "Description, measurement and assessment of environmental noise",
         "Statistical percentiles L10/L50/L90/L95, LAE, tonal prominence, metadata",
         EvidenceState::NUMERICALLY_VERIFIED,
         "Field protocol completeness enforced; no legal compliance claimed if incomplete."},
        {"SNI 8427:2017 / KEP-48", "Indonesian Environmental Noise Screening",
         "Editable regulatory zone profiles with protocol-completeness guardrails",
         EvidenceState::IMPLEMENTED_UNVERIFIED,
         "Verify official regulatory text and accredited calibration before official reporting."},
        {"IEC 61010/60529/61326", "Safety, Enclosure IP & EMC",
         "Hardware electrical safety, ingress protection, electromagnetic compatibility",
         EvidenceState::NOT_APPLICABLE,
         "Not verified; hardware prototype stage only."},
    };

    requirements_ = {
        {"ACQ-001", "Acquisition", "48 kHz 24-bit signed PCM I2S DMA in internal SRAM with integrity counters",
         EvidenceState::UNIT_TESTED, "audio_driver + audio_integrity"},
        {"MET-001", "Metrology", "Independent continuous A/C/Z weighting (never band-summed) + exact double Leq",
         EvidenceState::NUMERICALLY_VERIFIED, "weighting_filters + acoustic_engine"},
        {"MET-002", "Metrology", "No fake 0 dB or 14.9 dB outputs on silence/invalid input; explicit 18 QualityFlags",
         EvidenceState::NUMERICALLY_VERIFIED, "acoustic_math + telemetry"},
        {"OCT-001", "Octave", "31-band base-10 1/3-octave multirate continuous filter bank (20 Hz-20 kHz)",
         EvidenceState::NUMERICALLY_VERIFIED, "octave_analyzer"},
        {"FFT-001", "Spectral", "4096-pt Hann FFT with exact coherent gain, ENBW PSD, peak interpolation",
         EvidenceState::NUMERICALLY_VERIFIED, "fft_analyzer"},
        {"CAL-001", "Calibration", "Single-gain sensitivity + bounded stable SOS EQ optimizer + NVS persistence",
         EvidenceState::NUMERICALLY_VERIFIED, "calibration + filter_optimizer + data_logger"},
        {"DAT-001", "Storage", "Power-loss-resilient CRC32 journal & bounded 48 kHz PCM24 WAV recorder",
         EvidenceState::UNIT_TESTED, "data_logger + recorder"},
        {"TEL-001", "Telemetry", "Legacy kebisingan/alat1 (41 fields) + schema v2 suara/{id}/* from single record",
         EvidenceState::UNIT_TESTED, "telemetry + mqtt_service"},
        {"AI-001", "Edge AI", "12-class acoustic classifier + QVGA/160x120 vehicle CV tracker + temporal fusion",
         EvidenceState::UNIT_TESTED, "audio_classifier + vision_classifier + sensor_fusion"},
        {"RT-001", "Real-Time", "10.667 ms Core 1 DSP deadline protection via adaptive Resource Governor",
         EvidenceState::UNIT_TESTED, "system_health + suara_app"},
        {"UI-001", "Web UI", "100% offline precompressed embedded SPA (<100 KiB) + WebSocket + engineering terminal",
         EvidenceState::UNIT_TESTED, "web_server + terminal + web/"},
        {"SYS-001", "Hardware", "ESP32-S3 N16R8 ESP-0100 zero-conflict GPIO map verified via static_assert",
         EvidenceState::SOFTWARE_BUILT_HARDWARE_PENDING, "board_config"},
    };
}

GovernorPolicy ResourceGovernor::policyForState(GovernorState s) {
    GovernorPolicy p{};
    p.core_metrology_protected = true;
    switch (s) {
        case GovernorState::NORMAL:
            p.allow_camera = true;
            p.allow_vision_cv = true;
            p.allow_audio_ai = true;
            p.allow_ws_binary_fast = true;
            p.allow_recording = true;
            p.allow_mqtt_publish = true;
            break;
        case GovernorState::RESOURCE_WARNING:
            // Shed high-rate binary WebSocket stream first
            p.allow_camera = true;
            p.allow_vision_cv = true;
            p.allow_audio_ai = true;
            p.allow_ws_binary_fast = false;
            p.allow_recording = true;
            p.allow_mqtt_publish = true;
            break;
        case GovernorState::RESOURCE_CONSTRAINED:
            // Shed camera/CV and fast WS; keep core metrology, audio AI, logging, MQTT
            p.allow_camera = false;
            p.allow_vision_cv = false;
            p.allow_audio_ai = true;
            p.allow_ws_binary_fast = false;
            p.allow_recording = true;
            p.allow_mqtt_publish = true;
            break;
        case GovernorState::PRECISION_PROTECTION:
            // Protect Core 1 precision SLM & data integrity above all optional tasks
            p.allow_camera = false;
            p.allow_vision_cv = false;
            p.allow_audio_ai = false;
            p.allow_ws_binary_fast = false;
            p.allow_recording = false;
            p.allow_mqtt_publish = true;
            break;
        case GovernorState::RECOVERY:
            // Re-enable recording & audio AI before restoring camera/CV
            p.allow_camera = false;
            p.allow_vision_cv = false;
            p.allow_audio_ai = true;
            p.allow_ws_binary_fast = false;
            p.allow_recording = true;
            p.allow_mqtt_publish = true;
            break;
    }
    return p;
}

GovernorState ResourceGovernor::classifyInstant(const ResourceSnapshot& snap) const {
    if (snap.internal_sram_free < thresh_.critical_internal_free_bytes ||
        snap.dsp_block_exec_ms >= thresh_.critical_dsp_ms ||
        snap.cpu_core1_pct >= thresh_.critical_cpu_core1_pct ||
        snap.dsp_deadline_misses > 0) {
        return GovernorState::PRECISION_PROTECTION;
    }
    if (snap.internal_sram_free < thresh_.constrained_internal_free_bytes ||
        snap.psram_free < thresh_.constrained_psram_free_bytes ||
        snap.dsp_block_exec_ms >= thresh_.constrained_dsp_ms) {
        return GovernorState::RESOURCE_CONSTRAINED;
    }
    if (snap.internal_sram_free < thresh_.warn_internal_free_bytes ||
        snap.psram_free < thresh_.warn_psram_free_bytes ||
        snap.dsp_block_exec_ms >= thresh_.warn_dsp_ms ||
        snap.cpu_core1_pct >= thresh_.warn_cpu_core1_pct) {
        return GovernorState::RESOURCE_WARNING;
    }
    return GovernorState::NORMAL;
}

GovernorState ResourceGovernor::update(const ResourceSnapshot& snap) {
    last_snap_ = snap;
    const GovernorState instant = classifyInstant(snap);

    auto severity = [](GovernorState s) -> int {
        switch (s) {
            case GovernorState::NORMAL: return 0;
            case GovernorState::RECOVERY: return 1;
            case GovernorState::RESOURCE_WARNING: return 2;
            case GovernorState::RESOURCE_CONSTRAINED: return 3;
            case GovernorState::PRECISION_PROTECTION: return 4;
        }
        return 0;
    };

    const int cur_sev = severity(state_);
    const int ins_sev = severity(instant);

    if (ins_sev > cur_sev) {
        // Escalation path with hysteresis (immediate if PRECISION_PROTECTION & deadline miss)
        const bool immediate = (instant == GovernorState::PRECISION_PROTECTION &&
                                (snap.dsp_deadline_misses > 0 ||
                                 snap.internal_sram_free < thresh_.critical_internal_free_bytes));
        if (immediate) {
            state_ = instant;
            pending_ticks_ = 0;
            recovery_ticks_ = 0;
            transitions_++;
        } else {
            if (pending_target_ == instant) {
                pending_ticks_++;
            } else {
                pending_target_ = instant;
                pending_ticks_ = 1;
            }
            if (pending_ticks_ >= thresh_.escalate_hysteresis_ticks) {
                state_ = instant;
                pending_ticks_ = 0;
                recovery_ticks_ = 0;
                transitions_++;
            }
        }
    } else if (ins_sev < cur_sev) {
        // Controlled recovery with hysteresis through RECOVERY state
        pending_ticks_ = 0;
        recovery_ticks_++;
        if (recovery_ticks_ >= thresh_.recover_hysteresis_ticks) {
            recovery_ticks_ = 0;
            if (state_ == GovernorState::PRECISION_PROTECTION ||
                state_ == GovernorState::RESOURCE_CONSTRAINED) {
                state_ = GovernorState::RECOVERY;
                transitions_++;
            } else if (state_ == GovernorState::RECOVERY ||
                       state_ == GovernorState::RESOURCE_WARNING) {
                state_ = (instant == GovernorState::NORMAL) ? GovernorState::NORMAL : instant;
                transitions_++;
            }
        }
    } else {
        pending_ticks_ = 0;
        if (state_ == GovernorState::RECOVERY && instant == GovernorState::NORMAL) {
            recovery_ticks_++;
            if (recovery_ticks_ >= thresh_.recover_hysteresis_ticks) {
                state_ = GovernorState::NORMAL;
                recovery_ticks_ = 0;
                transitions_++;
            }
        } else {
            recovery_ticks_ = 0;
        }
    }

    return state_;
}

ResourceSnapshot ResourceGovernor::captureSystemSnapshot(float dsp_exec_ms, float dsp_peak_ms,
                                                         uint64_t dsp_misses,
                                                         uint32_t audio_q, uint32_t rec_q,
                                                         uint32_t mqtt_q) const {
    ResourceSnapshot s = last_snap_;
    s.dsp_block_exec_ms = dsp_exec_ms;
    s.dsp_block_peak_ms = dsp_peak_ms;
    s.dsp_deadline_misses = dsp_misses;
    s.audio_queue_depth = audio_q;
    s.recorder_queue_depth = rec_q;
    s.mqtt_queue_depth = mqtt_q;

#ifdef ESP_PLATFORM
    const auto now_us = static_cast<uint64_t>(esp_timer_get_time());
    s.uptime_ms = now_us / 1000;
#if configGENERATE_RUN_TIME_STATS && CONFIG_FREERTOS_RUN_TIME_STATS_USING_ESP_TIMER
    using Counter = configRUN_TIME_COUNTER_TYPE;
    static uint64_t previous_us = 0;
    static Counter previous_idle0 = 0;
    static Counter previous_idle1 = 0;
    const Counter idle0 = ulTaskGetIdleRunTimeCounterForCore(0);
    const Counter idle1 = ulTaskGetIdleRunTimeCounterForCore(1);
    if (previous_us && now_us > previous_us) {
        const double dt = static_cast<double>(now_us - previous_us);
        const auto busy = [dt](Counter delta) {
            return static_cast<float>(std::clamp(100.0 * (1.0 - delta / dt), 0.0, 100.0));
        };
        s.cpu_busy_core0_pct = busy(static_cast<Counter>(idle0 - previous_idle0));
        s.cpu_busy_core1_pct = busy(static_cast<Counter>(idle1 - previous_idle1));
    }
    previous_us = now_us;
    previous_idle0 = idle0;
    previous_idle1 = idle1;
#endif
    s.internal_sram_free = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    s.internal_sram_min_free = static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    s.internal_largest_block = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    s.dma_free_bytes = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_DMA));
    s.dma_largest_block = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
    s.psram_free = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    s.psram_min_free = static_cast<uint32_t>(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM));
    s.psram_largest_block = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    s.cpu_core1_pct = (dsp_exec_ms / s.dsp_deadline_ms) * 100.0f;
    if (s.cpu_core1_pct > 100.0f) s.cpu_core1_pct = 100.0f;
#else
    s.uptime_ms += 1000;
    s.cpu_core1_pct = (dsp_exec_ms / s.dsp_deadline_ms) * 100.0f;
    if (s.cpu_core1_pct > 100.0f) s.cpu_core1_pct = 100.0f;
#endif
    return s;
}

PostReport ResourceGovernor::runPost(bool audio_ok, bool psram_ok,
                                     bool storage_ok, bool camera_ok) const {
    PostReport rep{};
    rep.timestamp_ms = last_snap_.uptime_ms;

    const auto pin_val = board::validateBoardPinMap();
    rep.checks.push_back({"POST-PIN", "GPIO conflict & reserved pin verification",
                          pin_val.ok, false,
                          pin_val.ok ? "Zero conflicts" : "Pin conflict detected"});
    rep.checks.push_back({"POST-PSRAM", "8 MiB Octal PSRAM availability",
                          psram_ok, false,
                          psram_ok ? "PSRAM detected & mapped" : "PSRAM unavailable"});
    rep.checks.push_back({"POST-AUDIO", "I2S0 INMP441 audio driver initialization",
                          audio_ok, false,
                          audio_ok ? "I2S0 48kHz PCM24 ready" : "I2S0 unavailable or self-test"});
    rep.checks.push_back({"POST-STORAGE", "Journal & calibration NVS persistence",
                          storage_ok, false,
                          storage_ok ? "Storage mounted" : "RAM fallback mode"});
    rep.checks.push_back({"POST-CAMERA", "OV5640 camera probe (optional)",
                          camera_ok, !camera_ok,
                          camera_ok ? "OV5640 ready" : "CAMERA_UNAVAILABLE (non-fatal)"});

    rep.overall_ok = pin_val.ok && psram_ok && audio_ok;
    return rep;
}

std::string ResourceGovernor::postReportJson(const PostReport& r) {
    std::ostringstream oss;
    oss << "{\"overall_ok\":" << (r.overall_ok ? "true" : "false")
        << ",\"timestamp_ms\":" << r.timestamp_ms << ",\"checks\":[";
    for (size_t i = 0; i < r.checks.size(); ++i) {
        const auto& c = r.checks[i];
        if (i > 0) oss << ",";
        oss << "{\"id\":\"" << c.id << "\",\"description\":\"" << c.description
            << "\",\"passed\":" << (c.passed ? "true" : "false")
            << ",\"skipped\":" << (c.skipped ? "true" : "false")
            << ",\"detail\":\"" << c.detail << "\"}";
    }
    oss << "]}";
    return oss.str();
}

std::string ResourceGovernor::resourcesJson() const {
    const auto& s = last_snap_;
    const auto pol = policy();
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "{"
        << "\"governor_state\":\"" << governorStateToString(state_) << "\","
        << "\"transitions\":" << transitions_ << ","
        << "\"uptime_ms\":" << s.uptime_ms << ","
        << "\"flash\":{\"total_bytes\":" << s.flash_total_bytes
        << ",\"used_est_bytes\":" << s.flash_used_est_bytes << "},"
        << "\"internal_sram\":{\"total\":" << s.internal_sram_total
        << ",\"free\":" << s.internal_sram_free
        << ",\"min_free\":" << s.internal_sram_min_free
        << ",\"largest_block\":" << s.internal_largest_block << "},"
        << "\"dma\":{\"free\":" << s.dma_free_bytes
        << ",\"largest_block\":" << s.dma_largest_block << "},"
        << "\"psram\":{\"total\":" << s.psram_total
        << ",\"free\":" << s.psram_free
        << ",\"min_free\":" << s.psram_min_free
        << ",\"largest_block\":" << s.psram_largest_block << "},"
        << "\"cpu\":{\"core0_pct\":" << s.cpu_core0_pct
        << ",\"core1_pct\":" << s.cpu_core1_pct
        << ",\"measured_core0_pct\":" << (s.cpu_busy_core0_pct >= 0 ? std::to_string(s.cpu_busy_core0_pct) : "null")
        << ",\"measured_core1_pct\":" << (s.cpu_busy_core1_pct >= 0 ? std::to_string(s.cpu_busy_core1_pct) : "null") << "},"
        << "\"dsp\":{\"exec_ms\":" << s.dsp_block_exec_ms
        << ",\"peak_ms\":" << s.dsp_block_peak_ms
        << ",\"deadline_ms\":" << s.dsp_deadline_ms
        << ",\"deadline_misses\":" << s.dsp_deadline_misses << "},"
        << "\"queues\":{\"audio\":" << s.audio_queue_depth
        << ",\"audio_cap\":" << s.audio_queue_capacity
        << ",\"recorder\":" << s.recorder_queue_depth
        << ",\"mqtt\":" << s.mqtt_queue_depth
        << ",\"camera\":" << s.camera_queue_depth << "},"
        << "\"policy\":{\"allow_camera\":" << (pol.allow_camera ? "true" : "false")
        << ",\"allow_vision_cv\":" << (pol.allow_vision_cv ? "true" : "false")
        << ",\"allow_audio_ai\":" << (pol.allow_audio_ai ? "true" : "false")
        << ",\"allow_ws_binary_fast\":" << (pol.allow_ws_binary_fast ? "true" : "false")
        << ",\"allow_recording\":" << (pol.allow_recording ? "true" : "false")
        << ",\"core_metrology_protected\":true},"
        << "\"tasks\":[";
    for (size_t i = 0; i < s.tasks.size(); ++i) {
        const auto& t = s.tasks[i];
        if (i > 0) oss << ",";
        oss << "{\"name\":\"" << t.name << "\",\"stack_size\":" << t.stack_size_bytes
            << ",\"hwm_bytes\":" << t.stack_hwm_bytes
            << ",\"core\":" << t.core_id
            << ",\"priority\":" << t.priority << "}";
    }
    oss << "]}";
    return oss.str();
}

std::string ResourceGovernor::standardsJson() const {
    std::ostringstream oss;
    oss << "{\"design_target\":\"IEC 61672 Class 1 Design Target (Unaccredited Software/Prototype)\","
        << "\"standards\":[";
    for (size_t i = 0; i < standards_.size(); ++i) {
        const auto& st = standards_[i];
        if (i > 0) oss << ",";
        oss << "{\"code\":\"" << st.code << "\","
            << "\"title\":\"" << st.title << "\","
            << "\"scope\":\"" << st.scope << "\","
            << "\"state\":\"" << evidenceStateToString(st.state) << "\","
            << "\"notes\":\"" << st.notes << "\"}";
    }
    oss << "]}";
    return oss.str();
}

std::string ResourceGovernor::requirementsJson() const {
    std::ostringstream oss;
    oss << "{\"requirements\":[";
    for (size_t i = 0; i < requirements_.size(); ++i) {
        const auto& rq = requirements_[i];
        if (i > 0) oss << ",";
        oss << "{\"id\":\"" << rq.id << "\","
            << "\"category\":\"" << rq.category << "\","
            << "\"summary\":\"" << rq.summary << "\","
            << "\"state\":\"" << evidenceStateToString(rq.state) << "\","
            << "\"verification_ref\":\"" << rq.verification_ref << "\"}";
    }
    oss << "]}";
    return oss.str();
}

} // namespace health
} // namespace suara
