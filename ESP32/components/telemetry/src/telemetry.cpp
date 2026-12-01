#include "telemetry.h"

#include <cmath>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace suara {
namespace telemetry {

namespace {

void appendJsonNumberOrNull(std::ostringstream& oss, double val, int precision = 2) {
    if (std::isfinite(val)) {
        oss << std::fixed << std::setprecision(precision) << val;
    } else {
        oss << "null";
    }
}

void appendLE16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void appendLE32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

const char* intervalName(IntervalId id) {
    switch (id) {
        case IntervalId::INT_1S:      return "1s";
        case IntervalId::INT_10S:     return "10s";
        case IntervalId::INT_60S:     return "60s";
        case IntervalId::INT_15M:     return "15m";
        case IntervalId::INT_1H:      return "1h";
        case IntervalId::INT_SESSION: return "session";
        default:                      return "1s";
    }
}

} // namespace

std::string formatQualityFlagsArray(uint32_t flags) {
    static constexpr struct { uint32_t bit; const char* name; } kNames[] = {
        {QF_UNCALIBRATED,                "UNCALIBRATED"},
        {QF_FACTORY_ESTIMATE,            "FACTORY_ESTIMATE"},
        {QF_PROFILE_EXPIRED,             "PROFILE_EXPIRED"},
        {QF_PROFILE_MISMATCH,            "PROFILE_MISMATCH"},
        {QF_TIME_UNSYNCHRONIZED,         "TIME_UNSYNCHRONIZED"},
        {QF_INSUFFICIENT_DURATION,       "INSUFFICIENT_DURATION"},
        {QF_INSUFFICIENT_COVERAGE,       "INSUFFICIENT_COVERAGE"},
        {QF_SAMPLE_LOSS,                 "SAMPLE_LOSS"},
        {QF_DMA_OVERRUN,                 "DMA_OVERRUN"},
        {QF_DIGITAL_CLIPPING,            "DIGITAL_CLIPPING"},
        {QF_ACOUSTIC_OVERLOAD_RISK,      "ACOUSTIC_OVERLOAD_RISK"},
        {QF_BELOW_VALIDATED_RANGE,       "BELOW_VALIDATED_RANGE"},
        {QF_ABOVE_VALIDATED_RANGE,       "ABOVE_VALIDATED_RANGE"},
        {QF_FREQUENCY_RANGE_UNVALIDATED, "FREQUENCY_RANGE_UNVALIDATED"},
        {QF_FILTER_SETTLING,             "FILTER_SETTLING"},
        {QF_REFERENCE_UNAVAILABLE,       "REFERENCE_UNAVAILABLE"},
        {QF_ENVIRONMENT_UNVERIFIED,      "ENVIRONMENT_UNVERIFIED"},
        {QF_STORAGE_FAILURE,             "STORAGE_FAILURE"},
    };
    std::ostringstream oss;
    oss << "[";
    bool first = true;
    for (const auto& kv : kNames) {
        if ((flags & kv.bit) != 0) {
            if (!first) oss << ",";
            oss << "\"" << kv.name << "\"";
            first = false;
        }
    }
    oss << "]";
    return oss.str();
}

std::string topicV2(const std::string& device_id, const char* channel) {
    return "suara/" + (device_id.empty() ? std::string("dev_001") : device_id) + "/" + channel;
}

LegacySerializationResult serializeLegacyMqtt(const MeasurementRecord& rec,
                                              const DeviceContext& ctx,
                                              uint64_t tanda_seq) {
    LegacySerializationResult res{};
    res.topic = kLegacyMqttTopic;

    // Select 1s in calib_mode==1, primary (60s) in calib_mode==0
    const IntervalLeq& iv = (ctx.legacy_calib_mode == 1)
                                ? rec.intervals[static_cast<size_t>(IntervalId::INT_1S)]
                                : rec.intervals[static_cast<size_t>(rec.primary_interval)];

    const double laeq = std::isfinite(iv.laeq_db) ? iv.laeq_db : rec.laeq_primary_db;
    const double lceq = std::isfinite(iv.lceq_db) ? iv.lceq_db : rec.lceq_primary_db;
    const double lzeq = std::isfinite(iv.lzeq_db) ? iv.lzeq_db : rec.lzeq_primary_db;

    if (!std::isfinite(laeq) || !std::isfinite(lceq) || !std::isfinite(lzeq)) {
        res.publishable = false;
        res.reject_reason = "Invalid/non-finite broadband Leq (refusing to publish fake 0/14.9 dB)";
        return res;
    }

    const double* bands = (ctx.legacy_calib_mode == 1) ? rec.octave.leq_1s_z_db : rec.octave.leq_60s_z_db;
    // Fallback to 1s bands if 60s band has not settled yet, still requiring finite values
    bool use_1s_fallback = false;
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        if (!std::isfinite(bands[i])) {
            use_1s_fallback = true;
            break;
        }
    }
    if (use_1s_fallback) {
        bands = rec.octave.leq_1s_z_db;
    }
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        if (!std::isfinite(bands[i])) {
            res.publishable = false;
            res.reject_reason = "Invalid/non-finite 1/3-octave band level";
            return res;
        }
    }

    const double lat = ctx.gps.valid ? ctx.gps.latitude_deg : 0.0;
    const double lon = ctx.gps.valid ? ctx.gps.longitude_deg : 0.0;
    const double batt = (ctx.power.available && ctx.power.battery_pct >= 0.0f)
                            ? static_cast<double>(ctx.power.battery_pct)
                            : 0.0;

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(3);
    // Exact field order & naming from New_Software/services/telemetry.py
    oss << "{"
        << "\"no_dev\":\"" << ctx.device_id << "\","
        << "\"tanda\":" << tanda_seq << ","
        << "\"leq_total_weighted_a\":" << laeq << ","
        << "\"leq_total_weighted_c\":" << lceq << ","
        << "\"calib_mode\":" << ctx.legacy_calib_mode << ","
        << "\"leq_total\":" << lzeq << ","
        << "\"lat\":" << std::setprecision(6) << lat << ","
        << "\"lon\":" << lon << ","
        << "\"gps_valid\":" << (ctx.gps.valid ? "true" : "false") << ","
        << "\"batt\":" << std::setprecision(2) << batt;

    oss << std::setprecision(3);
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        oss << ",\"" << kLegacyFrequencyKeys[i] << "\":" << bands[i];
    }
    oss << "}";

    res.publishable = true;
    res.payload_json = oss.str();
    return res;
}

