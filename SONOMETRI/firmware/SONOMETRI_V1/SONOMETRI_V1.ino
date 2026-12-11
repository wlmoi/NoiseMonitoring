/*
 * ============================================================================
 * SONOMETRI V1 — Standalone Acoustic Noise Logger (ESP32-S3 WROOM N16R8 CAM)
 * ============================================================================
 * Derived from verified baseline ESP32/arduino/SUARA_ESP32S3_V7 (read-only).
 * Target:
 *   - 48 kHz I2S0 INMP441 -> 125 ms blocks (6,000 samples) -> 10 s regular
 *     records (80 blocks = 480,000 samples).
 *   - 62-day local LittleFS ring (SNM1 v1 14 B payload, CRC32 read-back verify,
 *     NO auto-format) + flash read-back API + cloud backfill to
 *     https://sonometri.vercel.app/api/ingest.
 *   - Preserves Aux I2C OLED (SH1106 2-page Hero + 22-band Octave/Wave),
 *     optional OV5640/microSD (compile flags), and standalone Wi-Fi AP+STA
 *     Local Web UI with Login Gate (TA22 / password).
 *   - Build flags:
 *       -DSONOMETRI_ENABLE_SDMMC=0 : Baseline V7 wiring (SCK=GPIO40, no SD)
 *       -DSONOMETRI_ENABLE_SDMMC=1 : PROVISIONAL SDMMC wiring (SCK=GPIO42,
 *                                    SD_CLK=39, SD_CMD=38, SD_D0=40)
 * ============================================================================
 */

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <Preferences.h>
#include <Wire.h>
#include <esp_timer.h>
#include <esp_random.h>
#include <esp_eap_client.h>
#include <lwip/dns.h>
#include <driver/gpio.h>
#include <driver/i2s_std.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <stdarg.h>
#include <time.h>

#include "sonometri_pins.h"
#if SONOMETRI_ENABLE_CAMERA
#include <esp_camera.h>
#endif
#include "sonometri_types.h"
#include "sonometri_codec.h"
#include "sonometri_dsp.h"
#include "sonometri_storage.h"
#include "sonometri_oled.h"
#include "sonometri_web_ui.h"
#include "sonometri_battery.h"

// ============================================================================
// KONSTANTA KALIBRASI BASELINE (Kosong / 0.0f — Ubah sesuai selisih SLM acuan)
// Rumus: L_akhir (dB) = L_mentah (dB) + kDefaultCalOffsetDb
//        K_cal = K_nom * 10^(kDefaultCalOffsetDb / 20)
// Contoh: jika hasil terbaca +20 dB lebih tinggi dari SLM acuan, isi -20.0f
// Catatan: dapat juga diubah secara live lewat halaman web dan disimpan di NVS
// ============================================================================
static constexpr float kDefaultCalOffsetDb = 0.0f;

// ============================================================================
// Kredensial Login Halaman Web Lokal & Cloud (Setelah Layar Intro)
// ============================================================================
static constexpr const char* kWebAuthUser     = "TA22";
static constexpr const char* kWebAuthPass     = "password";

static constexpr const char* kNodeId          = "SONOMETRI-ESP32S3-01";
static constexpr const char* kCloudDeviceId   = "sonometri-esp32s3-01";
static constexpr const char* kDefaultCloudUrl = "https://sonometri.vercel.app/api/ingest";
static constexpr const char* kApSsid          = "SONOMETRI-ESP32S3";
static constexpr const char* kApPass          = "sonometri1234";
static constexpr bool        kUseSsd1306      = false; // Default 1.3" SH1106

static constexpr size_t kI2sStereoFramesPerRead = 480u;  // 10 ms @ 48 kHz
static constexpr size_t kRecordQueueDepth       = 32u;   // 320 s RAM buffer decoupling audio from flash/SD

static i2s_chan_handle_t                    g_i2s_rx        = nullptr;
static sonometri_dsp::AcousticEngine10s     g_dsp;
static sonometri_storage::StorageManager62d g_storage;
static sonometri_oled::Oled128x64           g_oled;
static sonometri_battery::BatteryEstimator  g_battery;
static WebServer                            g_server(80);
static QueueHandle_t                        g_rec_queue     = nullptr;
static SemaphoreHandle_t                    g_dsp_mtx       = nullptr;
static SemaphoreHandle_t                    g_sto_mtx       = nullptr;

static bool          g_i2s_ready            = false;
static bool          g_cam_ready            = false;
static bool          g_oled_ready           = false;
static volatile bool g_stop_requested       = false;
static volatile bool g_flush_requested      = false;
static volatile bool g_stopped_cleanly      = false;
static volatile bool g_flash_sync_requested = false;
static volatile bool g_cloud_push_now       = false;
static uint8_t       g_active_i2s_channel   = 0u; // 0 = Left (L/R tied to GND per INMP441), 1 = Right
static uint32_t      g_last_oled_ms         = 0u;
static uint32_t      g_last_oled_retry_ms   = 0u;
static bool          g_prev_oled_page       = false;
static uint32_t      g_last_bat_ms          = 0u;
static uint32_t      g_last_live_log_ms     = 0u;
static uint32_t      g_last_wifi_check_ms   = 0u;
static bool          g_ntp_started          = false;
static char          g_web_session_token[33] = {};
static bool          g_web_session_active    = false;

// Cloud & Wi-Fi STA state (shared NVS namespace "suara_net" so saved Wi-Fi connects immediately!)
static String   g_cloud_url       = kDefaultCloudUrl;
static String   g_cloud_key       = "";
static bool     g_cloud_off       = false;
static uint32_t g_cloud_tx_ok     = 0u;
static uint32_t g_cloud_tx_err    = 0u;
static int      g_cloud_last_code = 0;

struct WifiApSample {
    char    bssid[18];
    char    ssid[33];
    int8_t  rssi;
    uint8_t ch;
};
static constexpr size_t kMaxWifiAps = 8u;
static WifiApSample g_wifi_aps[kMaxWifiAps]{};
static size_t       g_wifi_ap_count = 0u;

// Dual-Serial logging helper: prints to BOTH USB-CDC (Serial) and UART0 CH343 (Serial0 / COM11)
static void logPrintf(const char* fmt, ...) {
    char buf[384];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    Serial.print(buf);
    Serial0.print(buf);
}

static void generateWebSessionToken() {
    const uint32_t r0 = esp_random();
    const uint32_t r1 = esp_random();
    const uint32_t r2 = esp_random();
    const uint32_t r3 = esp_random();
    snprintf(g_web_session_token, sizeof(g_web_session_token),
             "%08lx%08lx%08lx%08lx",
             static_cast<unsigned long>(r0), static_cast<unsigned long>(r1),
             static_cast<unsigned long>(r2), static_cast<unsigned long>(r3));
    g_web_session_active = true;
}

