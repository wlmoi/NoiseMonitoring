/*
 * ============================================================================
 * SONOMETRI V1 — Standalone Acoustic Noise Logger (ESP32-S3 WROOM N16R8 CAM)
 * ============================================================================
 * Derived from verified baseline ESP32/arduino/SUARA_ESP32S3_V7 (read-only).
 * Target:
 *   - 48 kHz I2S0 INMP441 -> 125 ms blocks (6,000 samples) -> 10 s regular
 *     records (80 blocks = 480,000 samples).
 *   - 62-day local LittleFS ring (SNM1 v1 14 B payload, CRC32 read-back verify,
 *     NO auto-format) + optional async deduplicated microSD FAT32 mirror.
 *   - Preserves OV5640 camera, Aux I2C OLED (SH1106/SSD1306), optional GNSS,
 *     and standalone local Wi-Fi SoftAP/STA Web UI (ZERO server dependency).
 *   - Build flags:
 *       -DSONOMETRI_ENABLE_SDMMC=0 : Baseline V7 wiring (SCK=GPIO40, no SD)
 *       -DSONOMETRI_ENABLE_SDMMC=1 : PROVISIONAL SDMMC wiring (SCK=GPIO42,
 *                                    SD_CLK=39, SD_CMD=38, SD_D0=40)
 * ============================================================================
 */

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <esp_camera.h>
#include <esp_timer.h>
#include <driver/gpio.h>
#include <driver/i2s_std.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <time.h>

#include "sonometri_pins.h"
#include "sonometri_types.h"
#include "sonometri_codec.h"
#include "sonometri_dsp.h"
#include "sonometri_storage.h"
#include "sonometri_oled.h"
#include "sonometri_web_ui.h"
#include "sonometri_battery.h"

static constexpr const char* kNodeId     = "SONOMETRI-ESP32S3-01";
static constexpr const char* kApSsid     = "SONOMETRI-ESP32S3";
static constexpr const char* kApPass     = "sonometri1234";
static constexpr const char* kStaSsid    = ""; // Optional local Wi-Fi (never required)
static constexpr const char* kStaPass    = "";
static constexpr bool        kUseSsd1306 = false; // Default 1.3" SH1106

static constexpr size_t kI2sStereoFramesPerRead = 480u;  // 10 ms @ 48 kHz
static constexpr size_t kRecordQueueDepth       = 32u;   // 320 s RAM buffer decoupling audio from flash/SD

static i2s_chan_handle_t                   g_i2s_rx        = nullptr;
static sonometri_dsp::AcousticEngine10s    g_dsp;
static sonometri_storage::StorageManager62d g_storage;
static sonometri_oled::Oled128x64          g_oled;
static sonometri_battery::BatteryEstimator g_battery;
static WebServer                           g_server(80);
static QueueHandle_t                       g_rec_queue     = nullptr;
static SemaphoreHandle_t                   g_dsp_mtx       = nullptr;
static SemaphoreHandle_t                   g_sto_mtx       = nullptr;

static bool          g_i2s_ready           = false;
static bool          g_cam_ready           = false;
static bool          g_oled_ready          = false;
static volatile bool g_stop_requested      = false;
static volatile bool g_flush_requested     = false;
static volatile bool g_stopped_cleanly     = false;
static uint8_t       g_active_i2s_channel  = 0u; // 0 = Left (L/R tied to GND per INMP441), 1 = Right
static uint32_t      g_last_oled_ms        = 0u;
static uint32_t      g_last_bat_ms         = 0u;

struct QueuedRecordMsg {
    sonometri::RegularRecord10s rec;
    uint32_t mono_s;
    uint32_t utc_s;
    bool     utc_valid;
};

static bool getValidatedUtcEpoch(uint32_t& out_utc_s) {
    const time_t now_t = time(nullptr);
    if (now_t >= static_cast<time_t>(sonometri::kMinValidUtcEpochS)) {
        out_utc_s = static_cast<uint32_t>(now_t);
        return true;
    }
    out_utc_s = 0u;
    return false;
}