std::string serializeV2Measurement(const MeasurementRecord& rec, const DeviceContext& ctx) {
    const IntervalLeq& prim = rec.intervals[static_cast<size_t>(rec.primary_interval)];
    std::ostringstream oss;
    oss << "{"
        << "\"schema_version\":" << kSchemaV2Version << ","
        << "\"device_id\":\"" << ctx.device_id << "\","
        << "\"seq\":" << rec.sequence_number << ","
        << "\"timestamp_us\":" << rec.timestamp_us << ","
        << "\"epoch_ms\":" << rec.epoch_ms << ","
        << "\"interval\":\"" << intervalName(rec.primary_interval) << "\","
        << "\"window_mode\":\"" << (rec.integration_mode == IntegrationMode::FIXED ? "fixed" : "rolling") << "\","
        << "\"partial\":" << (!prim.complete ? "true" : "false") << ","
        << "\"elapsed_s\":" << std::fixed << std::setprecision(2) << prim.elapsed_s << ","
        << "\"laeq\":"; appendJsonNumberOrNull(oss, rec.laeq_primary_db);
    oss << ",\"lzeq\":"; appendJsonNumberOrNull(oss, rec.lzeq_primary_db);
    oss << ",\"lceq\":"; appendJsonNumberOrNull(oss, rec.lceq_primary_db);
    oss << ",\"laf\":";  appendJsonNumberOrNull(oss, rec.time_weighting.laf_db);
    oss << ",\"las\":";  appendJsonNumberOrNull(oss, rec.time_weighting.las_db);
    oss << ",\"lafmax\":"; appendJsonNumberOrNull(oss, rec.time_weighting.laf_max_db);
    oss << ",\"lcpeak\":"; appendJsonNumberOrNull(oss, rec.time_weighting.lc_peak_db);
    oss << ",\"lae\":";  appendJsonNumberOrNull(oss, prim.lae_db);
    oss << ",\"l10\":";  appendJsonNumberOrNull(oss, rec.statistics.la10_db);
    oss << ",\"l50\":";  appendJsonNumberOrNull(oss, rec.statistics.la50_db);
    oss << ",\"l90\":";  appendJsonNumberOrNull(oss, rec.statistics.la90_db);
    oss << ",\"l95\":";  appendJsonNumberOrNull(oss, rec.statistics.la95_db);
    oss << ",\"uncertainty_db\":"; appendJsonNumberOrNull(oss, rec.uncertainty.expanded_u_db);
    oss << ",\"cal_profile_id\":" << rec.calibration_profile_id
        << ",\"quality_flags_mask\":" << rec.quality_flags
        << ",\"quality_flags\":" << formatQualityFlagsArray(rec.quality_flags)
        << ",\"gps\":{\"valid\":" << (ctx.gps.valid ? "true" : "false") << ",\"lat\":";
    if (ctx.gps.valid) appendJsonNumberOrNull(oss, ctx.gps.latitude_deg, 6); else oss << "null";
    oss << ",\"lon\":";
    if (ctx.gps.valid) appendJsonNumberOrNull(oss, ctx.gps.longitude_deg, 6); else oss << "null";
    oss << "}}";
    return oss.str();
}