static bool isWebAuthorized() {
    if (!g_web_session_active || g_web_session_token[0] == '\0') return false;
    String tok = g_server.header("X-Auth-Token");
    if (tok.length() == 0 && g_server.hasArg("token")) {
        tok = g_server.arg("token");
    }
    return tok.equals(g_web_session_token);
}

static bool requireWebAuth() {
    if (isWebAuthorized()) return true;
    g_server.send(401, "application/json", "{\"ok\":false,\"error\":\"Unauthorized: silakan login terlebih dahulu\"}");
    return false;
}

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

static void ensureDnsServers() {
    if (WiFi.dnsIP(0) == IPAddress(0, 0, 0, 0)) {
        ip_addr_t d0{}, d1{};
        IP_ADDR4(&d0, 1, 1, 1, 1);
        IP_ADDR4(&d1, 8, 8, 8, 8);
        dns_setserver(0, &d0);
        dns_setserver(1, &d1);
        logPrintf("[NET] Fallback DNS set to 1.1.1.1 & 8.8.8.8\n");
    }
}

static void cacheScannedAps(int n) {
    if (n <= 0) return;
    int idx[32];
    const int count = (n > 32) ? 32 : n;
    for (int i = 0; i < count; ++i) idx[i] = i;
    for (int i = 0; i < count; ++i) {
        for (int j = i + 1; j < count; ++j) {
            if (WiFi.RSSI(idx[j]) > WiFi.RSSI(idx[i])) {
                const int tmp = idx[i]; idx[i] = idx[j]; idx[j] = tmp;
            }
        }
    }
    size_t out = 0u;
    for (int i = 0; i < count && out < kMaxWifiAps; ++i) {
        const int k = idx[i];
        String b = WiFi.BSSIDstr(k);
        String s = WiFi.SSID(k);
        if (b.length() < 11) continue;
        s.replace("\"", "");
        s.replace("\\", "");
        strncpy(g_wifi_aps[out].bssid, b.c_str(), sizeof(g_wifi_aps[out].bssid) - 1u);
        g_wifi_aps[out].bssid[sizeof(g_wifi_aps[out].bssid) - 1u] = '\0';
        strncpy(g_wifi_aps[out].ssid, s.c_str(), sizeof(g_wifi_aps[out].ssid) - 1u);
        g_wifi_aps[out].ssid[sizeof(g_wifi_aps[out].ssid) - 1u] = '\0';
        g_wifi_aps[out].rssi = static_cast<int8_t>(WiFi.RSSI(k));
        g_wifi_aps[out].ch   = static_cast<uint8_t>(WiFi.channel(k));
        ++out;
    }
    g_wifi_ap_count = out;
}

static void loadCloudSettingsFromNvs() {
    Preferences prefs;
    if (prefs.begin("suara_net", true)) {
        g_cloud_off = prefs.getBool("cloud_off", false);
        String saved_url = prefs.getString("cloud_url", "");
        g_cloud_key      = prefs.getString("cloud_key", "");
        prefs.end();
        g_cloud_url = (saved_url.length() >= 10) ? saved_url : String(kDefaultCloudUrl);
    } else {
        g_cloud_off = false;
        g_cloud_url = String(kDefaultCloudUrl);
        g_cloud_key = "";
    }
}

static void connectEnterpriseWifi(const String& ssid, const String& user, const String& pass, uint8_t method) {
    WiFi.disconnect(false, false);
    delay(120);
    logPrintf("[NET] Connecting Enterprise EAP '%s' as '%s'...\n", ssid.c_str(), user.c_str());
    if (method == 1u) {
        WiFi.begin(ssid.c_str(), WPA2_AUTH_TTLS, user.c_str(), user.c_str(), pass.c_str(),
                   nullptr, nullptr, nullptr, ESP_EAP_TTLS_PHASE2_PAP);
    } else if (method == 2u) {
        WiFi.begin(ssid.c_str(), WPA2_AUTH_TTLS, user.c_str(), user.c_str(), pass.c_str(),
                   nullptr, nullptr, nullptr, ESP_EAP_TTLS_PHASE2_MSCHAPV2);
    } else {
        WiFi.begin(ssid.c_str(), WPA2_AUTH_PEAP, user.c_str(), user.c_str(), pass.c_str());
    }
}

// Connect STA using saved credentials in NVS "suara_net" while keeping SoftAP active
static void connectBestSavedWifi(bool do_scan) {
    Preferences prefs;
    String psk_ssids[3];
    String psk_passes[3];
    bool eap_en = false;
    String eap_ssid, eap_user, eap_pass;
    uint8_t eap_method = 0u;

    if (prefs.begin("suara_net", true)) {
        psk_ssids[0]  = prefs.getString("ssid", "");
        psk_passes[0] = prefs.getString("pass", "");
        psk_ssids[1]  = prefs.getString("psk2_ssid", "");
        psk_passes[1] = prefs.getString("psk2_pass", "");
        psk_ssids[2]  = prefs.getString("psk3_ssid", "");
        psk_passes[2] = prefs.getString("psk3_pass", "");
        eap_en        = prefs.getBool("eap_en", false);
        eap_ssid      = prefs.getString("eap_ssid", "");
        eap_user      = prefs.getString("eap_user", "");
        eap_pass      = prefs.getString("eap_pass", "");
        eap_method    = prefs.getUChar("eap_method", 0u);
        prefs.end();
    }

    const bool has_psk = (psk_ssids[0].length() > 0 || psk_ssids[1].length() > 0 || psk_ssids[2].length() > 0);
    const bool has_eap = (eap_en && eap_ssid.length() > 0 && eap_user.length() > 0);
    if (!has_psk && !has_eap) {
        logPrintf("[NET] No saved STA Wi-Fi in NVS 'suara_net'. SoftAP '%s' ready at http://%s\n",
                  kApSsid, WiFi.softAPIP().toString().c_str());
        return;
    }

    int n = 0;
    if (do_scan) {
        WiFi.scanDelete();
        n = WiFi.scanNetworks(false, false, false, 200);
        if (n > 0) cacheScannedAps(n);
        logPrintf("[NET] Scanned %d nearby 2.4 GHz APs (WPS cached=%u)\n", n, static_cast<unsigned>(g_wifi_ap_count));
    }

    // 1) Try saved PSK networks visible in scan
    for (int p = 0; p < 3; ++p) {
        if (psk_ssids[p].length() == 0) continue;
        for (int i = 0; i < n; ++i) {
            if (WiFi.SSID(i) == psk_ssids[p]) {
                const int rssi = WiFi.RSSI(i);
                WiFi.scanDelete();
                WiFi.begin(psk_ssids[p].c_str(), psk_passes[p].c_str());
                logPrintf("[NET] Connecting STA Priority #%d '%s' (RSSI=%d dBm)...\n",
                          p + 1, psk_ssids[p].c_str(), rssi);
                return;
            }
        }
    }

    // 2) Try Enterprise EAP if visible
    if (has_eap && n > 0) {
        String target_lo = eap_ssid;
        target_lo.toLowerCase();
        for (int i = 0; i < n; ++i) {
            String slo = WiFi.SSID(i);
            slo.toLowerCase();
            if (slo == target_lo) {
                String exact = WiFi.SSID(i);
                WiFi.scanDelete();
                connectEnterpriseWifi(exact, eap_user, eap_pass, eap_method);
                return;
            }
        }
    }
    WiFi.scanDelete();

    // 3) Fallback direct attempt on Priority #1 PSK (or EAP)
    if (psk_ssids[0].length() > 0) {
        WiFi.begin(psk_ssids[0].c_str(), psk_passes[0].c_str());
        logPrintf("[NET] Direct STA attempt '%s'...\n", psk_ssids[0].c_str());
    } else if (has_eap) {
        connectEnterpriseWifi(eap_ssid, eap_user, eap_pass, eap_method);
    }
}