static bool initI2sMicrophone() {
    // Enable weak pull-down on I2S SD pin alongside hardware 100 kOhm pull-down
    gpio_set_pull_mode(static_cast<gpio_num_t>(sonometri_pins::kI2sSdPin), GPIO_PULLDOWN_ONLY);

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num  = 8;
    chan_cfg.dma_frame_num = kI2sStereoFramesPerRead;
    if (i2s_new_channel(&chan_cfg, nullptr, &g_i2s_rx) != ESP_OK) {
        return false;
    }

    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(sonometri::kSampleRateHz),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = static_cast<gpio_num_t>(sonometri_pins::kI2sSckPin),
            .ws   = static_cast<gpio_num_t>(sonometri_pins::kI2sWsPin),
            .dout = I2S_GPIO_UNUSED,
            .din  = static_cast<gpio_num_t>(sonometri_pins::kI2sSdPin),
            .invert_flags = {.mclk_inv = false, .bclk_inv = false, .ws_inv = false},
        },
    };
    if (i2s_channel_init_std_mode(g_i2s_rx, &std_cfg) != ESP_OK) {
        i2s_del_channel(g_i2s_rx);
        g_i2s_rx = nullptr;
        return false;
    }
    if (i2s_channel_enable(g_i2s_rx) != ESP_OK) {
        i2s_del_channel(g_i2s_rx);
        g_i2s_rx = nullptr;
        return false;
    }
    return true;
}

static bool initCameraOv5640() {
#if SONOMETRI_ENABLE_CAMERA
    camera_config_t c{};
    c.ledc_channel = LEDC_CHANNEL_0;
    c.ledc_timer   = LEDC_TIMER_0;
    c.pin_d0       = sonometri_pins::kCamD0Pin;
    c.pin_d1       = sonometri_pins::kCamD1Pin;
    c.pin_d2       = sonometri_pins::kCamD2Pin;
    c.pin_d3       = sonometri_pins::kCamD3Pin;
    c.pin_d4       = sonometri_pins::kCamD4Pin;
    c.pin_d5       = sonometri_pins::kCamD5Pin;
    c.pin_d6       = sonometri_pins::kCamD6Pin;
    c.pin_d7       = sonometri_pins::kCamD7Pin;
    c.pin_xclk     = sonometri_pins::kCamXclkPin;
    c.pin_pclk     = sonometri_pins::kCamPclkPin;
    c.pin_vsync    = sonometri_pins::kCamVsyncPin;
    c.pin_href     = sonometri_pins::kCamHrefPin;
    c.pin_sccb_sda = sonometri_pins::kCamSdaPin;
    c.pin_sccb_scl = sonometri_pins::kCamSclPin;
    c.pin_pwdn     = sonometri_pins::kCamPwdnPin;
    c.pin_reset    = sonometri_pins::kCamResetPin;
    c.xclk_freq_hz = 20000000;
    c.pixel_format = PIXFORMAT_JPEG;
    c.frame_size   = FRAMESIZE_QVGA;
    c.jpeg_quality = 14;
    c.fb_count     = psramFound() ? 2 : 1;
    c.fb_location  = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
    c.grab_mode    = CAMERA_GRAB_LATEST;
    return esp_camera_init(&c) == ESP_OK;
#else
    return false;
#endif
}