std::string serializeV2Octave(const MeasurementRecord& rec, const DeviceContext& ctx) {
    std::ostringstream oss;
    oss << "{\"schema_version\":" << kSchemaV2Version
        << ",\"device_id\":\"" << ctx.device_id << "\""
        << ",\"seq\":" << rec.sequence_number
        << ",\"timestamp_us\":" << rec.timestamp_us
        << ",\"valid\":" << (rec.octave.valid ? "true" : "false")
        << ",\"validated_band_range\":[63,8000]"
        << ",\"bands_z_1s\":[";
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        if (i > 0) oss << ",";
        appendJsonNumberOrNull(oss, rec.octave.leq_1s_z_db[i]);
    }
    oss << "],\"bands_a_1s\":[";
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        if (i > 0) oss << ",";
        appendJsonNumberOrNull(oss, rec.octave.leq_1s_a_db[i]);
    }
    oss << "],\"bands_c_1s\":[";
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        if (i > 0) oss << ",";
        appendJsonNumberOrNull(oss, rec.octave.leq_1s_c_db[i]);
    }
    oss << "],\"band_sum_z_diagnostic_db\":";
    appendJsonNumberOrNull(oss, rec.octave.band_sum_z_diagnostic_db);
    oss << ",\"quality_flags\":" << formatQualityFlagsArray(rec.quality_flags) << "}";
    return oss.str();
}

std::string serializeV2Event(const FusedEventRecord& ev, const DeviceContext& ctx) {
    std::ostringstream oss;
    oss << "{\"schema_version\":" << kSchemaV2Version
        << ",\"device_id\":\"" << ctx.device_id << "\""
        << ",\"event_id\":" << ev.event_id
        << ",\"timestamp_us\":" << ev.timestamp_us
        << ",\"association_type\":\"" << fusion_association_name(ev.association_type) << "\""
        << ",\"correlation_score\":" << std::fixed << std::setprecision(3) << ev.temporal_correlation_score
        << ",\"spatial_localization_supported\":false"
        << ",\"per_source_spl_estimated\":false"
        << ",\"laeq\":"; appendJsonNumberOrNull(oss, ev.acoustic_valid ? ev.laeq_db : NAN);
    oss << ",\"lzeq\":"; appendJsonNumberOrNull(oss, ev.acoustic_valid ? ev.lzeq_db : NAN);
    oss << ",\"lcpeak\":"; appendJsonNumberOrNull(oss, ev.acoustic_valid ? ev.lc_peak_db : NAN);
    oss << ",\"acoustic_class\":\"" << audio_class_name(ev.acoustic_class) << "\""
        << ",\"acoustic_confidence\":" << std::setprecision(3) << ev.acoustic_confidence
        << ",\"primary_visual_class\":\"" << vehicle_class_name(ev.primary_visual_class) << "\""
        << ",\"visual_total_active\":" << ev.visual_total_active
        << ",\"visual_total_crossings\":" << ev.visual_total_crossings
        << ",\"quality_flags\":" << formatQualityFlagsArray(ev.acoustic_quality_flags)
        << "}";
    return oss.str();
}