static bool initI2sMicrophone() {
    // Critical on ESP32-S3: release GPIO40/41 from default JTAG IOMUX function!
    gpio_reset_pin(static_cast<gpio_num_t>(sonometri_pins::kI2sSckPin));
    gpio_reset_pin(static_cast<gpio_num_t>(sonometri_pins::kI2sWsPin));
    gpio_reset_pin(static_cast<gpio_num_t>(sonometri_pins::kI2sSdPin));

    // Enable weak pull-down on I2S SD pin alongside hardware 100 kOhm pull-down
    gpio_set_pull_mode(static_cast<gpio_num_t>(sonometri_pins::kI2sSdPin), GPIO_PULLDOWN_ONLY);

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num  = 8;
    chan_cfg.dma_frame_num = kI2sStereoFramesPerRead;
    chan_cfg.auto_clear    = true;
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
    std_cfg.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;
    std_cfg.slot_cfg.slot_mask      = I2S_STD_SLOT_BOTH;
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
            g_cloud_push_now = true; // Trigger immediate 10 s push to https://sonometri.vercel.app
        }
        taskYIELD();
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
            bool flushed_ok = false;
            if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(500)) == pdTRUE) {
                if (has_partial) {
                    uint32_t utc_s = 0u;
                    const bool utc_ok = getValidatedUtcEpoch(utc_s);
                    g_storage.appendRecord10s(partial_rec, millis() / 1000u, utc_s, utc_ok,
                                              sonometri::kChunkFlagPartialFlush);
                }
                flushed_ok = g_storage.flushActiveChunk(true);
                g_storage.serviceSdMirror(millis());
                xSemaphoreGive(g_sto_mtx);
            }
            g_battery.saveToNvs();
            logPrintf("[FLASH] Manual flush -> %s (chunks=%lu, ram_buf=%lu)\n",
                      flushed_ok ? "OK" : "FAIL",
                      static_cast<unsigned long>(g_storage.stats().total_chunks_saved),
                      static_cast<unsigned long>(g_storage.stats().buffered_in_ram));
            if (g_stop_requested) {
                g_stopped_cleanly = true;
                logPrintf("[SONOMETRI] Safe stop complete (all partial buffers flushed)\n");
            }
        }

        if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(100)) == pdTRUE) {
            g_storage.serviceSdMirror(millis());
            xSemaphoreGive(g_sto_mtx);
        }
    }
}

// ============================================================================
// Core 1 Cloud Telemetry & Flash Backfill Task -> https://sonometri.vercel.app
// ============================================================================
static bool postJsonToCloud(WiFiClientSecure* tls, HTTPClient& http, bool& http_open, const String& body) {
    if (g_cloud_off || g_cloud_url.length() < 10 || WiFi.status() != WL_CONNECTED) return false;
    ensureDnsServers();

    if (!http_open) {
        http.setReuse(true);
        http.setConnectTimeout(7000);
        http.setTimeout(7000);
        if (g_cloud_url.startsWith("https://")) {
            tls->setInsecure();
            tls->setHandshakeTimeout(10);
            tls->setTimeout(7);
            http_open = http.begin(*tls, g_cloud_url);
        } else {
            http_open = http.begin(g_cloud_url);
        }
        if (!http_open) {
            ++g_cloud_tx_err;
            g_cloud_last_code = -1;
            return false;
        }
    }

    http.addHeader("Content-Type", "application/json");
    if (g_cloud_key.length() > 0) {
        http.addHeader("Authorization", "Bearer " + g_cloud_key);
    }
    const int code = http.POST(body);
    g_cloud_last_code = code;
    if (code >= 200 && code < 300) {
        ++g_cloud_tx_ok;
        return true;
    }
    ++g_cloud_tx_err;
    http.end();
    http_open = false;
    return false;
}

static void pushFlashBackfillBatch(WiFiClientSecure* tls, HTTPClient& http, bool& http_open) {
    static sonometri_storage::FlashRecordView batch[16];
    size_t n = 0u;
    uint64_t synced_id = 0ULL;
    if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(250)) == pdTRUE) {
        synced_id = g_storage.stats().cloud_synced_rec_id;
        n = g_storage.readUnsyncedFlashRecords(synced_id, batch, 16u);
        xSemaphoreGive(g_sto_mtx);
    }
    if (n == 0u) return;

    String body;
    body.reserve(n * 190u + 64u);
    body += "{\"records\":[";
    uint64_t max_id = synced_id;
    for (size_t i = 0u; i < n; ++i) {
        if (i > 0u) body += ',';
        const auto& r = batch[i];
        if (r.record_id > max_id) max_id = r.record_id;
        char iso[36] = "";
        if ((r.flags & sonometri::kFlagUtcValid) != 0u &&
            r.interval_start_s >= static_cast<uint32_t>(sonometri::kMinValidUtcEpochS)) {
            const time_t t = static_cast<time_t>(r.interval_start_s);
            struct tm tm_utc{};
            gmtime_r(&t, &tm_utc);
            snprintf(iso, sizeof(iso), ",\"recorded_at\":\"%04d-%02d-%02dT%02d:%02d:%02dZ\"",
                     tm_utc.tm_year + 1900, tm_utc.tm_mon + 1, tm_utc.tm_mday,
                     tm_utc.tm_hour, tm_utc.tm_min, tm_utc.tm_sec);
        }
        const float dom_f = (r.dom_hz != sonometri::kSentinelUnknownDomHz) ? static_cast<float>(r.dom_hz) : 0.0f;
        char item[240];
        snprintf(item, sizeof(item),
                 "{\"device_id\":\"%s\",\"seq\":%llu,\"laeq_db\":%.2f,\"lzeq_db\":%.2f,"
                 "\"dom_hz\":%.1f,\"source_mode\":\"1_esp32s3\",\"oled_ok\":%s%s}",
                 kCloudDeviceId,
                 static_cast<unsigned long long>(r.record_id),
                 r.laeq_db, r.lzeq_db, dom_f,
                 g_oled_ready ? "true" : "false", iso);
        body += item;
    }
    body += "]}";

    if (postJsonToCloud(tls, http, http_open, body)) {
        if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(200)) == pdTRUE) {
            g_storage.acknowledgeCloudSync(max_id);
            xSemaphoreGive(g_sto_mtx);
        }
        logPrintf("[CLOUD] Flash backfill OK: %u records synced (up to rec_id=%llu)\n",
                  static_cast<unsigned>(n), static_cast<unsigned long long>(max_id));
    } else {
        logPrintf("[CLOUD] Flash backfill FAIL HTTP=%d\n", g_cloud_last_code);
    }
}