// Core 0 Real-Time Audio Acquisition & DSP Task (ZERO heap alloc, ZERO flash/SD I/O)
static void audioAcqDspTask(void* /*arg*/) {
    static int32_t stereo_dma[kI2sStereoFramesPerRead * 2u];
    static int32_t mono_buf[kI2sStereoFramesPerRead];

    uint64_t prev_read_us = static_cast<uint64_t>(esp_timer_get_time());
    bool channel_locked = false;

    for (;;) {
        if (g_stop_requested) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        if (!g_i2s_ready || !g_i2s_rx) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        // FLOW[ACQ-001]: Sampling suara I2S 48 kHz dari mikrofon dan pilih saluran aktif
        size_t bytes_read = 0u;
        const esp_err_t err = i2s_channel_read(g_i2s_rx,
                                               stereo_dma,
                                               sizeof(stereo_dma),
                                               &bytes_read,
                                               pdMS_TO_TICKS(50));
        const uint64_t now_us = static_cast<uint64_t>(esp_timer_get_time());
        const uint64_t delta_us = now_us - prev_read_us;
        prev_read_us = now_us;

        // FLOW[ACQ-003]: Tandai data suara terpotong atau terlambat
        const size_t stereo_frames = bytes_read / (2u * sizeof(int32_t));
        const bool gap_detected = (err != ESP_OK) || (stereo_frames != kI2sStereoFramesPerRead) || (delta_us > 25000ULL);
        if (gap_detected) {
            if (xSemaphoreTake(g_dsp_mtx, pdMS_TO_TICKS(5)) == pdTRUE) {
                g_dsp.markGapOverrun();
                xSemaphoreGive(g_dsp_mtx);
            }
            if (stereo_frames == 0u) continue;
        }

        if (!channel_locked) {
            uint32_t nz_l = 0u, nz_r = 0u;
            for (size_t i = 0u; i < stereo_frames; ++i) {
                const int32_t l24 = stereo_dma[i * 2u] >> 8;
                const int32_t r24 = stereo_dma[i * 2u + 1u] >> 8;
                if (l24 != 0 && l24 != -1) ++nz_l;
                if (r24 != 0 && r24 != -1) ++nz_r;
            }
            if (nz_l > 0u || nz_r > 0u) {
                g_active_i2s_channel = (nz_r > nz_l) ? 1u : 0u;
                channel_locked = true;
            }
        }
        for (size_t i = 0u; i < stereo_frames; ++i) {
            mono_buf[i] = stereo_dma[i * 2u + g_active_i2s_channel];
        }

        uint32_t utc_s = 0u;
        const bool utc_ok = getValidatedUtcEpoch(utc_s);
        const uint32_t mono_ms = static_cast<uint32_t>(now_us / 1000ULL);

        sonometri::RegularRecord10s rec10s{};
        bool emitted = false;
        if (xSemaphoreTake(g_dsp_mtx, pdMS_TO_TICKS(10)) == pdTRUE) {
            emitted = g_dsp.processSamples(mono_buf, stereo_frames, mono_ms, utc_s, utc_ok, rec10s);
            xSemaphoreGive(g_dsp_mtx);
        }

        if (emitted) {
            // FLOW[STO-001]: Kirim data kebisingan 10 detik ke buffer tunggu penyimpanan
            QueuedRecordMsg msg{rec10s, mono_ms / 1000u, utc_s, utc_ok};
            if (xQueueSend(g_rec_queue, &msg, 0) != pdTRUE) {
                // FLOW[ERR-001]: Tandai buffer tunggu penuh tanpa menghentikan proses sampling suara
                if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(5)) == pdTRUE) {
                    g_storage.markQueueOverflow();
                    xSemaphoreGive(g_sto_mtx);
                }
            }
        }
    }
}