std::string serializeV2Health(const health::ResourceGovernor& gov, const DeviceContext& ctx) {
    std::ostringstream oss;
    oss << "{\"schema_version\":" << kSchemaV2Version
        << ",\"device_id\":\"" << ctx.device_id << "\""
        << ",\"mode\":\"" << ctx.operating_mode << "\""
        << ",\"resources\":" << gov.resourcesJson() << "}";
    return oss.str();
}

std::string serializeV2Calibration(const CalibrationProfile& cal, const DeviceContext& ctx) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(3);
    oss << "{\"schema_version\":" << kSchemaV2Version
        << ",\"device_id\":\"" << ctx.device_id << "\""
        << ",\"profile_id\":" << cal.profile_id
        << ",\"revision\":" << cal.revision
        << ",\"mode\":" << static_cast<int>(cal.mode)
        << ",\"sensitivity_dbfs_at_94db\":" << cal.sensitivity_dbfs_at_94db
        << ",\"reference_spl_db\":" << cal.reference_spl_db
        << ",\"pa_per_norm_unit\":" << cal.pa_per_norm_unit
        << ",\"comp_enabled\":" << (cal.comp_enabled ? "true" : "false")
        << ",\"comp_sos_count\":" << static_cast<int>(cal.comp_sos_count)
        << ",\"validation_passed\":" << (cal.validation_passed ? "true" : "false")
        << ",\"validation_1khz_error_db\":"; appendJsonNumberOrNull(oss, cal.validation_1khz_error_db);
    oss << "}";
    return oss.str();
}

std::string serializeV2Standards(const health::ResourceGovernor& gov, const DeviceContext& ctx) {
    std::ostringstream oss;
    oss << "{\"schema_version\":" << kSchemaV2Version
        << ",\"device_id\":\"" << ctx.device_id << "\""
        << ",\"standards\":" << gov.standardsJson() << "}";
    return oss.str();
}