static void cloudPushTask(void* /*arg*/) {
    WiFiClientSecure* tls = new WiFiClientSecure();
    HTTPClient http;
    bool http_open = false;
    uint32_t push_cnt = 0u;
    uint32_t last_push_ms = 0u;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        if (g_cloud_off || g_cloud_url.length() < 10 || WiFi.status() != WL_CONNECTED) {
            if (http_open) { http.end(); http_open = false; }
            continue;
        }

        // Handle explicit or startup flash backfill
        if (g_flash_sync_requested || push_cnt == 1u) {
            g_flash_sync_requested = false;
            pushFlashBackfillBatch(tls, http, http_open);
        }

        const uint32_t now_ms = millis();
        const bool initial_due = (push_cnt == 0u && now_ms > 2500u);
        const bool timer_due   = (now_ms - last_push_ms >= 10000u);
        if (!initial_due && !g_cloud_push_now && !timer_due) {
            continue;
        }
        g_cloud_push_now = false;
        last_push_ms = now_ms;

        sonometri_dsp::LiveDisplaySnapshot snap{};
        uint64_t rec_seq = 0ULL;
        if (xSemaphoreTake(g_dsp_mtx, pdMS_TO_TICKS(30)) == pdTRUE) {
            snap = g_dsp.liveSnapshot();
            xSemaphoreGive(g_dsp_mtx);
        }
        if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(30)) == pdTRUE) {
            rec_seq = (g_storage.stats().next_record_id > 0ULL) ? (g_storage.stats().next_record_id - 1ULL) : 0ULL;
            xSemaphoreGive(g_sto_mtx);
        }

        const bool has_10s = (snap.last_laeq_10s_dba > 1.0f);
        const float laeq_send = has_10s ? snap.last_laeq_10s_dba : snap.laeq_125ms_dba;
        const float lzeq_send = has_10s ? snap.last_lzeq_10s_dbz : snap.lzeq_125ms_dbz;
        if (laeq_send <= -90.0f) continue;

        const float dom_send = (snap.live_peak_hz >= 20.0f)
                                   ? snap.live_peak_hz
                                   : ((snap.last_dom_hz_10s != sonometri::kSentinelUnknownDomHz)
                                          ? static_cast<float>(snap.last_dom_hz_10s)
                                          : 0.0f);

        String body;
        body.reserve(2400);
        char hdr[360];
        snprintf(hdr, sizeof(hdr),
                 "{\"device_id\":\"%s\",\"seq\":%llu,"
                 "\"laeq_db\":%.2f,\"lzeq_db\":%.2f,\"laf_max_db\":%.2f,"
                 "\"dom_hz\":%.1f,\"sram_free\":%u,\"psram_free\":%u,"
                 "\"rssi\":%d,\"oled_ok\":%s,\"source_mode\":\"1_esp32s3\"",
                 kCloudDeviceId,
                 static_cast<unsigned long long>(rec_seq),
                 laeq_send, lzeq_send, snap.laf_dba, dom_send,
                 static_cast<unsigned>(ESP.getFreeHeap()),
                 static_cast<unsigned>(ESP.getFreePsram()),
                 WiFi.RSSI(), g_oled_ready ? "true" : "false");
        body += hdr;

        body += ",\"oct31\":[";
        for (size_t i = 0u; i < sonometri_dsp::kNumOctave31; ++i) {
            if (i > 0u) body += ',';
            char nb[12];
            snprintf(nb, sizeof(nb), "%.1f", snap.oct31_db[i]);
            body += nb;
        }
        body += "],\"fft96\":[";
        for (size_t i = 0u; i < sonometri_dsp::kNumFftLogPts; ++i) {
            if (i > 0u) body += ',';
            char nb[12];
            snprintf(nb, sizeof(nb), "%.1f", snap.fft96_db[i]);
            body += nb;
        }
        body += "],\"wave64\":[";
        for (size_t i = 0u; i < sonometri_dsp::kWavePoints; ++i) {
            if (i > 0u) body += ',';
            body += String(static_cast<int>(snap.wave64[i]));
        }
        body += "]";

        if ((push_cnt < 3u || (push_cnt % 6u == 0u)) && g_wifi_ap_count > 0u) {
            body += ",\"wifi_aps\":[";
            for (size_t i = 0u; i < g_wifi_ap_count; ++i) {
                if (i > 0u) body += ',';
                char ab[120];
                snprintf(ab, sizeof(ab), "{\"mac\":\"%s\",\"rssi\":%d,\"ch\":%u,\"ssid\":\"%s\"}",
                         g_wifi_aps[i].bssid, static_cast<int>(g_wifi_aps[i].rssi),
                         static_cast<unsigned>(g_wifi_aps[i].ch), g_wifi_aps[i].ssid);
                body += ab;
            }
            body += "]";
        }
        body += "}";

        ++push_cnt;
        if (postJsonToCloud(tls, http, http_open, body)) {
            if (rec_seq > 0ULL && xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(50)) == pdTRUE) {
                g_storage.acknowledgeCloudSync(rec_seq);
                xSemaphoreGive(g_sto_mtx);
            }
            logPrintf("[CLOUD] POST %d OK -> %s (ok=%lu err=%lu LAeq=%.2f dB Dom=%.1f Hz seq=%llu)\n",
                      g_cloud_last_code, g_cloud_url.c_str(),
                      static_cast<unsigned long>(g_cloud_tx_ok),
                      static_cast<unsigned long>(g_cloud_tx_err),
                      laeq_send, dom_send, static_cast<unsigned long long>(rec_seq));
        } else {
            logPrintf("[CLOUD] POST FAIL code=%d (%s) ok=%lu err=%lu\n",
                      g_cloud_last_code, HTTPClient::errorToString(g_cloud_last_code).c_str(),
                      static_cast<unsigned long>(g_cloud_tx_ok),
                      static_cast<unsigned long>(g_cloud_tx_err));
        }
    }
}