// Core 1 Persistent Storage & Async MicroSD Mirror Task
static void storageWriterTask(void* /*arg*/) {
    QueuedRecordMsg msg{};
    for (;;) {
        if (xQueueReceive(g_rec_queue, &msg, pdMS_TO_TICKS(250)) == pdTRUE) {
            uint8_t cflags = 0u;
            if (g_cam_ready) cflags |= sonometri::kChunkFlagCameraActive;
            if (WiFi.getMode() != WIFI_OFF) cflags |= sonometri::kChunkFlagWifiActive;
#if SONOMETRI_ENABLE_SDMMC
            cflags |= sonometri::kChunkFlagSdActive;
#endif
            if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(200)) == pdTRUE) {
                g_storage.appendRecord10s(msg.rec, msg.mono_s, msg.utc_s, msg.utc_valid, cflags);
                xSemaphoreGive(g_sto_mtx);
            }
        }

        if (g_flush_requested) {
            g_flush_requested = false;
            // Drain any remaining finalized 10 s records in RAM queue before partial flush
            while (xQueueReceive(g_rec_queue, &msg, 0) == pdTRUE) {
                if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(200)) == pdTRUE) {
                    g_storage.appendRecord10s(msg.rec, msg.mono_s, msg.utc_s, msg.utc_valid, 0u);
                    xSemaphoreGive(g_sto_mtx);
                }
            }
            // FLOW[UI-003]: Simpan sisa data terakhir dengan aman sebelum berhenti
            sonometri::RegularRecord10s partial_rec{};
            bool has_partial = false;
            if (xSemaphoreTake(g_dsp_mtx, pdMS_TO_TICKS(100)) == pdTRUE) {
                has_partial = g_dsp.flushPartialInterval10s(partial_rec);
                xSemaphoreGive(g_dsp_mtx);
            }
            if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(500)) == pdTRUE) {
                if (has_partial) {
                    uint32_t utc_s = 0u;
                    const bool utc_ok = getValidatedUtcEpoch(utc_s);
                    g_storage.appendRecord10s(partial_rec, millis() / 1000u, utc_s, utc_ok,
                                              sonometri::kChunkFlagPartialFlush);
                }
                g_storage.flushActiveChunk(true);
                g_storage.serviceSdMirror(millis());
                xSemaphoreGive(g_sto_mtx);
            }
            g_battery.saveToNvs();
            if (g_stop_requested) {
                g_stopped_cleanly = true;
                Serial.println("[SONOMETRI] Safe stop complete (all partial buffers flushed)");
            }
        }

        if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(100)) == pdTRUE) {
            g_storage.serviceSdMirror(millis());
            xSemaphoreGive(g_sto_mtx);
        }
    }
}

