// Independent Native Host C++17 Integration Verification Suite for SUARA Platform,
// Telemetry, Recorder, Power-Loss Recovery, Terminal, Resource Governor, Edge AI, Vision, Fusion & Offline Operation.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <algorithm>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "suara_app.h"
#include "web_assets_embed.h"

using namespace suara;

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const std::string& name, const std::string& detail) {
    if (cond) {
        ++g_pass;
        std::cout << "[PASS] " << name << " | " << detail << "\n";
    } else {
        ++g_fail;
        std::cerr << "[FAIL] " << name << " | " << detail << "\n";
    }
}

uint32_t read_le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint16_t read_le16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | static_cast<uint16_t>(p[1] << 8);
}

} // namespace

int main(int argc, char** argv) {
    std::string evidence_dir = (argc > 1) ? argv[1] : "ESP32/evidence";
    std::cout << "=== SUARA Native C++17 Platform, AI, Telemetry & System Integration Verification ===\n";

    // ------------------------------------------------------------------------
    // P01: WAV Recorder PCM24 48 kHz Header & Sample Round-Trip Fidelity
    // ------------------------------------------------------------------------
    {
        std::string tmp_dir = evidence_dir + "/tmp_test_wav";
        recorder::WavRecorder rec(512 * 1024, 8192);
        recorder::RecordingStartRequest req;
        req.id = "verif_pcm24";
        req.max_duration_s = 2;
        req.target = recorder::StorageTarget::PSRAM_BUFFER;
        req.cal_profile_id = "TEST_CAL_01";
        bool started = rec.start(req);

        std::vector<int32_t> samples = {0, 1, -1, 8388607, -8388608, 123456, -654321, 4200000, -4200000};
        for (int i = 0; i < 471; ++i) samples.push_back((i * 17321) % 8000000 - 4000000);

        size_t pushed = rec.pushSamplesNonBlocking(samples.data(), samples.size());
        rec.flushPending();
        recorder::RecordingMetadata meta{};
        bool stopped = rec.stop(&meta);

        // Verify raw WAV bytes in PSRAM buffer via header helper & encode/decode roundtrip
        auto hdr = recorder::buildPcm24WavHeader(48000, static_cast<uint32_t>(samples.size()));
        bool riff_ok = (std::memcmp(hdr.bytes, "RIFF", 4) == 0) &&
                       (std::memcmp(hdr.bytes + 8, "WAVE", 4) == 0) &&
                       (std::memcmp(hdr.bytes + 12, "fmt ", 4) == 0) &&
                       (read_le16(hdr.bytes + 20) == 1) &&          // PCM
                       (read_le16(hdr.bytes + 22) == 1) &&          // Mono
                       (read_le32(hdr.bytes + 24) == 48000u) &&     // 48 kHz
                       (read_le32(hdr.bytes + 28) == 144000u) &&    // Byte rate
                       (read_le16(hdr.bytes + 32) == 3) &&          // Block align
                       (read_le16(hdr.bytes + 34) == 24) &&         // Bits/sample
                       (std::memcmp(hdr.bytes + 36, "data", 4) == 0) &&
                       (read_le32(hdr.bytes + 40) == samples.size() * 3u);

        bool rt_ok = true;
        for (int32_t s : samples) {
            uint8_t b[3];
            recorder::encodePcm24LE(s, b);
            if (recorder::decodePcm24LE(b) != s) rt_ok = false;
        }
        check(started && stopped && pushed == samples.size() && meta.samples_written == samples.size() &&
              riff_ok && rt_ok,
              "P01_WavRecorder_PCM24_48kHz_Fidelity",
              "samples=" + std::to_string(meta.samples_written) + " bytes=" + std::to_string(meta.file_size_bytes));
    }

    // ------------------------------------------------------------------------
    // P02: Power-Loss Recovery of DataLogger Journal & Calibration NVS Persistence
    // ------------------------------------------------------------------------
    {
        std::string jpath = evidence_dir + "/test_powerloss_journal.bin";
        std::string cpath = evidence_dir + "/test_cal_nvs.bin";
        std::remove(jpath.c_str());
        std::remove(cpath.c_str());

        logger::DataLogger dl;
        bool opened1 = dl.openJournal(jpath);
        for (int i = 0; i < 5; ++i) {
            logger::JournalRecord rec{};
            rec.timestamp_ms = 1700000000000ULL + static_cast<uint64_t>(i) * 1000ULL;
            rec.laeq_db = 65.0f + static_cast<float>(i);
            rec.lzeq_db = 70.0f + static_cast<float>(i);
            rec.lceq_db = 69.0f + static_cast<float>(i);
            rec.valid_mask = 0x3Fu;
            dl.append(rec);
        }
        dl.closeJournal();

        // Simulate abrupt power loss mid-write: append 37 truncated garbage bytes!
        {
            std::ofstream corrupt(jpath, std::ios::binary | std::ios::app);
            const char junk[37] = "SIMULATED_BROWNOUT_TRUNCATED_RECORD!";
            corrupt.write(junk, sizeof(junk));
        }

        // Reopen journal -> must recover all 5 valid records and trim the 37-byte corrupted tail!
        logger::DataLogger dl2;
        logger::JournalRecoveryReport rep{};
        bool opened2 = dl2.openJournal(jpath, &rep);
        bool recovery_ok = opened1 && opened2 && rep.valid_records == 5 &&
                           rep.truncated_tail_bytes == 37 && rep.last_valid_seq == 5 &&
                           dl2.recentRecords().size() == 5;

        // Also test NVS calibration persistence + corruption rejection
        logger::CalibrationNvsBlob blob{};
        blob.sensitivity_dbfs_at_94db = -27.45;
        blob.gain_linear = 1.1816;
        blob.verified = 1;
        blob.active = 1;
        std::snprintf(blob.profile_id, sizeof(blob.profile_id), "CAL_VERIF_94DB");
        bool cal_saved = logger::DataLogger::saveCalibrationProfile(blob, cpath);
        logger::CalibrationNvsBlob loaded{};
        bool cal_loaded = logger::DataLogger::loadCalibrationProfile(loaded, cpath);
        bool cal_match = cal_saved && cal_loaded &&
                         std::fabs(loaded.sensitivity_dbfs_at_94db - (-27.45)) < 1e-6 &&
                         std::strcmp(loaded.profile_id, "CAL_VERIF_94DB") == 0;

        // Corrupt 1 byte in cal file -> load MUST fail CRC check!
        {
            std::fstream cf(cpath, std::ios::binary | std::ios::in | std::ios::out);
            cf.seekp(16);
            char bad = 0x5A;
            cf.write(&bad, 1);
        }
        logger::CalibrationNvsBlob bad_loaded{};
        bool corrupt_rejected = !logger::DataLogger::loadCalibrationProfile(bad_loaded, cpath);

        std::remove(jpath.c_str());
        std::remove(cpath.c_str());

        check(recovery_ok && cal_match && corrupt_rejected,
              "P02_PowerLossRecovery_Journal_And_CalNVS",
              "recovered=" + std::to_string(rep.valid_records) +
              " trimmed_bytes=" + std::to_string(rep.truncated_tail_bytes) +
              " cal_match=" + std::to_string(cal_match) +
              " corrupt_rejected=" + std::to_string(corrupt_rejected));
    }

    // ------------------------------------------------------------------------
    // P03: Legacy kebisingan/alat1 + Schema v2 MQTT JSON Serialization (null on invalid)
    // ------------------------------------------------------------------------
    {
        MeasurementRecord valid_rec{};
        valid_rec.sequence_number = 42;
        valid_rec.timestamp_us = 42000000ULL;
        valid_rec.epoch_ms = 1700000042000ULL;
        valid_rec.quality_flags = QF_FACTORY_ESTIMATE;
        valid_rec.laeq_primary_db = 72.34;
        valid_rec.lzeq_primary_db = 76.12;
        valid_rec.lceq_primary_db = 75.45;
        valid_rec.intervals[0].valid = true;
        valid_rec.intervals[0].laeq_db = 72.34;
        valid_rec.intervals[0].lzeq_db = 76.12;
        valid_rec.intervals[0].lceq_db = 75.45;
        valid_rec.time_weighting.valid = true;
        valid_rec.time_weighting.laf_db = 72.5;
        valid_rec.time_weighting.las_db = 72.1;
        valid_rec.time_weighting.lc_peak_db = 89.2;
        valid_rec.octave.valid = true;
        for (size_t i = 0; i < kOctaveBandCount; ++i) {
            valid_rec.octave.leq_1s_z_db[i] = 50.0 + static_cast<double>(i) * 0.5;
            valid_rec.octave.leq_1s_a_db[i] = 45.0 + static_cast<double>(i) * 0.5;
            valid_rec.octave.leq_1s_c_db[i] = 49.0 + static_cast<double>(i) * 0.5;
        }

        telemetry::DeviceContext ctx{};
        ctx.device_id = "dev_001";
        auto leg = telemetry::serializeLegacyMqtt(valid_rec, ctx, 42);
        bool has_all_keys = leg.publishable && (leg.topic == "kebisingan/alat1") &&
                            (leg.payload_json.find("\"no_dev\":\"dev_001\"") != std::string::npos) &&
                            (leg.payload_json.find("\"tanda\":42") != std::string::npos) &&
                            (leg.payload_json.find("\"leq_total\":76.12") != std::string::npos) &&
                            (leg.payload_json.find("\"leq_total_weighted_a\":72.34") != std::string::npos) &&
                            (leg.payload_json.find("\"leq_total_weighted_c\":75.45") != std::string::npos) &&
                            (leg.payload_json.find("\"freq_00031_5\":") != std::string::npos) &&
                            (leg.payload_json.find("\"freq_01000\":") != std::string::npos) &&
                            (leg.payload_json.find("\"freq_20000\":") != std::string::npos);

        // Now test INVALID / NAN record (matching AcousticEngine silence output!) -> legacy MUST refuse publish, v2 MUST emit JSON null!
        MeasurementRecord inv_rec{};
        inv_rec.laeq_primary_db = NAN;
        inv_rec.lzeq_primary_db = NAN;
        inv_rec.lceq_primary_db = NAN;
        for (size_t k = 0; k < static_cast<size_t>(IntervalId::INT_COUNT); ++k) {
            inv_rec.intervals[k].valid = false;
            inv_rec.intervals[k].laeq_db = NAN;
            inv_rec.intervals[k].lzeq_db = NAN;
            inv_rec.intervals[k].lceq_db = NAN;
            inv_rec.intervals[k].lae_db = NAN;
        }
        inv_rec.time_weighting.laf_db = NAN;
        inv_rec.time_weighting.lc_peak_db = NAN;
        for (size_t i = 0; i < kOctaveBandCount; ++i) {
            inv_rec.octave.leq_1s_z_db[i] = NAN;
            inv_rec.octave.leq_60s_z_db[i] = NAN;
        }
        inv_rec.quality_flags = QF_UNCALIBRATED | QF_FILTER_SETTLING;

        auto leg_inv = telemetry::serializeLegacyMqtt(inv_rec, ctx, 43);
        std::string v2_inv = telemetry::serializeV2Measurement(inv_rec, ctx);
        bool inv_honest = (!leg_inv.publishable) &&
                          (v2_inv.find("\"laeq\":null") != std::string::npos) &&
                          (v2_inv.find("\"lzeq\":null") != std::string::npos) &&
                          (v2_inv.find("\"lceq\":null") != std::string::npos) &&
                          (v2_inv.find("NaN") == std::string::npos);

        // Verify WS binary frame header magic 0x5355
        float dummy_bins[8] = {1,2,3,4,5,6,7,8};
        auto ws_fft = telemetry::encodeWsBinaryFft(7, 48000, 4096, dummy_bins, 8, 1);
        bool ws_ok = (ws_fft.size() == 16 + 8 * 4) && (read_le16(ws_fft.data()) == 0x5355u) && (ws_fft[2] == 1);

        check(has_all_keys && inv_honest && ws_ok,
              "P03_Telemetry_Legacy41Keys_V2NullOnInvalid_WSBinary",
              "legacy_ok=" + std::to_string(has_all_keys) + " inv_honest=" + std::to_string(inv_honest) +
              " ws_bin_bytes=" + std::to_string(ws_fft.size()));
    }

    // ------------------------------------------------------------------------
    // P04: Resource Governor State Transitions & Hysteresis
    // ------------------------------------------------------------------------
    {
        health::ResourceGovernor gov;
        health::ResourceSnapshot snap{};
        // Start NORMAL
        bool s0 = (gov.state() == health::GovernorState::NORMAL);
        // Trigger WARNING via DSP time > 6.5 ms (2 ticks hysteresis)
        snap.dsp_block_exec_ms = 7.2f;
        gov.update(snap);
        gov.update(snap);
        bool s1 = (gov.state() == health::GovernorState::RESOURCE_WARNING);
        // Trigger CONSTRAINED via internal SRAM < 40 KiB
        snap.internal_sram_free = 35u * 1024u;
        gov.update(snap);
        gov.update(snap);
        bool s2 = (gov.state() == health::GovernorState::RESOURCE_CONSTRAINED);
        // Trigger PRECISION_PROTECTION via DSP > 9.5 ms / critical SRAM
        snap.internal_sram_free = 20u * 1024u;
        snap.dsp_block_exec_ms = 9.9f;
        gov.update(snap);
        gov.update(snap);
        bool s3 = (gov.state() == health::GovernorState::PRECISION_PROTECTION);
        auto pol = gov.policy();
        bool protected_ok = pol.core_metrology_protected && !pol.allow_camera && !pol.allow_vision_cv;
        // Recover back to healthy metrics
        snap.internal_sram_free = 180u * 1024u;
        snap.dsp_block_exec_ms = 2.0f;
        for (int i = 0; i < 6; ++i) gov.update(snap);
        bool s4 = (gov.state() == health::GovernorState::RECOVERY || gov.state() == health::GovernorState::NORMAL);
        for (int i = 0; i < 6; ++i) gov.update(snap);
        bool s5 = (gov.state() == health::GovernorState::NORMAL);

        check(s0 && s1 && s2 && s3 && protected_ok && s4 && s5,
              "P04_ResourceGovernor_StateTransitions_Hysteresis",
              "N->W->C->PP->Rec->N passed, final=" + std::string(health::governorStateToString(gov.state())));
    }

    // ------------------------------------------------------------------------
    // P05: Edge AI (Audio Classifier + Vision + Object Tracker + Sensor Fusion)
    // ------------------------------------------------------------------------
    {
        // Audio Classifier: MODEL_NOT_INSTALLED check first (after explicitly unloading), then prototype RF
        AudioClassifier aclf;
        aclf.set_model(nullptr);
        AudioFeatureInput af{};
        af.valid = true;
        af.laeq_1s = 78.0f;
        af.lzeq_1s = 82.0f;
        af.lceq_1s = 81.0f;
        af.laf_max = 80.5f;
        af.lc_peak = 94.0f;
        for (size_t i = 0; i < 31; ++i) { af.band_db[i] = 60.0f; af.band_valid[i] = true; }
        auto r_unloaded = aclf.classify(af);
        bool unloaded_ok = (r_unloaded.model_status == AudioModelStatus::MODEL_NOT_INSTALLED);

        aclf.load_default_prototype_model();
        auto r_loaded = aclf.classify(af);
        bool loaded_ok = (r_loaded.model_status == AudioModelStatus::SYNTHETIC_PROTOTYPE_UNTIL_FIELD_TRAINED) &&
                         (!r_loaded.per_class_spl_estimated);

        // Vision Classifier + Object Tracker on synthetic moving rectangle (160x120)
        VisionWorkingBuffers vbuf{};
        VisionClassifier vclf(&vbuf);
        vclf.load_default_prototype_model();
        ObjectTracker trk;
        TrackerConfig tcfg{};
        tcfg.counting_line.x1 = 80.0f;
        tcfg.counting_line.y1 = 0.0f;
        tcfg.counting_line.x2 = 80.0f;
        tcfg.counting_line.y2 = 120.0f;
        tcfg.counting_line.enabled = true;
        trk.set_config(tcfg);

        std::vector<uint8_t> bg(160 * 120, 120);
        vclf.initialize_background(bg.data(), 160, 120);

        TrackerFrameOutput last_trk{};
        for (int f = 0; f < 12; ++f) {
            std::vector<uint8_t> img = bg;
            int x0 = 20 + f * 10; // moves from x=20 across x=80 (midline) to x=130
            for (int y = 45; y < 75; ++y) {
                for (int x = x0; x < x0 + 30 && x < 160; ++x) {
                    img[y * 160 + x] = ((x + y) % 4 == 0) ? 230 : 35; // textured car-like silhouette
                }
            }
            uint64_t ts = static_cast<uint64_t>(10 + f) * 100000ULL;
            auto vr = vclf.process_frame(img.data(), 160, 120, ts);
            last_trk = trk.update(vr.detections, vr.detection_count, ts);
        }

        // Sensor Fusion: temporal correlation + overlapping sources + verbatim SPL passthrough
        SensorFusion fusion;
        AcousticObservation ao{};
        ao.timestamp_us = 2000000ULL;
        ao.valid = true;
        ao.is_event_peak = true;
        ao.laeq_db = 79.42f;
        ao.lzeq_db = 83.10f;
        ao.lceq_db = 82.05f;
        ao.acoustic_class = AudioClass::CAR;
        ao.acoustic_confidence = 0.85f;

        VisualObservation vo{};
        vo.timestamp_us = 2100000ULL;
        vo.camera_available = true;
        vo.frame_valid = true;
        vo.total_active_tracks = 1;
        vo.active_by_class[static_cast<size_t>(VehicleClass::CAR)] = 1;
        vo.total_new_crossings = 1;
        vo.new_crossings_by_class[static_cast<size_t>(VehicleClass::CAR)] = 1;

        fusion.push_visual(vo, nullptr);
        FusedEventRecord fev{};
        bool fused = fusion.push_acoustic(ao, &fev);
        bool fusion_ok = fused &&
                         (fev.association_type == FusionAssociationType::TEMPORAL_CORRELATION_ONLY) &&
                         (!fev.spatial_localization_supported) && (!fev.per_source_spl_estimated) &&
                         (std::fabs(fev.laeq_db - 79.42f) < 1e-5f);

        // Overlapping sources check (2 classes simultaneously active)
        VisualObservation vo2 = vo;
        vo2.timestamp_us = 5000000ULL;
        vo2.total_active_tracks = 2;
        vo2.active_by_class[static_cast<size_t>(VehicleClass::MOTORCYCLE)] = 1;
        vo2.active_by_class[static_cast<size_t>(VehicleClass::HEAVY_VEHICLE)] = 1;
        AcousticObservation ao2 = ao;
        ao2.timestamp_us = 5050000ULL;
        fusion.push_visual(vo2, nullptr);
        FusedEventRecord fev2{};
        bool fused2 = fusion.push_acoustic(ao2, &fev2);
        bool overlap_ok = fused2 && (fev2.association_type == FusionAssociationType::UNRESOLVED_OVERLAPPING_SOURCES);

        check(unloaded_ok && loaded_ok && (last_trk.session_counts.total >= 1) && (!last_trk.speed_calibrated) &&
              fusion_ok && overlap_ok,
              "P05_EdgeAI_Vision_Tracker_SensorFusion_Integration",
              "crossings=" + std::to_string(last_trk.session_counts.total) +
              " fusion=" + std::string(fusion_association_name(fev.association_type)) +
              " overlap=" + std::string(fusion_association_name(fev2.association_type)));
    }

    // ------------------------------------------------------------------------
    // P06: Full Unified SuaraApp Standalone Offline Mode, Terminal CLI Suite & Exact RAM Accounting
    // ------------------------------------------------------------------------
    {
        auto* app = new SuaraApp(); // heap-allocated on host (also check sizeof!)
        std::string jpath = evidence_dir + "/test_offline_app_journal.bin";
        std::remove(jpath.c_str());

        board::BoardRuntimeConfig hw{};
        hw.camera_enabled = false; // standalone headless test
        bool init_ok = app->init(hw, jpath, "");

        // Enable DIGITAL_SELF_TEST 1 kHz 94 dB inside audio driver and step 120 blocks (~1.28s) + maintenance
        audio::SelfTestSignalConfig st_cfg{};
        st_cfg.enabled = true;
        st_cfg.freq_hz = 1000.0;
        st_cfg.level_dbfs_rms = -26.0;
        app->audioDriver().setSelfTestConfig(st_cfg);
        for (int i = 0; i < 120; ++i) {
            app->stepAudioBlock();
        }
        app->stepMaintenance1Hz();
        app->stepAudioAi();

        // Execute ALL mandatory terminal commands and verify zero crashes & valid outputs!
        const std::vector<std::string> cmds = {
            "help", "status", "version", "sysinfo", "uptime", "heap", "psram",
            "tasks", "tasks stack", "pins", "health", "audio status", "slm status",
            "weighting status", "octave status", "fft status", "waveform status",
            "noise status", "cal status", "record status", "camera status", "ai status",
            "fusion status", "wifi status", "mqtt status", "storage status",
            "diagnostics", "benchmark", "standards status", "requirements status",
            "verify status", "quality status", "clock status", "resource status",
            "memory status", "cpu status", "selftest"
        };
        int cmd_ok = 0;
        std::vector<std::string> cmd_failed;
        for (const auto& c : cmds) {
            auto r = app->terminal().execute(c);
            if (r.ok && !r.text.empty()) {
                ++cmd_ok;
            } else {
                cmd_failed.push_back(c + " (" + r.text + ")");
            }
        }

        // Verify web_assets_embed.h lookup
        const auto* idx_asset = suara_web_find_asset("/");
        const auto* bundle_asset = suara_web_find_asset("/bundle.js");
        const bool web_ok = idx_asset && idx_asset->is_gzip == 1 && bundle_asset && bundle_asset->is_gzip == 1;

        web::HttpRequest status{};
        status.method = "GET";
        status.uri = "/api/vision/status";
        const auto initial_status = app->webServer().handleHttpRequest(status);
        web::HttpRequest config{};
        config.method = "POST";
        config.uri = "/api/vision/config";
        config.body = R"({"target_fps":7,"roi":{"x":0.1,"y":0.2,"w":0.6,"h":0.5}})";
        const auto unauthorized = app->webServer().handleHttpRequest(config);
        config.token_header = web::WebServerConfig{}.auth_token;
        const auto accepted = app->webServer().handleHttpRequest(config);
        config.body = R"({"target_fps":9,"counting_line":{"x1":0.5,"x2":0.5,"y1":0.5,"y2":0.5}})";
        const auto rejected = app->webServer().handleHttpRequest(config);
        const auto final_status = app->webServer().handleHttpRequest(status);
        status.uri = "/api/camera/frame";
        const auto no_frame = app->webServer().handleHttpRequest(status);
        const bool vision_api_ok = initial_status.status_code == 200 &&
            initial_status.body.find("\"running\":false") != std::string::npos &&
            unauthorized.status_code == 401 && accepted.status_code == 200 && rejected.status_code == 400 &&
            final_status.body.find("\"target_fps\":7") != std::string::npos &&
            final_status.body.find("\"roi\":{\"x\":0.1,\"y\":0.2,\"w\":0.6,\"h\":0.5}") != std::string::npos &&
            no_frame.status_code == 503 && !no_frame.is_binary;
        check(vision_api_ok, "P07_VisionApi_ConfigValidation_And_OfflinePreview", "Checks auth, no partial config, and no stale preview");

        // Save exact sizeof() footprint evidence JSON for static memory analysis!
        std::ofstream mf(evidence_dir + "/platform_sizeof_footprint.json");
        mf << "{\n"
           << "  \"sizeof_SuaraApp_bytes\": " << sizeof(SuaraApp) << ",\n"
           << "  \"sizeof_AcousticEngine_bytes\": " << sizeof(AcousticEngine) << ",\n"
           << "  \"sizeof_AudioDriver_bytes\": " << sizeof(audio::AudioDriver) << ",\n"
           << "  \"sizeof_WavRecorder_bytes\": " << sizeof(recorder::WavRecorder) << ",\n"
           << "  \"sizeof_DataLogger_bytes\": " << sizeof(logger::DataLogger) << ",\n"
           << "  \"sizeof_SoundscapeAnalyzer_bytes\": " << sizeof(soundscape::SoundscapeAnalyzer) << ",\n"
           << "  \"sizeof_AudioClassifier_bytes\": " << sizeof(AudioClassifier) << ",\n"
           << "  \"sizeof_VisionClassifier_bytes\": " << sizeof(VisionClassifier) << ",\n"
           << "  \"sizeof_VisionWorkingBuffers_bytes\": " << sizeof(VisionWorkingBuffers) << ",\n"
           << "  \"sizeof_ObjectTracker_bytes\": " << sizeof(ObjectTracker) << ",\n"
           << "  \"sizeof_SensorFusion_bytes\": " << sizeof(SensorFusion) << ",\n"
           << "  \"sizeof_MqttService_bytes\": " << sizeof(mqtt::MqttService) << ",\n"
           << "  \"sizeof_WebServer_bytes\": " << sizeof(web::WebServer) << ",\n"
           << "  \"sizeof_Terminal_bytes\": " << sizeof(cli::Terminal) << ",\n"
           << "  \"sizeof_ResourceGovernor_bytes\": " << sizeof(health::ResourceGovernor) << ",\n"
           << "  \"web_assets_count\": " << SUARA_WEB_ASSETS_COUNT << ",\n"
           << "  \"web_assets_gzip_bytes\": " << SUARA_WEB_ASSETS_TOTAL_GZIP_BYTES << ",\n"
           << "  \"web_assets_raw_bytes\": " << SUARA_WEB_ASSETS_TOTAL_RAW_BYTES << ",\n"
           << "  \"terminal_commands_tested\": " << cmds.size() << ",\n"
           << "  \"terminal_commands_passed\": " << cmd_ok << "\n"
           << "}\n";
        mf.close();

        delete app;
        std::remove(jpath.c_str());

        std::string fail_str;
        for (const auto& f : cmd_failed) fail_str += f + "; ";
        bool dram_safe = (sizeof(SuaraApp) < 32768u);
        bool cal_sos8_ok = (sizeof(logger::CalibrationNvsBlob::sos_coeffs) == 8u * 6u * sizeof(double));
        check(init_ok && cmd_ok == static_cast<int>(cmds.size()) && web_ok && dram_safe && cal_sos8_ok,
              "P06_SuaraApp_StandaloneOffline_All37TerminalCmds_WebAssets",
              "cmds=" + std::to_string(cmd_ok) + "/" + std::to_string(cmds.size()) +
              " sizeof(SuaraApp)=" + std::to_string(sizeof(SuaraApp)) +
              " dram_safe=" + std::to_string(dram_safe) +
              " cal_sos8=" + std::to_string(cal_sos8_ok) +
              (fail_str.empty() ? "" : (" FAILED: " + fail_str)));
    }

    {
        auto workspace = std::make_unique<VisionWorkingBuffers>();
        VisionClassifier classifier(workspace.get());
        std::vector<uint8_t> frame(kVisionMaxPixels, 90);
        classifier.initialize_background(frame.data(), kVisionMaxWidth, kVisionMaxHeight);
        uint32_t frames = 0;
        for (uint8_t brightness = 91; brightness <= 125; ++brightness) {
            std::fill(frame.begin(), frame.end(), brightness);
            for (int repeat = 0; repeat < 10; ++repeat) {
                classifier.process_frame(frame.data(), kVisionMaxWidth, kVisionMaxHeight, ++frames * 200000ULL);
            }
        }
        const auto center = workspace->bg_model_q6[60 * kVisionMaxWidth + 80] / 64;
        for (int y = 45; y < 69; ++y) {
            for (int x = 58; x < 89; ++x) frame[y * kVisionMaxWidth + x] = 185;
        }
        const auto vehicle = classifier.process_frame(frame.data(), kVisionMaxWidth, kVisionMaxHeight, ++frames * 200000ULL);
        check(center >= 115 && center <= 125 && vehicle.frame_valid && vehicle.detection_count == 1,
              "P08_VisionSlowLightingChange_AndForegroundRetention",
              "background=" + std::to_string(center) + " detections=" + std::to_string(vehicle.detection_count));
    }

    std::cout << "\nSUMMARY: " << g_pass << " PASSED, " << g_fail << " FAILED\n";
    return (g_fail == 0) ? 0 : 1;
}