static void setupHttpEndpoints() {
    static const char* kCollectedHeaders[] = {"X-Auth-Token"};
    g_server.collectHeaders(kCollectedHeaders, 1);

    g_server.on("/", HTTP_GET, []() {
        g_server.sendHeader("Cache-Control", "no-store");
        g_server.send_P(200, "text/html; charset=utf-8", sonometri_web::kDashboardHtml);
    });

    g_server.on("/api/login", HTTP_POST, []() {
        const String u = g_server.arg("username");
        const String p = g_server.arg("password");
        if (u.equals(kWebAuthUser) && p.equals(kWebAuthPass)) {
            if (!g_web_session_active || g_web_session_token[0] == '\0') {
                generateWebSessionToken();
            }
            char resp[96];
            snprintf(resp, sizeof(resp), "{\"ok\":true,\"token\":\"%s\"}", g_web_session_token);
            g_server.send(200, "application/json", resp);
            logPrintf("[AUTH] Web login BERHASIL (%s)\n", kWebAuthUser);
        } else {
            g_server.send(401, "application/json", "{\"ok\":false,\"error\":\"Username atau password salah\"}");
            logPrintf("[AUTH] Web login DITOLAK\n");
        }
    });

    g_server.on("/api/auth/check", HTTP_GET, []() {
        if (isWebAuthorized()) {
            g_server.send(200, "application/json", "{\"ok\":true}");
        } else {
            g_server.send(401, "application/json", "{\"ok\":false}");
        }
    });

    g_server.on("/api/logout", HTTP_POST, []() {
        if (isWebAuthorized()) {
            generateWebSessionToken();
        }
        g_server.send(200, "application/json", "{\"ok\":true}");
    });

    g_server.on("/api/status", HTTP_GET, []() {
        if (!requireWebAuth()) return;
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
        const bool sta_ok = (WiFi.status() == WL_CONNECTED);
        String sta_ssid = sta_ok ? WiFi.SSID() : String("");
        sta_ssid.replace("\"", "");
        String sta_ip = sta_ok ? WiFi.localIP().toString() : String("");

        String json;
        json.reserve(1700);
        char hdr[1280];
        snprintf(hdr, sizeof(hdr),
                 "{\"node_id\":\"%s\",\"boot_session_id\":%lu,\"next_record_id\":%llu,"
                 "\"laeq_125ms_dba\":%.2f,\"lzeq_125ms_dbz\":%.2f,\"laf_dba\":%.2f,"
                 "\"last_laeq_10s_dba\":%.2f,\"last_lzeq_10s_dbz\":%.2f,\"last_dom_hz_10s\":%s,"
                 "\"live_peak_hz\":%.1f,"
                 "\"clipping_now\":%s,\"mic_profile\":\"%s\",\"cal_offset_db\":%.2f,"
                 "\"cal_baseline_db\":%.2f,\"i2s_channel\":\"%s\","
                 "\"storage_health\":\"%s\",\"lfs_mounted\":%s,\"lfs_total_bytes\":%lu,\"lfs_used_bytes\":%lu,"
                 "\"sd_enabled_build\":%s,\"sd_mounted\":%s,\"sd_pending_chunks\":%lu,"
                 "\"total_chunks_saved\":%lu,\"buffered_in_ram\":%lu,\"cloud_synced_rec_id\":%llu,"
                 "\"sta_connected\":%s,\"sta_ssid\":\"%s\",\"sta_ip\":\"%s\",\"sta_rssi\":%d,"
                 "\"cloud_url\":\"%s\",\"cloud_tx_ok\":%lu,\"cloud_tx_err\":%lu,\"cloud_last_code\":%d,"
                 "\"camera_ready\":%s,\"i2s_sck_pin\":%d,"
                 "\"battery_pct_est\":%.1f,\"battery_hours_left\":%.1f,\"battery_used_wh\":%.3f,"
                 "\"battery_usable_wh\":%.1f,\"battery_power_w\":%.2f,\"battery_source\":\"%s\",\"oct22_db\":[",
                 kNodeId,
                 static_cast<unsigned long>(sto.boot_session_id),
                 static_cast<unsigned long long>(sto.next_record_id),
                 snap.laeq_125ms_dba, snap.lzeq_125ms_dbz, snap.laf_dba,
                 snap.last_laeq_10s_dba, snap.last_lzeq_10s_dbz, dom_json,
                 snap.live_peak_hz,
                 snap.clipping_now ? "true" : "false",
                 sonometri::micProfileName(mic_prof),
                 snap.cal_offset_db,
                 kDefaultCalOffsetDb,
                 (g_active_i2s_channel == 0u) ? "L" : "R",
                 sonometri::storageHealthName(sto.health),
                 sto.lfs_mounted ? "true" : "false",
                 static_cast<unsigned long>(sto.lfs_total_bytes),
                 static_cast<unsigned long>(sto.lfs_used_bytes),
                 sto.sd_enabled_build ? "true" : "false",
                 sto.sd_mounted ? "true" : "false",
                 static_cast<unsigned long>(sto.sd_pending_chunks),
                 static_cast<unsigned long>(sto.total_chunks_saved),
                 static_cast<unsigned long>(sto.buffered_in_ram),
                 static_cast<unsigned long long>(sto.cloud_synced_rec_id),
                 sta_ok ? "true" : "false",
                 sta_ssid.c_str(),
                 sta_ip.c_str(),
                 sta_ok ? WiFi.RSSI() : 0,
                 g_cloud_url.c_str(),
                 static_cast<unsigned long>(g_cloud_tx_ok),
                 static_cast<unsigned long>(g_cloud_tx_err),
                 g_cloud_last_code,
                 g_cam_ready ? "true" : "false",
                 sonometri_pins::kI2sSckPin,
                 bat.pct_est, bat.hours_left, bat.used_wh,
                 bat.usable_wh, bat.current_power_w, bat.source);
        json += hdr;
        for (size_t i = 0u; i < sonometri_dsp::kNumOctave22; ++i) {
            if (i > 0u) json += ',';
            char nb[12];
            snprintf(nb, sizeof(nb), "%.1f", snap.oct22_db[i]);
            json += nb;
        }
        json += "]}";
        g_server.sendHeader("Cache-Control", "no-store");
        g_server.send(200, "application/json", json);
    });

    // Read recent 10 s records directly from LittleFS flash (+ RAM buffer) as JSON
    g_server.on("/api/flash/recent", HTTP_GET, []() {
        if (!requireWebAuth()) return;
        static sonometri_storage::FlashRecordView rows[25];
        size_t n = 0u;
        sonometri_storage::StorageStats sto{};
        if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(300)) == pdTRUE) {
            sto = g_storage.stats();
            n = g_storage.readRecentRecords(rows, 25u);
            xSemaphoreGive(g_sto_mtx);
        }
        String json;
        json.reserve(n * 170u + 160u);
        char head[160];
        snprintf(head, sizeof(head),
                 "{\"ok\":true,\"lfs_mounted\":%s,\"total_chunks\":%lu,\"ram_buffered\":%lu,\"count\":%u,\"records\":[",
                 sto.lfs_mounted ? "true" : "false",
                 static_cast<unsigned long>(sto.total_chunks_saved),
                 static_cast<unsigned long>(sto.buffered_in_ram),
                 static_cast<unsigned>(n));
        json += head;
        for (size_t i = 0u; i < n; ++i) {
            if (i > 0u) json += ',';
            const auto& r = rows[i];
            char dom_s[16] = "\"UNKNOWN\"";
            if (r.dom_hz != sonometri::kSentinelUnknownDomHz && (r.flags & sonometri::kFlagDomValid) != 0u) {
                snprintf(dom_s, sizeof(dom_s), "%u", static_cast<unsigned>(r.dom_hz));
            }
            char item[220];
            snprintf(item, sizeof(item),
                     "{\"record_id\":%llu,\"session\":%lu,\"source\":\"%s\",\"t_s\":%lu,\"utc\":%s,"
                     "\"samples\":%lu,\"laeq\":%.2f,\"lzeq\":%.2f,\"dom_hz\":%s,\"status\":\"%s\"}",
                     static_cast<unsigned long long>(r.record_id),
                     static_cast<unsigned long>(r.boot_session_id),
                     r.from_flash ? "FLASH" : "RAM",
                     static_cast<unsigned long>(r.interval_start_s),
                     ((r.flags & sonometri::kFlagUtcValid) != 0u) ? "true" : "false",
                     static_cast<unsigned long>(r.sample_count),
                     r.laeq_db, r.lzeq_db, dom_s,
                     sonometri::qualityStatusName(r.flags, r.sample_count));
            json += item;
        }
        json += "]}";
        g_server.sendHeader("Cache-Control", "no-store");
        g_server.send(200, "application/json", json);
    });

    // Trigger immediate backfill of LittleFS flash records to https://sonometri.vercel.app
    g_server.on("/api/flash/sync_cloud", HTTP_POST, []() {
        if (!requireWebAuth()) return;
        g_flash_sync_requested = true;
        g_cloud_push_now = true;
        g_server.send(200, "text/plain", "OK: sinkronisasi data Flash ke https://sonometri.vercel.app dijadwalkan");
    });

    // Explicit user-confirmed LittleFS format/mount (NEVER called automatically on boot)
    g_server.on("/api/lfs/format", HTTP_POST, []() {
        if (!requireWebAuth()) return;
        bool ok = false;
        if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(1000)) == pdTRUE) {
            ok = g_storage.formatAndMountLittleFsExplicit();
            xSemaphoreGive(g_sto_mtx);
        }
        g_server.send(ok ? 200 : 500, "text/plain",
                      ok ? "OK: LittleFS Flash berhasil diinisialisasi dan siap menyimpan data 62 hari"
                         : "GAGAL menginisialisasi partisi LittleFS");
    });

    // Configure Wi-Fi STA & Cloud endpoint from local Web UI (saved to shared NVS "suara_net")
    g_server.on("/api/wifi", HTTP_POST, []() {
        if (!requireWebAuth()) return;
        const String ssid = g_server.arg("ssid");
        const String pass = g_server.arg("pass");
        const String curl = g_server.arg("cloud_url");
        if (ssid.length() > 0) {
            Preferences prefs;
            if (prefs.begin("suara_net", false)) {
                prefs.putString("ssid", ssid);
                prefs.putString("pass", pass);
                if (curl.length() >= 10) {
                    prefs.putString("cloud_url", curl);
                    prefs.putBool("cloud_off", false);
                    g_cloud_url = curl;
                    g_cloud_off = false;
                }
                prefs.end();
            }
            WiFi.begin(ssid.c_str(), pass.c_str());
            logPrintf("[NET] Web UI saved Wi-Fi '%s' & connecting...\n", ssid.c_str());
            g_server.send(200, "text/plain", "OK: Wi-Fi disimpan di NVS & sedang menghubungkan ke internet...");
        } else {
            g_server.send(400, "text/plain", "SSID Wi-Fi tidak boleh kosong");
        }
    });

    g_server.on("/api/battery/reset", HTTP_POST, []() {
        if (!requireWebAuth()) return;
        float wh = -1.0f;
        if (g_server.hasArg("wh")) {
            wh = g_server.arg("wh").toFloat();
        }
        g_battery.resetFull(wh);
        g_server.send(200, "text/plain", "OK: estimasi baterai direset ke 100% dan disimpan di NVS");
    });

    g_server.on("/api/battery/host", HTTP_POST, []() {
        if (!requireWebAuth()) return;
        if (!g_server.hasArg("pct")) {
            g_server.send(400, "text/plain", "Parameter pct wajib diisi (0..100)");
            return;
        }
        g_battery.setHostReportedPct(g_server.arg("pct").toFloat());
        g_server.send(200, "text/plain", "OK: persentase baterai host diperbarui");
    });

    // FLOW[UI-002]: Verifikasi login web lokal lalu kirim laporan CSV ke HP atau laptop
    g_server.on("/api/export/10s.csv", HTTP_GET, []() {
        if (!requireWebAuth()) return;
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
        if (!requireWebAuth()) return;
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
        if (!requireWebAuth()) return;
        g_flush_requested = true;
        g_server.send(200, "text/plain", "OK: partial interval & RAM chunk flush ke Flash dijadwalkan");
    });

    g_server.on("/api/config", HTTP_POST, []() {
        if (!requireWebAuth()) return;
        uint8_t mic_prof = g_storage.config().mic_profile_id;
        float cal_off = static_cast<float>(g_storage.config().cal_offset_cdb) * 0.01f;
        if (g_server.hasArg("mic")) {
            const int v = g_server.arg("mic").toInt();
            if (v >= 0 && v <= 2) mic_prof = static_cast<uint8_t>(v);
        }
        if (g_server.hasArg("cal_offset")) {
            cal_off = g_server.arg("cal_offset").toFloat();
            if (cal_off < -40.0f) cal_off = -40.0f;
            if (cal_off >  40.0f) cal_off =  40.0f;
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
        if (!requireWebAuth()) return;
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

static void handleCliCommand(String raw) {
    raw.trim();
    if (raw.length() == 0) return;

    if (raw.startsWith("wifi ") || raw.startsWith("WIFI ")) {
        String args = raw.substring(5);
        int sep = args.indexOf('|');
        if (sep > 0) {
            String ssid = args.substring(0, sep);
            String pass = args.substring(sep + 1);
            Preferences prefs;
            if (prefs.begin("suara_net", false)) {
                prefs.putString("ssid", ssid);
                prefs.putString("pass", pass);
                prefs.end();
            }
            WiFi.begin(ssid.c_str(), pass.c_str());
            logPrintf("[NET] Saved Wi-Fi '%s' & connecting...\n", ssid.c_str());
        } else {
            logPrintf("Usage: wifi <SSID>|<PASSWORD>\n");
        }
        return;
    }

    if (raw.startsWith("cloud ") || raw.startsWith("CLOUD ")) {
        String args = raw.substring(6);
        args.trim();
        Preferences prefs;
        if (args.equalsIgnoreCase("off")) {
            g_cloud_off = true;
            if (prefs.begin("suara_net", false)) { prefs.putBool("cloud_off", true); prefs.end(); }
            logPrintf("[CLOUD] Push disabled\n");
        } else {
            int sep = args.indexOf('|');
            g_cloud_url = (sep > 0) ? args.substring(0, sep) : args;
            g_cloud_key = (sep > 0) ? args.substring(sep + 1) : "";
            g_cloud_off = false;
            if (prefs.begin("suara_net", false)) {
                prefs.putBool("cloud_off", false);
                prefs.putString("cloud_url", g_cloud_url);
                prefs.putString("cloud_key", g_cloud_key);
                prefs.end();
            }
            logPrintf("[CLOUD] Endpoint saved: %s\n", g_cloud_url.c_str());
        }
        return;
    }

    if (raw.equalsIgnoreCase("FLUSH") || raw.equalsIgnoreCase("STOP")) {
        g_flush_requested = true;
        if (raw.equalsIgnoreCase("STOP")) g_stop_requested = true;
        logPrintf("[SONOMETRI] Safe flush requested\n");
    } else if (raw.equalsIgnoreCase("SYNCFLASH")) {
        g_flash_sync_requested = true;
        g_cloud_push_now = true;
        logPrintf("[CLOUD] Flash backfill sync scheduled\n");
    } else if (raw.equalsIgnoreCase("FORMATLFS")) {
        bool ok = false;
        if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(1000)) == pdTRUE) {
            ok = g_storage.formatAndMountLittleFsExplicit();
            xSemaphoreGive(g_sto_mtx);
        }
        logPrintf("[FLASH] Explicit FORMATLFS -> %s\n", ok ? "OK" : "FAIL");
    } else if (raw.equalsIgnoreCase("FLASHREAD")) {
        static sonometri_storage::FlashRecordView rows[10];
        size_t n = 0u;
        if (xSemaphoreTake(g_sto_mtx, pdMS_TO_TICKS(300)) == pdTRUE) {
            n = g_storage.readRecentRecords(rows, 10u);
            xSemaphoreGive(g_sto_mtx);
        }
        logPrintf("[FLASH] Read %u recent records (chunks=%lu, lfs=%s):\n",
                  static_cast<unsigned>(n),
                  static_cast<unsigned long>(g_storage.stats().total_chunks_saved),
                  g_storage.stats().lfs_mounted ? "OK" : "FAIL");
        for (size_t i = 0u; i < n; ++i) {
            logPrintf("  #%llu [%s] t=%lu LAeq=%.2f LZeq=%.2f Dom=%u Hz N=%lu\n",
                      static_cast<unsigned long long>(rows[i].record_id),
                      rows[i].from_flash ? "FLASH" : "RAM",
                      static_cast<unsigned long>(rows[i].interval_start_s),
                      rows[i].laeq_db, rows[i].lzeq_db,
                      static_cast<unsigned>(rows[i].dom_hz),
                      static_cast<unsigned long>(rows[i].sample_count));
        }
    } else if (raw.equalsIgnoreCase("STATUS")) {
        const auto sto = g_storage.stats();
        logPrintf("[STATUS] STA=%s (%s IP=%s RSSI=%d) | Cloud=%s ok=%lu err=%lu http=%d | LFS=%s chunks=%lu ram=%lu used=%lu/%lu B | OLED=%s\n",
                  (WiFi.status() == WL_CONNECTED) ? "CONNECTED" : "OFFLINE",
                  (WiFi.status() == WL_CONNECTED) ? WiFi.SSID().c_str() : "-",
                  (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString().c_str() : "-",
                  (WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0,
                  g_cloud_url.c_str(),
                  static_cast<unsigned long>(g_cloud_tx_ok),
                  static_cast<unsigned long>(g_cloud_tx_err),
                  g_cloud_last_code,
                  sto.lfs_mounted ? "OK" : "FAIL",
                  static_cast<unsigned long>(sto.total_chunks_saved),
                  static_cast<unsigned long>(sto.buffered_in_ram),
                  static_cast<unsigned long>(sto.lfs_used_bytes),
                  static_cast<unsigned long>(sto.lfs_total_bytes),
                  g_oled_ready ? "OK" : "OFF");
    } else if (raw.equalsIgnoreCase("BATRESET")) {
        g_battery.resetFull();
        logPrintf("[SONOMETRI] Battery estimator reset to 100%%\n");
    }
}

void setup() {
    // FLOW[BOOT-001]: Nyalakan perangkat dan periksa jalur pin
    Serial.begin(115200);
    Serial0.begin(115200);
    delay(250);
    static_assert(sonometri_pins::verifyNoPinConflicts(), "Pin conflict detected at compile time");

    g_dsp_mtx   = xSemaphoreCreateMutex();
    g_sto_mtx   = xSemaphoreCreateMutex();
    g_rec_queue = xQueueCreate(kRecordQueueDepth, sizeof(QueuedRecordMsg));

    // FLOW[BOOT-002]: Muat pengaturan mikrofon dan nomor urut dari memori tetap
    g_storage.loadConfigFromNvs(kNodeId);
    loadCloudSettingsFromNvs();
    g_battery.begin();
    g_dsp.initBuffers();
    g_dsp.reset(g_storage.config().boot_session_id);
    const bool has_nvs_cal = (g_storage.config().cal_profile_id != 0u);
    const float active_cal_db = has_nvs_cal
                                    ? (static_cast<float>(g_storage.config().cal_offset_cdb) * 0.01f)
                                    : kDefaultCalOffsetDb;
    g_dsp.setCalibrationOffsetDb(active_cal_db, has_nvs_cal || (kDefaultCalOffsetDb != 0.0f));
    generateWebSessionToken();

    // Mount LittleFS without auto-format; optionally try SDMMC without auto-format
    g_storage.mountLittleFsNoFormat();
    g_storage.tryMountSdCardNoFormat();

#if SONOMETRI_ENABLE_OLED
    Wire.begin(sonometri_pins::kAuxI2cSdaPin, sonometri_pins::kAuxI2cSclPin, 100000);
    Wire.setTimeOut(50);
    g_oled_ready = g_oled.begin(kUseSsd1306);
#endif

    // FLOW[BOOT-004]: Aktifkan mikrofon 48 kHz, kamera, dan Wi-Fi lokal
    g_i2s_ready = initI2sMicrophone();
    g_cam_ready = initCameraOv5640();

    // Always keep SoftAP active + auto-connect STA from saved NVS "suara_net"
    WiFi.mode(WIFI_AP_STA);
    WiFi.setSleep(false);
    WiFi.softAP(kApSsid, kApPass);
    WiFi.setTxPower(WIFI_POWER_15dBm);
    connectBestSavedWifi(true);

    setupHttpEndpoints();

    const sonometri_battery::BatterySnapshot bat0 = g_battery.snapshot();
    const auto sto0 = g_storage.stats();
    logPrintf("[SONOMETRI] Boot OK | Node=%s | Session=%lu | I2S(SCK=%d,WS=%d,SD=%d) | OLED=%s | CAM=%s | SD=%s | LFS=%s (%lu/%lu B, chunks=%lu) | CalOff=%.2fdB | AP=%s | Cloud=%s | Auth=%s | Bat=%.1f%%\n",
              kNodeId,
              static_cast<unsigned long>(sto0.boot_session_id),
              sonometri_pins::kI2sSckPin, sonometri_pins::kI2sWsPin, sonometri_pins::kI2sSdPin,
              g_oled_ready ? "OK" : "OFF",
              g_cam_ready ? "OK" : "OFF",
              sto0.sd_mounted ? "OK" : "OFF",
              sto0.lfs_mounted ? "OK" : "FAIL",
              static_cast<unsigned long>(sto0.lfs_used_bytes),
              static_cast<unsigned long>(sto0.lfs_total_bytes),
              static_cast<unsigned long>(sto0.total_chunks_saved),
              active_cal_db,
              WiFi.softAPIP().toString().c_str(),
              g_cloud_url.c_str(),
              kWebAuthUser,
              bat0.pct_est);

    xTaskCreatePinnedToCore(audioAcqDspTask,   "snm_audio_dsp", 8192,  nullptr, 3, nullptr, 0);
    xTaskCreatePinnedToCore(storageWriterTask, "snm_storage",   8192,  nullptr, 2, nullptr, 1);
    xTaskCreatePinnedToCore(cloudPushTask,     "snm_cloud",     12288, nullptr, 1, nullptr, 1);
}

void loop() {
    g_server.handleClient();

    if (Serial.available()) {
        handleCliCommand(Serial.readStringUntil('\n'));
    }
    if (Serial0.available()) {
        handleCliCommand(Serial0.readStringUntil('\n'));
    }

    const uint32_t now_ms = millis();

    // Start NTP once STA gets IP, and periodically retry STA reconnect if offline
    if (WiFi.status() == WL_CONNECTED) {
        if (!g_ntp_started) {
            g_ntp_started = true;
            ensureDnsServers();
            configTime(0, 0, "pool.ntp.org", "time.google.com");
            logPrintf("[NET] Wi-Fi STA CONNECTED '%s' IP=%s RSSI=%d dBm -> Cloud push READY\n",
                      WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
        }
    } else if (now_ms - g_last_wifi_check_ms >= 25000u) {
        g_last_wifi_check_ms = now_ms;
        g_ntp_started = false;
        connectBestSavedWifi(false);
    }

    if (now_ms - g_last_bat_ms >= 1000u) {
        g_last_bat_ms = now_ms;
        const bool wifi_on = (WiFi.getMode() != WIFI_OFF);
        const bool sd_on   = g_storage.stats().sd_mounted;
        g_battery.update(now_ms, wifi_on, g_cam_ready, g_oled_ready, sd_on);
    }
    if (now_ms - g_last_live_log_ms >= 3000u) {
        g_last_live_log_ms = now_ms;
        sonometri_dsp::LiveDisplaySnapshot lsnap{};
        if (xSemaphoreTake(g_dsp_mtx, pdMS_TO_TICKS(10)) == pdTRUE) {
            lsnap = g_dsp.liveSnapshot();
            xSemaphoreGive(g_dsp_mtx);
        }
        logPrintf("[LIVE] LAeq_125ms=%.2f dB | LAeq_10s=%.2f dB | LiveDom=%.1f Hz | STA=%s | CloudOK=%lu | LFS=%s(%lu chk,%lu ram)\n",
                  lsnap.laeq_125ms_dba, lsnap.last_laeq_10s_dba, lsnap.live_peak_hz,
                  (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString().c_str() : "AP_ONLY",
                  static_cast<unsigned long>(g_cloud_tx_ok),
                  g_storage.stats().lfs_mounted ? "OK" : "FAIL",
                  static_cast<unsigned long>(g_storage.stats().total_chunks_saved),
                  static_cast<unsigned long>(g_storage.stats().buffered_in_ram));
    }
#if SONOMETRI_ENABLE_OLED
    // Auto-recover OLED if jumper wire glitch or brief 3.3V dip ever knocked it offline
    if ((!g_oled_ready || !g_oled.isReady()) && (now_ms - g_last_oled_retry_ms >= 2000u)) {
        g_last_oled_retry_ms = now_ms;
        Wire.end();
        Wire.begin(sonometri_pins::kAuxI2cSdaPin, sonometri_pins::kAuxI2cSclPin, 100000);
        Wire.setTimeOut(50);
        g_oled_ready = g_oled.begin(kUseSsd1306);
    }
    if (g_oled_ready && g_oled.isReady() && (now_ms - g_last_oled_ms >= 250u)) {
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
        const float bat_pct = g_battery.snapshot().pct_est;
        const bool show_spec = ((now_ms / 4000u) % 2u) == 1u; // Alternate 4 s Hero / 4 s 22-Band Octave + Wave
        if (show_spec != g_prev_oled_page) {
            g_prev_oled_page = show_spec;
            g_oled.keepAlive();
        }
        g_oled.renderStatus(snap, sto, mic_prof, ip.c_str(), bat_pct, show_spec);
    }
#endif
    delay(5);
}