static void setupHttpEndpoints() {
    g_server.on("/", HTTP_GET, []() {
        g_server.send_P(200, "text/html; charset=utf-8", sonometri_web::kDashboardHtml);
    });

    g_server.on("/api/status", HTTP_GET, []() {
        sonometri_dsp::LiveDisplaySnapshot snap{};
        sonometri_storage::StorageStats sto{};
        uint8_t mic_prof = 0u;
        if (xSemaphoreTake(g_dsp_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
            snap = g_dsp.liveSnapshot();
            xSemaphoreGive(g_dsp_mtx);
        }
        if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
            sto      = g_storage.stats();
            mic_prof = g_storage.config().mic_profile_id;
            xSemaphoreGive(g_sto_mtx);
        }
        char dom_json[16];
        if (snap.last_dom_hz_10s == sonometri::kSentinelUnknownDomHz) {
            snprintf(dom_json, sizeof(dom_json), "\"UNKNOWN\"");
        } else {
            snprintf(dom_json, sizeof(dom_json), "%u", static_cast<unsigned>(snap.last_dom_hz_10s));
        }

        const sonometri_battery::BatterySnapshot bat = g_battery.snapshot();

        char json[896];
        snprintf(json, sizeof(json),
                 "{\"node_id\":\"%s\",\"boot_session_id\":%lu,\"next_record_id\":%llu,"
                 "\"laeq_125ms_dba\":%.2f,\"lzeq_125ms_dbz\":%.2f,\"laf_dba\":%.2f,"
                 "\"last_laeq_10s_dba\":%.2f,\"last_lzeq_10s_dbz\":%.2f,\"last_dom_hz_10s\":%s,"
                 "\"clipping_now\":%s,\"mic_profile\":\"%s\",\"cal_offset_db\":%.2f,"
                 "\"storage_health\":\"%s\",\"lfs_mounted\":%s,\"sd_enabled_build\":%s,"
                 "\"sd_mounted\":%s,\"sd_pending_chunks\":%lu,\"total_chunks_saved\":%lu,"
                 "\"buffered_in_ram\":%lu,\"camera_ready\":%s,\"i2s_sck_pin\":%d,"
                 "\"battery_pct_est\":%.1f,\"battery_hours_left\":%.1f,\"battery_used_wh\":%.3f,"
                 "\"battery_usable_wh\":%.1f,\"battery_power_w\":%.2f,\"battery_source\":\"%s\"}",
                 kNodeId,
                 static_cast<unsigned long>(sto.boot_session_id),
                 static_cast<unsigned long long>(sto.next_record_id),
                 snap.laeq_125ms_dba, snap.lzeq_125ms_dbz, snap.laf_dba,
                 snap.last_laeq_10s_dba, snap.last_lzeq_10s_dbz, dom_json,
                 snap.clipping_now ? "true" : "false",
                 sonometri::micProfileName(mic_prof),
                 snap.cal_offset_db,
                 sonometri::storageHealthName(sto.health),
                 sto.lfs_mounted ? "true" : "false",
                 sto.sd_enabled_build ? "true" : "false",
                 sto.sd_mounted ? "true" : "false",
                 static_cast<unsigned long>(sto.sd_pending_chunks),
                 static_cast<unsigned long>(sto.total_chunks_saved),
                 static_cast<unsigned long>(sto.buffered_in_ram),
                 g_cam_ready ? "true" : "false",
                 sonometri_pins::kI2sSckPin,
                 bat.pct_est, bat.hours_left, bat.used_wh,
                 bat.usable_wh, bat.current_power_w, bat.source);
        g_server.send(200, "application/json", json);
    });

    g_server.on("/api/battery/reset", HTTP_POST, []() {
        float wh = -1.0f;
        if (g_server.hasArg("wh")) {
            wh = g_server.arg("wh").toFloat();
        }
        g_battery.resetFull(wh);
        g_server.send(200, "text/plain", "OK: estimasi baterai direset ke 100% dan disimpan di NVS");
    });

    g_server.on("/api/battery/host", HTTP_POST, []() {
        if (!g_server.hasArg("pct")) {
            g_server.send(400, "text/plain", "Parameter pct wajib diisi (0..100)");
            return;
        }
        g_battery.setHostReportedPct(g_server.arg("pct").toFloat());
        g_server.send(200, "text/plain", "OK: persentase baterai host diperbarui");
    });

    // FLOW[UI-002]: Kirim laporan CSV ke HP atau laptop lewat halaman web lokal
    g_server.on("/api/export/10s.csv", HTTP_GET, []() {
        g_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        g_server.send(200, "text/csv; charset=utf-8", "");
        WiFiClient client = g_server.client();
        if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(500)) == pdTRUE) {
            g_storage.streamCsv10s(client, 5000u);
            xSemaphoreGive(g_sto_mtx);
        }
        client.stop();
    });

    g_server.on("/api/trace/125ms.csv", HTTP_GET, []() {
        static sonometri::TraceBlock125ms buf[sonometri_dsp::kTraceRingCapacity];
        size_t n = 0u;
        if (xSemaphoreTake(g_dsp_mtx, pdMS_TO_TICKS(100)) == pdTRUE) {
            n = g_dsp.copyRecentTrace(buf, sonometri_dsp::kTraceRingCapacity);
            xSemaphoreGive(g_dsp_mtx);
        }
        g_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        g_server.send(200, "text/csv; charset=utf-8", "");
        WiFiClient client = g_server.client();
        client.println("boot_session_id,block_index,mono_start_ms,sample_count,energy_a_pa2_sum,energy_z_pa2_sum,laeq_125ms_dba,lzeq_125ms_dbz,laf_125ms_dba,dom_block_hz,flags_hex");
        char row[192];
        for (size_t i = 0u; i < n; ++i) {
            char dom_s[16] = "UNKNOWN";
            if (buf[i].dom_block_hz != sonometri::kSentinelUnknownDomHz) {
                snprintf(dom_s, sizeof(dom_s), "%u", static_cast<unsigned>(buf[i].dom_block_hz));
            }
            snprintf(row, sizeof(row), "%lu,%lu,%lu,%lu,%.6e,%.6e,%.2f,%.2f,%.2f,%s,0x%02X",
                     static_cast<unsigned long>(buf[i].boot_session_id),
                     static_cast<unsigned long>(buf[i].block_index),
                     static_cast<unsigned long>(buf[i].mono_start_ms),
                     static_cast<unsigned long>(buf[i].sample_count),
                     buf[i].energy_a_pa2_sum, buf[i].energy_z_pa2_sum,
                     buf[i].laeq_125ms_dba, buf[i].lzeq_125ms_dbz, buf[i].laf_125ms_dba,
                     dom_s, static_cast<unsigned>(buf[i].flags));
            client.println(row);
        }
        client.stop();
    });

    g_server.on("/api/flush", HTTP_POST, []() {
        g_flush_requested = true;
        g_server.send(200, "text/plain", "OK: partial interval & RAM chunk flush dijadwalkan");
    });

    g_server.on("/api/config", HTTP_POST, []() {
        uint8_t mic_prof = g_storage.config().mic_profile_id;
        float cal_off = static_cast<float>(g_storage.config().cal_offset_cdb) * 0.01f;
        if (g_server.hasArg("mic")) {
            const int v = g_server.arg("mic").toInt();
            if (v >= 0 && v <= 2) mic_prof = static_cast<uint8_t>(v);
        }
        if (g_server.hasArg("cal_offset")) {
            cal_off = g_server.arg("cal_offset").toFloat();
            if (cal_off < -30.0f) cal_off = -30.0f;
            if (cal_off >  30.0f) cal_off =  30.0f;
        }
        const int16_t off_cdb = sonometri_codec::dbToCentiDb(cal_off, true);
        if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(100)) == pdTRUE) {
            g_storage.saveCalibrationAndMicProfile(
                mic_prof,
                static_cast<uint8_t>(sonometri::CalProfile::kUserOffset),
                off_cdb);
            xSemaphoreGive(g_sto_mtx);
        }
        if (xSemaphoreTake(g_dsp_mtx, pdMS_TO_TICKS(100)) == pdTRUE) {
            g_dsp.setCalibrationOffsetDb(cal_off, true);
            xSemaphoreGive(g_dsp_mtx);
        }
        g_server.send(200, "text/plain", "OK: profil mikrofon & kalibrasi tersimpan di NVS");
    });

    g_server.on("/api/camera.jpg", HTTP_GET, []() {
#if SONOMETRI_ENABLE_CAMERA
        if (!g_cam_ready) {
            g_server.send(503, "text/plain", "Kamera OV5640 tidak siap");
            return;
        }
        camera_fb_t* fb = esp_camera_fb_get();
        if (!fb) {
            g_server.send(500, "text/plain", "Gagal capture frame");
            return;
        }
        g_server.sendHeader("Cache-Control", "no-store");
        g_server.send_P(200, "image/jpeg", reinterpret_cast<const char*>(fb->buf), fb->len);
        esp_camera_fb_return(fb);
#else
        g_server.send(404, "text/plain", "Kamera dinonaktifkan pada build ini");
#endif
    });

    g_server.begin();
}