std::string serializeWebMetricsJson(const MeasurementRecord& rec,
                                    const DeviceContext& ctx,
                                    const std::vector<FusedEventRecord>& recent_events,
                                    const char* octave_weighting,
                                    const char* octave_window) {
    const IntervalLeq& prim = rec.intervals[static_cast<size_t>(rec.primary_interval)];
    const IntervalLeq& int1s = rec.intervals[static_cast<size_t>(IntervalId::INT_1S)];
    // Prefer primary interval Leq; if primary has not yet accumulated a finite value while 1s has, expose 1s with partial=true
    const double laeq_out = std::isfinite(rec.laeq_primary_db) ? rec.laeq_primary_db : int1s.laeq_db;
    const double lzeq_out = std::isfinite(rec.lzeq_primary_db) ? rec.lzeq_primary_db : int1s.lzeq_db;
    const double lceq_out = std::isfinite(rec.lceq_primary_db) ? rec.lceq_primary_db : int1s.lceq_db;
    const double lc_minus_la = (std::isfinite(lceq_out) && std::isfinite(laeq_out))
                                   ? (lceq_out - laeq_out)
                                   : NAN;
    const uint32_t kInvalidatingMask = QF_SAMPLE_LOSS | QF_DMA_OVERRUN | QF_DIGITAL_CLIPPING | QF_FILTER_SETTLING;
    const bool measurement_valid = std::isfinite(laeq_out) && ((rec.quality_flags & kInvalidatingMask) == 0);

    std::ostringstream oss;
    oss << "{"
        << "\"seq\":" << rec.sequence_number << ","
        << "\"timestamp_us\":" << rec.timestamp_us << ","
        << "\"measurement_valid\":" << (measurement_valid ? "true" : "false") << ","
        << "\"laeq\":"; appendJsonNumberOrNull(oss, laeq_out);
    oss << ",\"lzeq\":"; appendJsonNumberOrNull(oss, lzeq_out);
    oss << ",\"lceq\":"; appendJsonNumberOrNull(oss, lceq_out);
    oss << ",\"waveform_rms_dbfs\":"; appendJsonNumberOrNull(oss, rec.dbfs_rms_1s);
    oss << ",\"waveform_peak_dbfs\":"; appendJsonNumberOrNull(oss, rec.dbfs_peak_1s);
    oss << ",\"interval\":\"" << intervalName(rec.primary_interval) << "\""
        << ",\"window_mode\":\"" << (rec.integration_mode == IntegrationMode::FIXED ? "fixed" : "rolling") << "\""
        << ",\"partial\":" << (!prim.complete ? "true" : "false")
        << ",\"elapsed_s\":" << std::fixed << std::setprecision(2) << prim.elapsed_s
        << ",\"uncertainty_db\":"; appendJsonNumberOrNull(oss, rec.uncertainty.expanded_u_db);
    oss << ",\"laf\":"; appendJsonNumberOrNull(oss, rec.time_weighting.laf_db);
    oss << ",\"las\":"; appendJsonNumberOrNull(oss, rec.time_weighting.las_db);
    oss << ",\"lafmax\":"; appendJsonNumberOrNull(oss, rec.time_weighting.laf_max_db);
    oss << ",\"lcpeak\":"; appendJsonNumberOrNull(oss, rec.time_weighting.lc_peak_db);
    oss << ",\"l10\":"; appendJsonNumberOrNull(oss, rec.statistics.la10_db);
    oss << ",\"l50\":"; appendJsonNumberOrNull(oss, rec.statistics.la50_db);
    oss << ",\"l90\":"; appendJsonNumberOrNull(oss, rec.statistics.la90_db);
    oss << ",\"l95\":"; appendJsonNumberOrNull(oss, rec.statistics.la95_db);
    oss << ",\"lae\":"; appendJsonNumberOrNull(oss, prim.lae_db);
    oss << ",\"lc_minus_la\":"; appendJsonNumberOrNull(oss, lc_minus_la);
    oss << ",\"sample_rate_hz\":" << kSampleRateHz
        << ",\"duration_s\":" << std::setprecision(2) << prim.elapsed_s
        << ",\"samples_expected\":" << ctx.audio_integrity.samples_expected
        << ",\"samples_acquired\":" << ctx.audio_integrity.samples_acquired
        << ",\"samples_lost\":" << ctx.audio_integrity.samples_lost
        << ",\"samples_clipped\":" << ctx.audio_integrity.samples_clipped
        << ",\"coverage_pct\":" << std::setprecision(2) << ctx.audio_integrity.coveragePct()
        << ",\"audio_hw\":{\"mic_connected\":" << (ctx.mic_connected ? "true" : "false")
        << ",\"active_slot\":\"" << (ctx.using_right_slot ? "RIGHT" : "LEFT") << "\""
        << ",\"sck_pin\":" << ctx.audio_sck_pin
        << ",\"ws_pin\":" << ctx.audio_ws_pin
        << ",\"sd_pin\":" << ctx.audio_sd_pin
        << ",\"left_nonzero\":" << ctx.left_nonzero
        << ",\"right_nonzero\":" << ctx.right_nonzero
        << ",\"left_peak_abs\":" << ctx.left_peak_abs
        << ",\"right_peak_abs\":" << ctx.right_peak_abs
        << ",\"raw_left0\":" << ctx.raw_left0
        << ",\"raw_right0\":" << ctx.raw_right0
        << ",\"lag1_corr\":" << std::setprecision(3) << ctx.audio_integrity.last_lag1_corr
        << ",\"zero_blocks\":" << ctx.audio_integrity.zero_blocks << "}"
        << ",\"quality_flags\":" << formatQualityFlagsArray(rec.quality_flags)
        << ",\"quality_flags_mask\":" << rec.quality_flags;

    // 31-band octave spectrum object
    const double* z_src = rec.octave.leq_1s_z_db;
    if (std::strcmp(octave_window, "60s") == 0) z_src = rec.octave.leq_60s_z_db;
    else if (std::strcmp(octave_window, "session") == 0) z_src = rec.octave.leq_session_z_db;

    oss << ",\"octave_31\":{\"weighting\":\"" << octave_weighting
        << "\",\"window\":\"" << octave_window << "\",\"z\":[";
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        if (i > 0) oss << ",";
        appendJsonNumberOrNull(oss, z_src[i]);
    }
    oss << "],\"a\":[";
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        if (i > 0) oss << ",";
        appendJsonNumberOrNull(oss, rec.octave.leq_1s_a_db[i]);
    }
    oss << "],\"c\":[";
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        if (i > 0) oss << ",";
        appendJsonNumberOrNull(oss, rec.octave.leq_1s_c_db[i]);
    }
    oss << "],\"raw\":[";
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        if (i > 0) oss << ",";
        appendJsonNumberOrNull(oss, rec.octave.leq_1s_z_db[i]);
    }
    oss << "],\"peak_hold\":[";
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        if (i > 0) oss << ",";
        appendJsonNumberOrNull(oss, rec.octave.max_hold_z_db[i]);
    }
    oss << "],\"valid_mask\":[";
    for (size_t i = 0; i < kOctaveBandCount; ++i) {
        if (i > 0) oss << ",";
        oss << ((i >= kOctaveValidatedMinIdx && i <= kOctaveValidatedMaxIdx) ? "true" : "false");
    }
    oss << "]}";

    // Tonal & LF indicators
    oss << ",\"tonal_prominence_db\":"; appendJsonNumberOrNull(oss, rec.tonal.prominence_db);
    oss << ",\"lf_indicator\":"; appendJsonNumberOrNull(oss, rec.exposure.lf_indicator_db);

    // Edge AI Audio Classification
    oss << ",\"audio_class\":{"
        << "\"label\":\"" << audio_class_name(ctx.audio_class.predicted_class) << "\","
        << "\"confidence\":" << std::setprecision(3) << ctx.audio_class.confidence << ","
        << "\"status\":\"" << audio_model_status_name(ctx.audio_class.model_status) << "\","
        << "\"ambiguous\":" << (ctx.audio_class.ambiguous ? "true" : "false") << ","
        << "\"per_class_spl_estimated\":false,"
        << "\"top3\":[";
    for (int i = 0; i < 3; ++i) {
        if (i > 0) oss << ",";
        oss << "{\"label\":\"" << audio_class_name(ctx.audio_class.top3[i].label)
            << "\",\"prob\":" << std::setprecision(3) << ctx.audio_class.top3[i].probability << "}";
    }
    oss << "]}";

    // Traffic Vision & Tracker
    const auto& sc = ctx.tracker.session_counts;
    oss << ",\"vision\":{"
        << "\"available\":" << (ctx.camera_available ? "true" : "false") << ","
        << "\"fps\":" << std::setprecision(1) << ctx.vision_fps << ","
        << "\"speed_calibrated\":false,"
        << "\"counts\":{\"motorcycle\":" << sc.by_class[0]
        << ",\"car\":" << sc.by_class[1]
        << ",\"van\":" << sc.by_class[2]
        << ",\"heavy_vehicle\":" << sc.by_class[3]
        << ",\"total\":" << sc.total << "},"
        << "\"tracks\":[";
    bool first_trk = true;
    for (size_t i = 0; i < kTrackerMaxTracks; ++i) {
        const auto& t = ctx.tracker.tracks[i];
        if (!t.active) continue;
        if (!first_trk) oss << ",";
        first_trk = false;
        oss << "{\"id\":" << t.track_id << ",\"x\":" << t.x << ",\"y\":" << t.y
            << ",\"w\":" << t.w << ",\"h\":" << t.h
            << ",\"label\":\"" << vehicle_class_name(t.label) << "\""
            << ",\"confidence\":" << std::setprecision(2) << t.confidence << "}";
    }
    oss << "]}";

    // Recent fused events
    oss << ",\"events\":[";
    for (size_t i = 0; i < recent_events.size(); ++i) {
        if (i > 0) oss << ",";
        oss << serializeV2Event(recent_events[i], ctx);
    }
    oss << "]";

    // MQTT status
    oss << ",\"mqtt\":{\"connected\":" << (ctx.mqtt_connected ? "true" : "false")
        << ",\"topic\":\"" << ctx.mqtt_topic << "\""
        << ",\"tx_ok\":" << ctx.mqtt_tx_ok
        << ",\"tx_err\":" << ctx.mqtt_tx_err
        << ",\"queued\":" << ctx.mqtt_queued << "}}";

    return oss.str();
}