void setup() {
    // FLOW[BOOT-001]: Nyalakan perangkat dan periksa jalur pin
    Serial.begin(115200);
    delay(200);
    static_assert(sonometri_pins::verifyNoPinConflicts(), "Pin conflict detected at compile time");

    g_dsp_mtx   = xSemaphoreCreateMutex();
    g_sto_mtx   = xSemaphoreCreateMutex();
    g_rec_queue = xQueueCreate(kRecordQueueDepth, sizeof(QueuedRecordMsg));

    // FLOW[BOOT-002]: Muat pengaturan mikrofon dan nomor urut dari memori tetap
    g_storage.loadConfigFromNvs(kNodeId);
    g_battery.begin();
    g_dsp.initBuffers();
    g_dsp.reset(g_storage.config().boot_session_id);
    g_dsp.setCalibrationOffsetDb(static_cast<float>(g_storage.config().cal_offset_cdb) * 0.01f,
                                 g_storage.config().cal_profile_id != 0u);

    // Mount LittleFS without auto-format; optionally try SDMMC without auto-format
    g_storage.mountLittleFsNoFormat();
    g_storage.tryMountSdCardNoFormat();

#if SONOMETRI_ENABLE_OLED
    Wire.begin(sonometri_pins::kAuxI2cSdaPin, sonometri_pins::kAuxI2cSclPin, 400000);
    g_oled_ready = g_oled.begin(kUseSsd1306);
#endif

    // FLOW[BOOT-004]: Aktifkan mikrofon 48 kHz, kamera, dan Wi-Fi lokal
    g_i2s_ready = initI2sMicrophone();
    g_cam_ready = initCameraOv5640();

    // Always start local SoftAP so phone/laptop can configure & export without internet or server
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(kApSsid, kApPass);
    if (kStaSsid[0] != '\0') {
        WiFi.begin(kStaSsid, kStaPass);
        configTime(0, 0, "pool.ntp.org", "time.google.com");
    }

    setupHttpEndpoints();

    const sonometri_battery::BatterySnapshot bat0 = g_battery.snapshot();
    Serial.printf("[SONOMETRI] Boot OK | Node=%s | Session=%lu | I2S(SCK=%d,WS=%d,SD=%d) | OLED=%s | CAM=%s | LFS=%s | AP=%s | BatEst=%.1f%% (%.1fWh)\n",
                  kNodeId,
                  static_cast<unsigned long>(g_storage.config().boot_session_id),
                  sonometri_pins::kI2sSckPin, sonometri_pins::kI2sWsPin, sonometri_pins::kI2sSdPin,
                  g_oled_ready ? "OK" : "OFF",
                  g_cam_ready ? "OK" : "OFF",
                  g_storage.stats().lfs_mounted ? "OK" : "FAIL",
                  WiFi.softAPIP().toString().c_str(),
                  bat0.pct_est, bat0.usable_wh);

    xTaskCreatePinnedToCore(audioAcqDspTask,   "snm_audio_dsp", 8192, nullptr, 5, nullptr, 0);
    xTaskCreatePinnedToCore(storageWriterTask, "snm_storage",   8192, nullptr, 2, nullptr, 1);
}

void loop() {
    g_server.handleClient();

    if (Serial.available()) {
        String cmd = Serial.readStringUntil('\n');
        cmd.trim();
        if (cmd.equalsIgnoreCase("FLUSH") || cmd.equalsIgnoreCase("STOP")) {
            g_flush_requested = true;
            if (cmd.equalsIgnoreCase("STOP")) g_stop_requested = true;
            Serial.println("[SONOMETRI] Safe flush requested");
        } else if (cmd.equalsIgnoreCase("BATRESET")) {
            g_battery.resetFull();
            Serial.println("[SONOMETRI] Battery estimator reset to 100%");
        }
    }

    const uint32_t now_ms = millis();
    if (now_ms - g_last_bat_ms >= 1000u) {
        g_last_bat_ms = now_ms;
        const bool wifi_on = (WiFi.getMode() != WIFI_OFF);
        const bool sd_on   = g_storage.stats().sd_mounted;
        g_battery.update(now_ms, wifi_on, g_cam_ready, g_oled_ready, sd_on);
    }
    if (g_oled_ready && (now_ms - g_last_oled_ms >= 250u)) {
        g_last_oled_ms = now_ms;
        sonometri_dsp::LiveDisplaySnapshot snap{};
        sonometri_storage::StorageStats sto{};
        uint8_t mic_prof = 0u;
        if (xSemaphoreTake(g_dsp_mtx, pdMS_TO_TICKS(10)) == pdTRUE) {
            snap = g_dsp.liveSnapshot();
            xSemaphoreGive(g_dsp_mtx);
        }
        if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(10)) == pdTRUE) {
            sto      = g_storage.stats();
            mic_prof = g_storage.config().mic_profile_id;
            xSemaphoreGive(g_sto_mtx);
        }
        const String ip = (WiFi.status() == WL_CONNECTED)
                              ? WiFi.localIP().toString()
                              : WiFi.softAPIP().toString();
        g_oled.renderStatus(snap, sto, mic_prof, ip.c_str());
    }
    delay(5);
}