std::vector<uint8_t> encodeWsBinaryFft(uint32_t seq, uint32_t fs_hz, uint16_t fft_size,
                                       const float* bins, uint16_t bin_count, uint8_t flags) {
    std::vector<uint8_t> buf;
    buf.reserve(16 + static_cast<size_t>(bin_count) * sizeof(float));
    appendLE16(buf, 0x5355u);
    buf.push_back(static_cast<uint8_t>(WsBinaryFrameType::FFT_FLOAT32));
    buf.push_back(flags);
    appendLE32(buf, seq);
    appendLE32(buf, fs_hz);
    appendLE16(buf, bin_count);
    appendLE16(buf, fft_size);
    if (bins && bin_count > 0) {
        const auto* raw = reinterpret_cast<const uint8_t*>(bins);
        buf.insert(buf.end(), raw, raw + static_cast<size_t>(bin_count) * sizeof(float));
    }
    return buf;
}

std::vector<uint8_t> encodeWsBinaryWaveform(uint32_t seq, uint32_t fs_hz, uint16_t samples_per_bin,
                                            const int16_t* minmax_pairs, uint16_t point_count, uint8_t flags) {
    std::vector<uint8_t> buf;
    buf.reserve(16 + static_cast<size_t>(point_count) * 2u * sizeof(int16_t));
    appendLE16(buf, 0x5355u);
    buf.push_back(static_cast<uint8_t>(WsBinaryFrameType::WAVEFORM_MINMAX_I16));
    buf.push_back(flags);
    appendLE32(buf, seq);
    appendLE32(buf, fs_hz);
    appendLE16(buf, point_count);
    appendLE16(buf, samples_per_bin);
    if (minmax_pairs && point_count > 0) {
        const auto* raw = reinterpret_cast<const uint8_t*>(minmax_pairs);
        buf.insert(buf.end(), raw, raw + static_cast<size_t>(point_count) * 2u * sizeof(int16_t));
    }
    return buf;
}

std::vector<uint8_t> encodeWsBinaryOctave31(uint32_t seq, uint32_t fs_hz,
                                            const float bands[kOctaveBandCount], uint8_t flags) {
    std::vector<uint8_t> buf;
    buf.reserve(16 + kOctaveBandCount * sizeof(float));
    appendLE16(buf, 0x5355u);
    buf.push_back(static_cast<uint8_t>(WsBinaryFrameType::OCTAVE31_FLOAT32));
    buf.push_back(flags);
    appendLE32(buf, seq);
    appendLE32(buf, fs_hz);
    appendLE16(buf, static_cast<uint16_t>(kOctaveBandCount));
    appendLE16(buf, 0u);
    const auto* raw = reinterpret_cast<const uint8_t*>(bands);
    buf.insert(buf.end(), raw, raw + kOctaveBandCount * sizeof(float));
    return buf;
}

} // namespace telemetry
} // namespace suara
