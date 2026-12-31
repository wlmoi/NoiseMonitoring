/*
 * SONOMETRI B200 (SUARA V7): Autonomous 3-Node Noise Monitoring Firmware
 * Target: ESP32-S3-WROOM-1-N16R8 (16 MiB QIO Flash, 8 MiB Octal PSRAM, Dual-Core 240 MHz)
 *
 * ============================================================================
 * END-TO-END SYSTEM FLOWCHART MAP (siap dipakai untuk diagram alir laporan TA)
 * ============================================================================
 *   [FLOWCHART 0 - HARDWARE STARTUP]  setup()
 *     0a. Init Serial (115200), Mutex, & Queue (64-slot MinuteRecord)
 *     0b. Init Aux I2C (GPIO47/21): OLED 1.3" SH1106 (0x3C), INA219 (0x40), RTC
 *     0c. Mount LittleFS (9.87 MiB) & Load NVS (node_id, Wi-Fi, lokasi, kalibrasi)
 *     0d. Connect Wi-Fi (STA Priority + Modem Sleep; fallback SoftAP SUARA-<Node>)
 *     0e. Start NTP UTC Sync (pool.ntp.org / time.google.com) & Wait UTC :00
 *     0f. Init INMP441 I2S0 (48 kHz, 32-bit stereo, 16x256 DMA = 32 KB) + UART1 GPS
 *     0g. Start HTTP Server (port 80) & Launch Dual-Core FreeRTOS Tasks:
 *         - Core 1 (Pri 6): audioDspTask()             -> Real-time DSP & Aggregation
 *         - Core 1 (Pri 1): loop()                     -> Local CSV, OLED, GPS, HTTP, CLI
 *         - Core 0 (Pri 1): sonometriVercelMinuteTask()-> Staggered HTTPS Cloud Push
 *
 *   [FLOWCHART 1 - ACQUISITION & DSP (Core 1)]  audioDspTask()
 *     Step 1: Read I2S DMA 48 kHz -> Scale 24-bit PCM ke Pascal (dspStep1_ScaleToPascal)
 *     Step 2: Optional HPF Order-5 fc=14 Hz (dspStep2_FilterHpfOrder5, default OFF)
 *     Step 3: 31-Band 1/3-Octave Filterbank 20 Hz..20 kHz (dspStep3_FilterBankOct31)
 *             + Parallel IEC 61672 Fast (125 ms) A-weighted detector -> L10, L90, LAFmax
 *     Step 4: Every 2s (96,000 samples): Apply Layer1po (-25.58 dB) + Layer2 per band
 *     Step 5: Synthesize LAeq (dBA), LZeq (dBZ), & Dominant Freq from 31 bands
 *     Step 5b: Every 10s (UTC :00,:10,:20,:30,:40,:50): Update OLED 10s Snapshot
 *              + Compute Concept C Characteristics (TONAL / LFN / BROADBAND & IMPULSIVE / FLUCTUATING / STEADY)
 *     Step 5c: Every 60s (UTC :00 exact): Emit MinuteRecord -> g_sonometri_minutes Queue
 *
 *   [FLOWCHART 2 - LOCAL STORAGE & OLED (Core 1)]  loop() -> dspStep6_SaveLocalAndDisplayOled()
 *     Step 6a: Append 46-col Excel-native CSV (YYYY-MM-DD HH:MM:00) to LittleFS (auto-rotate @ 88% full)
 *     Step 6b: Enqueue persistent JSON record to /sonometri_cloud_pending.jsonl (offline buffer)
 *     Step 6c: Refresh 3-page OLED cycle synced to UTC seconds:
 *              - 00..19s: 22-Band Octave Spectrum (25..100 dB, 63 Hz..8 kHz)
 *              - 20..39s: LAeq, LZeq, Battery, Location, Dominant Freq
 *              - 40..59s: FREQ: <STATUS> & TIME: <STATUS> (LZEQ-LAEQ, TONE-NBR/DOM, L10-L90, LAFMAX-LAEQ)
 *
 *   [FLOWCHART 3 - CLOUD TELEMETRY (Core 0)]  sonometriVercelMinuteTask()
 *     Step 7a: Stagger upload per node (Node-1: +1s, Node-2: +4s, Node-3: +7s after :00)
 *     Step 7b: HTTPS POST -> https://sonometri.vercel.app/api/ingest (Neon PostgreSQL)
 *     Step 7c: Pop queue on HTTP 200 ACK; retry automatically if Wi-Fi drops
 * ============================================================================
 *
 * Pinout Reference (Conflict-Free ESP32-S3-N16R8):
 *   INMP441 I2S0     : SCK=GPIO40, WS=GPIO41, SD=GPIO1 (+ 100 kOhm pull-down)
 *   Aux I2C (OLED)   : SDA=GPIO47, SCL=GPIO21 (OLED 0x3C + INA219 0x40 + RTC 0x68)
 *   GPS u-blox UART1 : RX=GPIO14, TX=GPIO2 (9600 baud)
 */

#include <Arduino.h>
#include <freertos/queue.h>
#include <sys/time.h>
#include "sonometri_minute.h"
#include "utc_minute_gate.h"
#include <atomic>
#include <esp_sntp.h>
#include "sonometri_web.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <lwip/dns.h>
#include <esp_eap_client.h>
#include <WebServer.h>
#include <Wire.h>
#include <esp_camera.h>
#include <img_converters.h>
#include <esp_http_server.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <driver/gpio.h>
#include <driver/i2s_std.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <time.h>

#include "pin_config.h"
#include "acoustic_dsp.h"
#include "tinyml_classifier.h"
#include "storage_31d.h"
#include "avnet_v7.h"
#include "oled_display.h"
#include "web_ui.h"

// Feature Toggle (0 = audio-only, 1 = enable camera/OLED)
#define SUARA_ENABLE_CAMERA_CV 0
#define SUARA_ENABLE_OLED      1

// Set true ONLY if you swap in a 0.96" SSD1306 OLED (default false = 1.3" SH1106)
static constexpr bool kOledUseSsd1306 = false;

// Conflict-free Aux I2C pins (isolated from OV5640 and INMP441)
static constexpr int kOledI2cSdaPin = suara_pins::kAuxI2cSdaPin; // GPIO47
static constexpr int kOledI2cSclPin = suara_pins::kAuxI2cSclPin; // GPIO21

// User Wi-Fi Configuration (SoftAP fallback for offline field access)
static const char* kApSsid     = "SUARA-ESP32S3";
static const char* kApPass     = "suara1234";
static const char* kStaSsid    = "";
static const char* kStaPass    = "";

// Global Subsystems and Shared State
static i2s_chan_handle_t g_i2s_rx = nullptr;
static suara_dsp::AcousticMeter g_meter;
static suara_store::Storage31Day g_storage;
static suara_ai::SuaraAvNetTinyV7 g_avnet;
static suara_oled::Oled128x64 g_oled;
static WebServer g_server(80);
static httpd_handle_t g_stream_httpd = nullptr;
static SemaphoreHandle_t g_state_mtx = nullptr;
static SemaphoreHandle_t g_cam_mtx   = nullptr;
static SemaphoreHandle_t g_snap_mtx  = nullptr;
static TaskHandle_t g_task_log   = nullptr;
static TaskHandle_t g_task_audio = nullptr;
static TaskHandle_t g_task_cloud = nullptr;
static TaskHandle_t g_task_loop  = nullptr;

// Contiguous 4096-sample snapshot handoff from Core 0 (I2S DMA) -> Core 1 (Spectral FFT Task)
static float*  g_fft_snap_buf = nullptr;
static float   g_octave_db_snap[oct31::kNumBands] = {};
static int64_t g_fft_minute_end_us = 0; // Protected by g_snap_mtx.
static int64_t g_peak_minute_end_us = 0; // Peak fields protected by g_state_mtx.
static float g_peak_frequency_hz = 0.0f, g_peak_power = 0.0f;
static uint32_t g_octave_seq_snap = 0;  // Protected by g_snap_mtx.
static uint32_t g_live_octave_seq = 0;  // Protected by g_state_mtx.
static QueueHandle_t g_sonometri_minutes = nullptr;
static std::atomic<bool> g_sono_ntp_ready{false};
static std::atomic<bool> g_sono_i2s_overrun{false};
static std::atomic<uint32_t> g_sono_rx_frames{0};
static std::atomic<uint32_t> g_sono_overruns{0};
static std::atomic<uint32_t> g_sono_saved{0};
static std::atomic<int32_t> g_sono_cal_e2{0};
static std::atomic<bool> g_sono_user_cal{false};
static std::atomic<uint32_t> g_sono_stage{0}; // 1 usb, 2 storage, 3 mic ready, 4 wifi, 5 measuring; 6 mic init failed.
static std::atomic<uint32_t> g_sono_measure_phase{0}; // 0 idle, 1 waiting UTC, 2 waiting :00, 3 capture.
static std::atomic<uint32_t> g_sono_minute_frames{0};
static bool IRAM_ATTR sonometriRxOverflow(i2s_chan_handle_t, i2s_event_data_t*, void*) {
    g_sono_i2s_overrun.store(true, std::memory_order_relaxed);
    g_sono_overruns.fetch_add(1, std::memory_order_relaxed);
    return false;
}
static sonometri_poc::MinuteRecord g_sonometri_display{};  // Arduino loop only.
static constexpr char kSonometriCsv[] = "/sonometri_b200_utc_start_60s.csv";
static constexpr char kSonometriExtendedCsv[] = "/sonometri_reference_utc_start_60s.csv";
static constexpr char kSonometriPreviewQueue[] = "/sonometri_preview_pending.jsonl";
static SemaphoreHandle_t g_queue_mtx = nullptr;
static String g_node_id = sonometri_poc::kNodeId;
static String g_verified_location = sonometri_poc::kVerifiedLocation;
static bool   g_loc_has_coords = false;
static double g_loc_lat = 0.0;
static double g_loc_lon = 0.0;
static String g_preview_url = "";
static String g_preview_token = "";
static std::atomic<uint32_t> g_preview_acked{0};
static std::atomic<uint32_t> g_preview_pending{0};
static volatile bool     g_fft_snap_ready = false;
static volatile uint32_t g_fft_compute_us = 0;

static suara_dsp::AcousticSnapshot g_latest_ac{};
static suara_ai::AvNetV7Output g_latest_ai{};
static suara_tinyml::TinyMlResult g_sound_class{};
static std::atomic<bool> g_tinyml_enabled{suara_tinyml::kDefaultTinyMlEnabled};
// On-demand synthetic I2S validation signal generator (0=OFF real mic, 1=tone1k, 2=lfn, 3=impulsive, 4=night, 5=road)
static std::atomic<uint8_t> g_sim_mode{0u};
static const char* simModeName(uint8_t m) {
    switch (m) {
        case 1u: return "tone1k";
        case 2u: return "lfn";
        case 3u: return "impulsive";
        case 4u: return "night";
        case 5u: return "road";
        default: return "off";
    }
}
static uint8_t parseSimMode(const String& sIn) {
    String s = sIn; s.trim(); s.toLowerCase();
    if (s == "tone1k" || s == "tone" || s == "1") return 1u;
    if (s == "lfn" || s == "bass" || s == "2") return 2u;
    if (s == "impulsive" || s == "imp" || s == "3") return 3u;
    if (s == "night" || s == "truck" || s == "4") return 4u;
    if (s == "road" || s == "broadband" || s == "5") return 5u;
    return 0u;
}
static void generateSimI2sBlock(uint8_t mode, int32_t* out_mono, size_t n, uint32_t& phase_n) {
    static uint32_t s_rng = 0x13579BDFu;
    static float s_pink = 0.0f;
    auto nextNoise = [&]() -> float {
        s_rng ^= s_rng << 13;
        s_rng ^= s_rng >> 17;
        s_rng ^= s_rng << 5;
        return static_cast<float>(static_cast<int32_t>(s_rng)) * 4.65661287e-10f;
    };
    struct FastOsc {
        float c, y1, y2;
        void init(float hz, uint32_t p0) {
            const double w = 6.283185307179586 * static_cast<double>(hz) / 48000.0;
            c  = static_cast<float>(2.0 * cos(w));
            y1 = static_cast<float>(sin(w * static_cast<double>(p0)));
            y2 = static_cast<float>(sin(w * static_cast<double>(p0) - w));
        }
        inline float next() {
            const float y = c * y1 - y2;
            y2 = y1;
            y1 = y;
            return y;
        }
    };
    FastOsc o1{}, o2{}, o3{};
    if (mode == 1u) {
        o1.init(1000.0f, phase_n);
    } else if (mode == 2u) {
        o1.init(63.0f, phase_n); o2.init(100.0f, phase_n); o3.init(125.0f, phase_n);
    } else if (mode == 3u) {
        o1.init(800.0f, phase_n);
    } else if (mode == 4u) {
        o1.init(80.0f, phase_n); o2.init(125.0f, phase_n);
    } else if (mode == 5u) {
        o1.init(0.20f, phase_n);
    }

    for (size_t i = 0; i < n; ++i) {
        const float wn = nextNoise();
        s_pink = 0.90f * s_pink + 0.10f * wn;
        float s24 = 0.0f;
        if (mode == 1u) {
            // 1 kHz pure tone (~75 dBA/dBZ after Layer1po=-25.58 dB) + subtle broadband floor
            s24 = 1270000.0f * o1.next() + 18000.0f * wn;
        } else if (mode == 2u) {
            // Heavy Low-Frequency Noise (63 + 100 + 125 Hz rumble -> LZeq - LAeq > +12 dB, Steady)
            s24 = 1150000.0f * o1.next() + 1350000.0f * o2.next() + 950000.0f * o3.next() + 180000.0f * s_pink;
        } else if (mode == 3u) {
            // Broadband road + sharp 300 ms impulsive burst every 3.0 s (LAFmax - LAeq > +12 dB)
            const uint32_t cyc = phase_n % 144000u;
            const bool burst = (cyc < 14400u);
            const float tone = o1.next();
            s24 = 260000.0f * wn + (burst ? (2600000.0f * wn + 900000.0f * tone) : 0.0f);
        } else if (mode == 4u) {
            // Night Truck: Low Freq Noise + periodic 320 ms impulsive bursts
            const uint32_t cyc = phase_n % 144000u;
            const bool burst = (cyc < 15360u);
            const float lfn = 1200000.0f * o1.next() + 1100000.0f * o2.next();
            s24 = lfn + 140000.0f * s_pink + (burst ? (2400000.0f * wn) : 0.0f);
        } else if (mode == 5u) {
            // Fluctuating Broadband Road Traffic (0.20 Hz envelope -> L10 - L90 ~ 8 dB)
            const float env = 0.25f + 0.75f * (0.5f + 0.5f * o1.next());
            s24 = env * (1100000.0f * s_pink + 450000.0f * wn);
        }
        if (s24 > 8000000.0f) s24 = 8000000.0f;
        if (s24 < -8000000.0f) s24 = -8000000.0f;
        out_mono[i] = static_cast<int32_t>(s24) << 8;
        ++phase_n;
    }
}
static constexpr int kTinyMlButtonPin = 0; // Onboard ESP32-S3 BOOT button (active LOW)
static std::atomic<uint32_t> g_cloud_pending{0};
static uint32_t g_cloud_tx_ok  = 0;
static uint32_t g_cloud_tx_err = 0;
static int      g_cloud_last_code = 0;
// Static 10-second snapshot (5 x 2s = 480,000 samples) for crisp OLED display
struct Oled10sSnapshot {
    bool valid = false;
    float laeq_db = 0.0f;
    float lzeq_db = 0.0f;
    float dominant_hz = 0.0f;
    float band_db[22]{};
    suara_tinyml::TinyMlResult sound_class{};
    suara_dsp::AcousticCharProfile char_profile{};
};
static Oled10sSnapshot g_oled_10s{};
static float  g_live_dom_hz = 0.0f;
static float  g_live_oct31[suara_dsp::kNumOctave31] = {};
static float  g_live_fft96[suara_dsp::kNumFftLogPts] = {};
static float  g_live_top3_hz[3] = {};
static float  g_live_top3_db[3] = {};
static int8_t g_live_wave64[suara_dsp::kWavePoints] = {};

// Live 320x240 Full-Color Hardware-JPEG camera buffer (PSRAM-backed, ~6-15 KiB/frame, cool & fast!)
static constexpr uint16_t kPreviewW = 320;
static constexpr uint16_t kPreviewH = 240;
static constexpr size_t   kMaxJpegBytes = 65536u;
static uint8_t* g_preview_jpg = nullptr;
static size_t   g_preview_jpg_len = 0;
static volatile uint32_t g_cam_frame_seq = 0;
static volatile float    g_stream_fps    = 0.0f;
static volatile bool     g_cam_sleeping  = false;
static bool     g_preview_ready = false;

static bool g_mic_ready    = false;
static bool g_cam_ready    = false;
static bool g_ina219_ready = false;
static bool g_rtc_ready    = false;
static bool g_oled_ready   = false;
static bool g_oled_enabled = true;
static volatile int32_t g_dbg_raw_l[8] = {};
static volatile int32_t g_dbg_raw_r[8] = {};
static volatile uint32_t g_dbg_nz_l = 0;
static volatile char     g_dbg_slot = 'R';
static volatile uint32_t g_dbg_nz_r = 0;

static float g_bus_voltage_v = 0.0f;
static float g_current_ma    = 0.0f;
static float g_power_mw      = 0.0f;

// Plug-and-play u-blox GPS (UART1: RX=GPIO14, TX=GPIO2, 9600 baud NMEA)
static bool     g_gps_uart_ready  = false;
static uint32_t g_gps_nmea_count  = 0;
static bool     g_gps_fix         = false;
static uint8_t  g_gps_sats        = 0;
static double   g_gps_lat         = 0.0;
static double   g_gps_lon         = 0.0;
static uint32_t g_gps_last_fix_ms = 0;

static int estimateBatteryPct(float busV) {
    if (busV < 2.5f) return -1;
    // Auto-detect 1S Li-Ion (3.30..4.20V) vs 2S Li-Ion (6.60..8.40V)
    const float vMin = (busV > 5.4f) ? 6.60f : 3.30f;
    const float vMax = (busV > 5.4f) ? 8.40f : 4.20f;
    float pct = ((busV - vMin) / (vMax - vMin)) * 100.0f;
    if (pct < 0.0f) pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    return static_cast<int>(lroundf(pct));
}

static bool nmeaChecksumOk(const char* s) {
    if (!s || s[0] != '$') return false;
    const char* star = strchr(s, '*');
    if (!star || strlen(star) < 3) return false;
    uint8_t calc = 0;
    for (const char* p = s + 1; p < star; ++p) calc ^= static_cast<uint8_t>(*p);
    unsigned int expected = 0;
    if (sscanf(star + 1, "%2x", &expected) != 1) return false;
    return calc == static_cast<uint8_t>(expected);
}

static bool parseNmeaCoord(const char* dm, char hemi, double& outDeg) {
    if (!dm || !dm[0]) return false;
    const double raw = atof(dm);
    if (raw <= 0.0) return false;
    const int deg = static_cast<int>(raw / 100.0);
    const double mins = raw - static_cast<double>(deg) * 100.0;
    double val = static_cast<double>(deg) + mins / 60.0;
    if (hemi == 'S' || hemi == 'W') val = -val;
    if (fabs(val) > 180.0) return false;
    outDeg = val;
    return true;
}

static void processNmeaLine(char* line) {
    if (!nmeaChecksumOk(line)) return;
    ++g_gps_nmea_count;
    char* star = strchr(line, '*');
    if (star) *star = '\0';

    char* f[16]{};
    int nf = 0;
    char* p = line;
    while (nf < 16) {
        f[nf++] = p;
        char* comma = strchr(p, ',');
        if (!comma) break;
        *comma = '\0';
        p = comma + 1;
    }
    if (nf < 7) return;

    // $GPGGA / $GNGGA: f[2]=lat, f[3]=N/S, f[4]=lon, f[5]=E/W, f[6]=fixQ, f[7]=sats
    if (strlen(f[0]) >= 6 && strcmp(f[0] + 3, "GGA") == 0) {
        const int fixQ = atoi(f[6]);
        if (nf > 7) g_gps_sats = static_cast<uint8_t>(atoi(f[7]));
        double lat = 0.0, lon = 0.0;
        if (fixQ >= 1 && parseNmeaCoord(f[2], f[3][0], lat) && parseNmeaCoord(f[4], f[5][0], lon)) {
            g_gps_lat = lat;
            g_gps_lon = lon;
            g_gps_fix = true;
            g_gps_last_fix_ms = millis();
        }
    }
    // $GPRMC / $GNRMC: f[2]=A/V, f[3]=lat, f[4]=N/S, f[5]=lon, f[6]=E/W
    else if (strlen(f[0]) >= 6 && strcmp(f[0] + 3, "RMC") == 0) {
        double lat = 0.0, lon = 0.0;
        if (f[2][0] == 'A' && parseNmeaCoord(f[3], f[4][0], lat) && parseNmeaCoord(f[5], f[6][0], lon)) {
            g_gps_lat = lat;
            g_gps_lon = lon;
            g_gps_fix = true;
            g_gps_last_fix_ms = millis();
        }
    }
}

static void pollUbloxGps() {
    if (!g_gps_uart_ready) return;
    static char s_buf[128]{};
    static size_t s_len = 0;
    int budget = 128;
    while (Serial1.available() > 0 && budget-- > 0) {
        const char c = static_cast<char>(Serial1.read());
        if (c == '\r') continue;
        if (c == '\n') {
            if (s_len > 6 && s_buf[0] == '$') {
                s_buf[s_len] = '\0';
                processNmeaLine(s_buf);
            }
            s_len = 0;
        } else if (s_len + 1u < sizeof(s_buf)) {
            if (c == '$') s_len = 0;
            s_buf[s_len++] = c;
        } else {
            s_len = 0;
        }
    }
    if (g_gps_fix && (millis() - g_gps_last_fix_ms > 15000u)) {
        g_gps_fix = false;
    }
}

// 1-minute accumulator for 62-day persistent journal (with dominant frequency)
struct MinuteAccum {
    double sum_a_lin   = 0.0;
    double sum_c_lin   = 0.0;
    double sum_z_lin   = 0.0;
    double sum_dom_w   = 0.0;
    double sum_dom_lin = 0.0;
    float max_laf      = 0.0f;
    float max_lcpk     = 0.0f;
    float peak_laeq_1s = -120.0f;
    float peak_dom_hz  = 0.0f;
    float last_dom_hz  = 0.0f;
    uint32_t secs      = 0;
    uint32_t clips     = 0;
    uint16_t cnt_moto  = 0;
    uint16_t cnt_car   = 0;
    uint16_t cnt_truck = 0;
    uint16_t cnt_heavy = 0;
};
static MinuteAccum g_min_acc{};

// Hardware Init: INMP441 I2S0 (48 kHz, 32-bit stereo both slots)
static bool initInmp441() {
    // Critical on ESP32-S3: release GPIO40/41 from default JTAG IOMUX function!
    gpio_reset_pin(static_cast<gpio_num_t>(suara_pins::kI2sSckPin));
    gpio_reset_pin(static_cast<gpio_num_t>(suara_pins::kI2sWsPin));
    gpio_reset_pin(static_cast<gpio_num_t>(suara_pins::kI2sSdPin));

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 16;   // Proven 16 x 256 power-of-2 GDMA ring (32 KB SRAM, ~95 KB free for TLS!)
    chan_cfg.dma_frame_num = 256;
    chan_cfg.auto_clear = true;
    if (i2s_new_channel(&chan_cfg, nullptr, &g_i2s_rx) != ESP_OK) {
        return false;
    }

    // Use STEREO (BOTH slots) to avoid ESP32-S3 mono slot-mask quirks & auto-detect L/R!
    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(suara_dsp::kSampleRateHz),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = static_cast<gpio_num_t>(suara_pins::kI2sSckPin),
            .ws   = static_cast<gpio_num_t>(suara_pins::kI2sWsPin),
            .dout = I2S_GPIO_UNUSED,
            .din  = static_cast<gpio_num_t>(suara_pins::kI2sSdPin),
            .invert_flags = { false, false, false },
        },
    };
    std_cfg.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;
    std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;

    if (i2s_channel_init_std_mode(g_i2s_rx, &std_cfg) != ESP_OK) {
        return false;
    }
    // Soft slew-rate drive (5 mA) on SCK/WS reduces 3.072 MHz ringing & bit-slip on breadboard jumpers
    gpio_set_drive_capability(static_cast<gpio_num_t>(suara_pins::kI2sSckPin), GPIO_DRIVE_CAP_0);
    gpio_set_drive_capability(static_cast<gpio_num_t>(suara_pins::kI2sWsPin), GPIO_DRIVE_CAP_0);
    i2s_event_callbacks_t callbacks{};
    callbacks.on_recv_q_ovf = sonometriRxOverflow;
    if (i2s_channel_register_event_callback(g_i2s_rx, &callbacks, nullptr) != ESP_OK) {
        return false;
    }
    if (i2s_channel_enable(g_i2s_rx) != ESP_OK) {
        return false;
    }
    return true;
}

// Re-init INMP441 on alternate pins for quick hardware pin-probe diagnostic
static bool probeInmp441Pins(int sck, int ws, int sd, uint32_t& out_nzl, uint32_t& out_nzr, int32_t& out_min, int32_t& out_max) {
    if (g_i2s_rx) {
        i2s_channel_disable(g_i2s_rx);
        i2s_del_channel(g_i2s_rx);
        g_i2s_rx = nullptr;
    }
    gpio_reset_pin(static_cast<gpio_num_t>(sck));
    gpio_reset_pin(static_cast<gpio_num_t>(ws));
    gpio_reset_pin(static_cast<gpio_num_t>(sd));
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 6;
    chan_cfg.dma_frame_num = 256;
    chan_cfg.auto_clear = true;
    if (i2s_new_channel(&chan_cfg, nullptr, &g_i2s_rx) != ESP_OK) return false;
    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(suara_dsp::kSampleRateHz),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = { I2S_GPIO_UNUSED, static_cast<gpio_num_t>(sck), static_cast<gpio_num_t>(ws),
                      I2S_GPIO_UNUSED, static_cast<gpio_num_t>(sd), {false, false, false} },
    };
    std_cfg.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;
    std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
    if (i2s_channel_init_std_mode(g_i2s_rx, &std_cfg) != ESP_OK) return false;
    gpio_set_pull_mode(static_cast<gpio_num_t>(sd), GPIO_PULLDOWN_ONLY);
    if (i2s_channel_enable(g_i2s_rx) != ESP_OK) return false;
    delay(110); // INMP441 83 ms wakeup
    static int32_t buf[512];
    size_t br = 0;
    out_nzl = 0; out_nzr = 0; out_min = 2147483647; out_max = -2147483647;
    if (i2s_channel_read(g_i2s_rx, buf, sizeof(buf), &br, pdMS_TO_TICKS(80)) == ESP_OK && br > 0) {
        const size_t np = br / (2u * sizeof(int32_t));
        for (size_t i = 0; i < np; ++i) {
            const int32_t l = buf[i * 2u] >> 8;
            const int32_t r = buf[i * 2u + 1u] >> 8;
            if (l != 0 && l != -1) { ++out_nzl; if (l < out_min) out_min = l; if (l > out_max) out_max = l; }
            if (r != 0 && r != -1) { ++out_nzr; if (r < out_min) out_min = r; if (r > out_max) out_max = r; }
        }
    }
    return true;
}

// Hardware Init: OV5640 Onboard DVP Camera (PSRAM Frame Buffers)
static bool initCamera() {
    camera_config_t cfg{};
    cfg.ledc_channel = LEDC_CHANNEL_0;
    cfg.ledc_timer   = LEDC_TIMER_0;
    cfg.pin_d0       = suara_pins::kCamD0Pin;
    cfg.pin_d1       = suara_pins::kCamD1Pin;
    cfg.pin_d2       = suara_pins::kCamD2Pin;
    cfg.pin_d3       = suara_pins::kCamD3Pin;
    cfg.pin_d4       = suara_pins::kCamD4Pin;
    cfg.pin_d5       = suara_pins::kCamD5Pin;
    cfg.pin_d6       = suara_pins::kCamD6Pin;
    cfg.pin_d7       = suara_pins::kCamD7Pin;
    cfg.pin_xclk     = suara_pins::kCamXclkPin;
    cfg.pin_pclk     = suara_pins::kCamPclkPin;
    cfg.pin_vsync    = suara_pins::kCamVsyncPin;
    cfg.pin_href     = suara_pins::kCamHrefPin;
    cfg.pin_sccb_sda = suara_pins::kCamSdaPin;
    cfg.pin_sccb_scl = suara_pins::kCamSclPin;
    cfg.pin_pwdn     = suara_pins::kCamPwdnPin;
    cfg.pin_reset    = suara_pins::kCamResetPin;
    cfg.xclk_freq_hz = 20000000;            // 20 MHz XCLK for 15-25 FPS HW-JPEG color (0% CPU JPEG load)
    cfg.pixel_format = PIXFORMAT_JPEG;      // OV5640 Hardware JPEG: full color, 25x less RAM/CPU heat!
    cfg.frame_size   = FRAMESIZE_QVGA;      // 320x240 full color
    cfg.jpeg_quality = 14;                  // Crisp color quality (~6-12 KiB/frame)
    cfg.fb_count     = psramFound() ? 2 : 1;
    cfg.fb_location  = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
    cfg.grab_mode    = CAMERA_GRAB_LATEST;

    if (esp_camera_init(&cfg) != ESP_OK) {
        return false;
    }
    sensor_t* s = esp_camera_sensor_get();
    if (s) {
        Serial.printf("[CAM] Sensor detected PID=0x%04X (%s) @ 320x240 HW-JPEG COLOR (16MHz XCLK)\n",
                      s->id.PID, (s->id.PID == OV5640_PID) ? "OV5640" : "OTHER");
        if (s->id.PID == OV5640_PID) {
            s->set_vflip(s, 1); // Upright default
            s->set_hmirror(s, 0);
            s->set_brightness(s, 0);
            s->set_contrast(s, 1);
            s->set_saturation(s, 1);
            s->set_whitebal(s, 1);
            s->set_awb_gain(s, 1);
            s->set_exposure_ctrl(s, 1);
            s->set_aec2(s, 1);
            s->set_gain_ctrl(s, 1);
        }
    }
    return true;
}

// Optional Aux I2C Probe and INA219 Reader
static bool i2cProbe(uint8_t addr) {
    Wire.beginTransmission(addr);
    return Wire.endTransmission() == 0;
}

static bool readIna219(float& out_v, float& out_ma, float& out_mw) {
    if (!g_ina219_ready) return false;
    auto readReg16 = [](uint8_t reg, uint16_t& val) -> bool {
        Wire.beginTransmission(0x40);
        Wire.write(reg);
        if (Wire.endTransmission(false) != 0) return false;
        if (Wire.requestFrom(static_cast<uint8_t>(0x40), static_cast<uint8_t>(2)) != 2) return false;
        val = (static_cast<uint16_t>(Wire.read()) << 8) | Wire.read();
        return true;
    };
    uint16_t raw_bus = 0, raw_shunt = 0;
    if (!readReg16(0x02, raw_bus) || !readReg16(0x01, raw_shunt)) return false;
    out_v = static_cast<float>(raw_bus >> 3) * 0.004f; // 4 mV / LSB
    const int16_t shunt_signed = static_cast<int16_t>(raw_shunt);
    const float shunt_mv = static_cast<float>(shunt_signed) * 0.01f; // 10 uV / LSB
    out_ma = shunt_mv / 0.1f; // Assumes standard 0.1 Ohm shunt resistor
    out_mw = out_v * out_ma;
    return true;
}

static void initAuxI2c() {
    Wire.begin(kOledI2cSdaPin, kOledI2cSclPin, 400000);
    g_ina219_ready = i2cProbe(0x40);
    g_rtc_ready    = i2cProbe(0x68);
    g_oled_ready   = g_oled.begin(kOledUseSsd1306);
}

static void formatOledLocationIndicator(char* out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (g_gps_fix) {
        snprintf(out, cap, "%.3f,%.3f", g_gps_lat, g_gps_lon);
    } else if (g_loc_has_coords) {
        snprintf(out, cap, "%.3f,%.3f", g_loc_lat, g_loc_lon);
    } else if (g_verified_location.length() > 0) {
        snprintf(out, cap, "%s", g_verified_location.c_str());
    }
}

static void refreshOledDisplay() {
    if (!g_oled_ready) return;
    char iso[32]{};
    char clock[16] = "--:--:-- UTC";
    const time_t nowSec = time(nullptr);
    const int64_t nowMs = static_cast<int64_t>(nowSec) * 1000;
    uint8_t pageMode = 1u;
    int secToNextMin = -1;
    if (sonometri_poc::formatUtc(nowMs, iso, sizeof(iso), true)) {
        snprintf(clock, sizeof(clock), "%.8s UTC", iso + 11);
        const int secInMin = static_cast<int>(nowSec % 60);
        secToNextMin = (secInMin == 0) ? 60 : (60 - secInMin);
        // Static 60-second UTC OLED cycle:
        //   00..19 -> Page 0 (22-band 1/3-octave bar chart)
        //   20..39 -> Page 1 (LAeq, LZeq, Battery, Location, UTC Clock, Node, Dominant Freq)
        //   40..59 -> Page 2 (Concept C: Freq Characteristics & Time Characteristics)
        if (secInMin < 20)      pageMode = 0u;
        else if (secInMin < 40) pageMode = 1u;
        else                    pageMode = 2u;
    } else {
        const uint32_t slot = (millis() / 20000u) % 3u;
        pageMode = static_cast<uint8_t>(slot);
    }

    // Tampilkan snapshot statis 10 detik tepat pada detik UTC :00, :10, :20, :30, :40, :50 (5 x 96.000 sampel)
    // Jika 10 detik pertama belum selesai, fallback ke rekap 60 detik terakhir
    Oled10sSnapshot snap10{};
    if (g_state_mtx && xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(10)) == pdTRUE) {
        snap10 = g_oled_10s;
        xSemaphoreGive(g_state_mtx);
    }
    const bool use10s   = snap10.valid;
    const bool measured = use10s || (g_sonometri_display.sequence != 0);
    const float dispLa  = use10s ? snap10.laeq_db : g_sonometri_display.laeq_db;
    const float dispLz  = use10s ? snap10.lzeq_db : g_sonometri_display.lzeq_db;
    const float dispDom = use10s ? snap10.dominant_hz : g_sonometri_display.dominant_hz;
    const float* dispBands = use10s ? snap10.band_db : g_sonometri_display.band_db;
    const suara_tinyml::TinyMlResult& dispCls = snap10.sound_class;
    const suara_dsp::AcousticCharProfile& dispChar = snap10.char_profile;

    const bool batteryOk = sonometri_poc::kIna219MeasuresBattery && g_ina219_ready && g_bus_voltage_v > 0.5f;
    const int  batteryPct = batteryOk ? estimateBatteryPct(g_bus_voltage_v) : -1;
    char locOled[24]{};
    formatOledLocationIndicator(locOled, sizeof(locOled));
    const bool hasLoc = g_gps_fix || (g_verified_location.length() > 0) || g_loc_has_coords;
    const uint8_t dotStep = static_cast<uint8_t>((millis() / 1000u) % 3u);
    const bool mlEnabled = g_tinyml_enabled.load(std::memory_order_relaxed);
    const bool minReady  = (g_sonometri_display.sequence != 0);
    const int  wifiRssi  = (WiFi.status() == WL_CONNECTED) ? static_cast<int>(WiFi.RSSI()) : 0;
    g_oled.renderSonometriMinute(measured, dispLa, dispLz, dispBands,
        clock, pageMode, batteryOk, hasLoc, dispDom,
        g_sono_measure_phase.load(std::memory_order_relaxed),
        g_node_id.c_str(), locOled[0] ? locOled : nullptr, dotStep,
        dispCls.label, dispCls.confidence_pct, dispCls.model_loaded,
        mlEnabled, minReady,
        g_sonometri_display.laeq_db, g_sonometri_display.lzeq_db, g_sonometri_display.dominant_hz,
        g_meter.isHpfOrder5Enabled(),
        g_cloud_tx_ok, g_cloud_pending.load(std::memory_order_relaxed), wifiRssi,
        g_bus_voltage_v, batteryPct,
        dispChar.valid ? dispChar.freq_label : "BROADBAND",
        dispChar.valid ? dispChar.time_label : "STEADY",
        dispChar.valid && dispChar.tonal_detected,
        dispChar.valid ? dispChar.tone_prom_db : 0.0f,
        dispChar.valid ? dispChar.lz_minus_la_db : (dispLz - dispLa),
        dispChar.valid ? dispChar.lafmax_minus_laeq_db : 0.0f,
        dispChar.valid ? dispChar.l10_minus_l90_db : 0.0f,
        secToNextMin);
    if (!g_oled.ready()) g_oled_ready = false;
}

static void setTinyMlEnabled(bool en, bool persist = true) {
    g_tinyml_enabled.store(en, std::memory_order_relaxed);
    if (persist) {
        Preferences prefs;
        if (prefs.begin("suara_meta", false)) {
            prefs.putBool("tinyml_en", en);
            prefs.end();
        }
    }
    Serial.printf("[TINYML] Mode = %s (OLED 40..59s: %s)\n",
                  en ? "ON" : "OFF",
                  en ? "Sound Classifier" : "Freq & Time Characteristics");
#if ARDUINO_USB_CDC_ON_BOOT
    Serial0.printf("[TINYML] Mode = %s (OLED 40..59s: %s)\n",
                   en ? "ON" : "OFF",
                   en ? "Sound Classifier" : "Freq & Time Characteristics");
#endif
#if SUARA_ENABLE_OLED
    if (g_oled_ready && g_oled_enabled) refreshOledDisplay();
#endif
}

static bool appendMinuteCsv(const char* path, const char* header, const char* row) {
    // 24/7 Field Safety Guard: auto-rotate CSV when LittleFS reaches 88% capacity so logging never stalls
    const size_t fsTotal = LittleFS.totalBytes();
    const size_t fsUsed  = LittleFS.usedBytes();
    if (fsTotal > 0u && fsUsed >= (fsTotal * 88u) / 100u) {
        if (LittleFS.exists("/sonometri_b200_prev.csv")) {
            LittleFS.remove("/sonometri_b200_prev.csv");
        }
        if (LittleFS.exists(path)) {
            if (LittleFS.usedBytes() >= (fsTotal * 80u) / 100u) {
                LittleFS.remove(path); // Free full space if still >80% after removing prev archive
            } else {
                LittleFS.rename(path, "/sonometri_b200_prev.csv");
            }
        }
    }
    // Auto-rotate CSV if schema header changed (e.g. upgraded with acoustic characteristics columns)
    if (LittleFS.exists(path)) {
        File chk = LittleFS.open(path, FILE_READ);
        if (chk) {
            String firstLine = chk.readStringUntil('\n');
            firstLine.trim();
            chk.close();
            if (firstLine.length() > 0 && firstLine != header) {
                LittleFS.remove("/sonometri_b200_prev.csv");
                LittleFS.rename(path, "/sonometri_b200_prev.csv");
            }
        }
    }
    File file = LittleFS.open(path, FILE_APPEND);
    if (!file) return false;
    const bool headerOk = file.size() > 0u || file.println(header) >= strlen(header) + 1u;
    const bool saved = headerOk && file.println(row) >= strlen(row) + 1u;
    file.flush();
    file.close();
    return saved;
}

static bool isSafePreviewUrl(const String& url) {
    if (url.length() < 12) return false;
    String lower = url;
    lower.toLowerCase();
    // Hard-block production sonometri.vercel.app!
    if (lower.indexOf("://sonometri.vercel.app") >= 0) return false;
    if (!lower.endsWith("/api/minute")) return false;
    return lower.startsWith("https://") || lower.startsWith("http://127.") ||
           lower.startsWith("http://192.168.") || lower.startsWith("http://10.") ||
           lower.startsWith("http://172.");
}

static uint32_t countPendingPreviewRecordsLocked() {
    File f = LittleFS.open(kSonometriPreviewQueue, FILE_READ);
    if (!f) return 0;
    uint32_t cnt = 0;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() > 2) ++cnt;
    }
    f.close();
    return cnt;
}

static void enqueuePreviewRecord(const sonometri_poc::MinuteRecord& r) {
    if (!isSafePreviewUrl(g_preview_url)) return;
    char jsonBuf[1024]{};
    if (!sonometri_poc::formatPreviewJson(
            r, jsonBuf, sizeof(jsonBuf), g_node_id.c_str(),
            g_verified_location.c_str(), g_loc_has_coords, g_loc_lat, g_loc_lon)) {
        return;
    }
    if (g_queue_mtx && xSemaphoreTake(g_queue_mtx, pdMS_TO_TICKS(100)) == pdTRUE) {
        File f = LittleFS.open(kSonometriPreviewQueue, FILE_APPEND);
        if (f) {
            f.println(jsonBuf);
            f.flush();
            f.close();
            g_preview_pending.store(countPendingPreviewRecordsLocked(), std::memory_order_relaxed);
        }
        xSemaphoreGive(g_queue_mtx);
    }
}

static bool popFirstPendingPreviewRecordLocked() {
    File src = LittleFS.open(kSonometriPreviewQueue, FILE_READ);
    if (!src) return false;
    String rest;
    bool skippedFirst = false;
    uint32_t rem = 0;
    while (src.available()) {
        String line = src.readStringUntil('\n');
        line.trim();
        if (line.length() <= 2) continue;
        if (!skippedFirst) {
            skippedFirst = true;
            continue;
        }
        rest += line;
        rest += '\n';
        ++rem;
    }
    src.close();
    File dst = LittleFS.open(kSonometriPreviewQueue, FILE_WRITE);
    if (!dst) return false;
    if (rest.length() > 0) dst.print(rest);
    dst.flush();
    dst.close();
    g_preview_pending.store(rem, std::memory_order_relaxed);
    return true;
}

static void previewAckUplinkTask(void* /*arg*/) {
    WiFiClientSecure* tls = new WiFiClientSecure();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        if (WiFi.status() != WL_CONNECTED || !isSafePreviewUrl(g_preview_url) || g_preview_token.length() == 0) {
            continue;
        }
        String firstLine;
        if (g_queue_mtx && xSemaphoreTake(g_queue_mtx, pdMS_TO_TICKS(100)) == pdTRUE) {
            File f = LittleFS.open(kSonometriPreviewQueue, FILE_READ);
            if (f) {
                while (f.available()) {
                    String line = f.readStringUntil('\n');
                    line.trim();
                    if (line.length() > 2) { firstLine = line; break; }
                }
                f.close();
            }
            xSemaphoreGive(g_queue_mtx);
        }
        if (firstLine.length() <= 2) continue;

        // Extract record_id from pending JSON line for strict ACK matching
        String recId = "";
        int idIdx = firstLine.indexOf("\"record_id\":\"");
        if (idIdx >= 0) {
            int valStart = idIdx + 13;
            int valEnd = firstLine.indexOf('"', valStart);
            if (valEnd > valStart) recId = firstLine.substring(valStart, valEnd);
        }
        if (recId.length() == 0) continue;

        HTTPClient http;
        http.setConnectTimeout(6000);
        http.setTimeout(8000);
        bool begun = false;
        if (g_preview_url.startsWith("https://")) {
            tls->setInsecure();
            tls->setHandshakeTimeout(10);
            tls->setTimeout(8);
            begun = http.begin(*tls, g_preview_url);
        } else {
            begun = http.begin(g_preview_url);
        }
        if (!begun) continue;

        http.addHeader("Content-Type", "application/json");
        http.addHeader("Authorization", "Bearer " + g_preview_token);
        const int code = http.POST(firstLine);
        const String resp = (code > 0) ? http.getString() : "";
        http.end();

        // Mark "terkirim" ONLY when server returns 200/201 AND application ACK matches exact record_id!
        if ((code == 200 || code == 201) && sonometri_poc::responseMatchesAck(resp.c_str(), recId.c_str())) {
            if (g_queue_mtx && xSemaphoreTake(g_queue_mtx, pdMS_TO_TICKS(150)) == pdTRUE) {
                popFirstPendingPreviewRecordLocked();
                xSemaphoreGive(g_queue_mtx);
            }
            g_preview_acked.fetch_add(1, std::memory_order_relaxed);
            Serial.printf("SONO_PREVIEW_ACK status=terkirim http=%d record_id=%s resp=%s\n",
                          code, recId.c_str(), resp.c_str());
        } else {
            Serial.printf("SONO_PREVIEW_RETRY http=%d record_id=%s pending=%lu\n",
                          code, recId.c_str(),
                          static_cast<unsigned long>(g_preview_pending.load(std::memory_order_relaxed)));
        }
    }
}

static QueueHandle_t g_sonometri_cloud_queue = nullptr;
static constexpr char kSonometriVercelIngestUrl[] = "https://sonometri.vercel.app/api/ingest";
static constexpr char kSonometriCloudQueue[] = "/sonometri_cloud_pending.jsonl";
static constexpr uint32_t kMaxCloudPendingLines = 180u;  // 3 hours persistent offline buffer in Flash

// Cached nearby Wi-Fi BSSIDs for Wi-Fi Positioning System (WPS) without external GPS
struct WifiApSample {
    char bssid[18];
    char ssid[33];
    int8_t rssi;
    uint8_t ch;
};
static constexpr size_t kMaxWifiAps = 8;
static WifiApSample g_wifi_aps[kMaxWifiAps]{};
static size_t g_wifi_ap_count = 0;

static uint32_t countPendingCloudRecordsLocked() {
    File f = LittleFS.open(kSonometriCloudQueue, FILE_READ);
    if (!f) return 0;
    uint32_t cnt = 0;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (line.length() > 2) ++cnt;
    }
    f.close();
    return cnt;
}

static bool popFirstPendingCloudRecordLocked() {
    File src = LittleFS.open(kSonometriCloudQueue, FILE_READ);
    if (!src) {
        g_cloud_pending.store(0, std::memory_order_relaxed);
        return false;
    }
    String rest;
    bool skippedFirst = false;
    uint32_t rem = 0;
    while (src.available()) {
        String line = src.readStringUntil('\n');
        line.trim();
        if (line.length() <= 2) continue;
        if (!skippedFirst) {
            skippedFirst = true;
            continue;
        }
        rest += line;
        rest += '\n';
        ++rem;
    }
    src.close();
    File dst = LittleFS.open(kSonometriCloudQueue, FILE_WRITE);
    if (!dst) return false;
    if (rest.length() > 0) dst.print(rest);
    dst.flush();
    dst.close();
    g_cloud_pending.store(rem, std::memory_order_relaxed);
    return true;
}

static const char* cloudDeviceIdForNode(const String& nodeId) {
    if (nodeId == "Node-2" || nodeId == "NODE_2") return "sonometri-rpi4-01";
    if (nodeId == "Node-3" || nodeId == "NODE_3") return "sonometri-esp32s3-03";
    return "sonometri-esp32s3-01";
}

static const char* cloudSourceModeForNode(const String& nodeId) {
    if (nodeId == "Node-2" || nodeId == "NODE_2") return "2_esp32s3";
    if (nodeId == "Node-3" || nodeId == "NODE_3") return "3_esp32s3";
    return "1_esp32s3";
}

// Stagger cloud uploads across the 3 nodes (Node-1: +1s, Node-2: +4s, Node-3: +7s after UTC :00)
// to prevent concurrent TLS/Neon bursts while staying well inside B200 <=60s latency spec.
static int cloudStaggerSecForNode(const String& nodeId) {
    if (nodeId == "Node-2" || nodeId == "NODE_2") return 4;
    if (nodeId == "Node-3" || nodeId == "NODE_3") return 7;
    return 1;
}

static String buildSonometriCloudPayload(const sonometri_poc::MinuteRecord& r) {
    char startIso[24]{};
    if (!sonometri_poc::formatStartTimestamp(r, startIso, sizeof(startIso))) return "";
    const char* devId = cloudDeviceIdForNode(g_node_id);
    const char* srcMode = cloudSourceModeForNode(g_node_id);
    String body;
    body.reserve(1600);
    char hdr[420];
    snprintf(hdr, sizeof(hdr),
             "{\"device_id\":\"%s\",\"seq\":%lu,\"recorded_at\":\"%s\","
             "\"laeq_db\":%.2f,\"lceq_db\":%.2f,\"lzeq_db\":%.2f,"
             "\"laf_max_db\":%.2f,\"lc_peak_db\":%.2f,"
             "\"l10_db\":%.2f,\"l90_db\":%.2f,"
             "\"dom_hz\":%.1f,\"sram_free\":%lu,\"psram_free\":%lu,"
             "\"rssi\":%d,\"oled_ok\":%s,\"source_mode\":\"%s\",\"oct31\":[",
             devId,
             static_cast<unsigned long>(r.sequence),
             startIso,
             r.laeq_db, r.lzeq_db, r.lzeq_db,
             (isfinite(r.laf_max_db) && r.laf_max_db > -110.0f) ? r.laf_max_db : r.laeq_db, r.lzeq_db,
             r.l10_db, r.l90_db,
             r.dominant_hz,
             static_cast<unsigned long>(ESP.getFreeHeap()),
             static_cast<unsigned long>(ESP.getFreePsram()),
             static_cast<int>(WiFi.RSSI()),
             g_oled_ready ? "true" : "false",
             srcMode);
    body += hdr;
    float oct31[31]{};
    for (size_t j = 0; j < 5; ++j) oct31[j] = r.outside_core_db[j];
    for (size_t j = 0; j < 22; ++j) oct31[5u + j] = r.band_db[j];
    for (size_t j = 0; j < 4; ++j) oct31[27u + j] = r.outside_core_db[5u + j];
    for (size_t i = 0; i < 31; ++i) {
        if (i > 0) body += ',';
        char nb[16];
        snprintf(nb, sizeof(nb), "%.1f", oct31[i]);
        body += nb;
    }
    body += ']';
    {
        char charBuf[192];
        snprintf(charBuf, sizeof(charBuf),
                 ",\"lzeq_minus_laeq_db\":%.2f,\"lafmax_minus_laeq_db\":%.2f,\"l10_minus_l90_db\":%.2f,"
                 "\"freq_characteristics\":\"%s\",\"time_characteristics\":\"%s\"",
                 r.lzeq_minus_laeq_db, r.lafmax_minus_laeq_db, r.l10_minus_l90_db,
                 r.freq_characteristics[0] ? r.freq_characteristics : "BROADBAND",
                 r.time_characteristics[0] ? r.time_characteristics : "STEADY");
        body += charBuf;
    }
    if (g_gps_fix) {
        char gpsBuf[160];
        snprintf(gpsBuf, sizeof(gpsBuf),
                 ",\"geo_lat\":%.5f,\"geo_lon\":%.5f,\"geo_source\":\"GPS u-blox Hardware\",\"geo_accuracy_m\":5",
                 g_gps_lat, g_gps_lon);
        body += gpsBuf;
    } else if (g_loc_has_coords) {
        char locBuf[192];
        snprintf(locBuf, sizeof(locBuf),
                 ",\"geo_lat\":%.5f,\"geo_lon\":%.5f,\"geo_city\":\"%s\",\"geo_source\":\"Verified Node Location\",\"geo_accuracy_m\":10",
                 g_loc_lat, g_loc_lon, g_verified_location.c_str());
        body += locBuf;
    }
    if (g_wifi_ap_count > 0) {
        body += ",\"wifi_aps\":[";
        for (size_t i = 0; i < g_wifi_ap_count; ++i) {
            if (i > 0) body += ',';
            char ab[112];
            snprintf(ab, sizeof(ab), "{\"bssid\":\"%s\",\"rssi\":%d,\"ch\":%u,\"ssid\":\"%s\"}",
                     g_wifi_aps[i].bssid, static_cast<int>(g_wifi_aps[i].rssi),
                     static_cast<unsigned>(g_wifi_aps[i].ch), g_wifi_aps[i].ssid);
            body += ab;
        }
        body += ']';
    }
    body += '}';
    return body;
}

static void enqueueCloudRecordPersistent(const sonometri_poc::MinuteRecord& r) {
    const String body = buildSonometriCloudPayload(r);
    if (body.length() <= 2) return;
    if (g_queue_mtx && xSemaphoreTake(g_queue_mtx, pdMS_TO_TICKS(150)) == pdTRUE) {
        if (countPendingCloudRecordsLocked() >= kMaxCloudPendingLines) {
            popFirstPendingCloudRecordLocked();
        }
        File f = LittleFS.open(kSonometriCloudQueue, FILE_APPEND);
        if (f) {
            f.println(body);
            f.flush();
            f.close();
            g_cloud_pending.store(countPendingCloudRecordsLocked(), std::memory_order_relaxed);
        }
        xSemaphoreGive(g_queue_mtx);
    }
}

// [FLOWCHART 2 - LOCAL STORAGE, OLED, & CLOUD ENQUEUE] (Core 1)
// Step 6: Simpan data 60 detik ke CSV lokal, tampilkan ke OLED, dan antrekan persisten ke Flash
static void dspStep6_SaveLocalAndDisplayOled() {
    sonometri_poc::MinuteRecord r{};
    while (g_sonometri_minutes && xQueueReceive(g_sonometri_minutes, &r, 0) == pdTRUE) {
        g_sonometri_display = r;
        if (sonometri_poc::kIna219MeasuresBattery && g_ina219_ready && g_bus_voltage_v > 0.5f) {
            r.battery_voltage_valid = true;
            r.battery_voltage_v = g_bus_voltage_v;
        }
        enqueueCloudRecordPersistent(r);
        char locCsvBuf[120]{};
        const char* csvLoc = g_verified_location.c_str();
        if (g_gps_fix) {
            if (g_verified_location.length() > 0) {
                snprintf(locCsvBuf, sizeof(locCsvBuf), "%s (%.5f,%.5f)", g_verified_location.c_str(), g_gps_lat, g_gps_lon);
            } else {
                snprintf(locCsvBuf, sizeof(locCsvBuf), "%.5f,%.5f", g_gps_lat, g_gps_lon);
            }
            csvLoc = locCsvBuf;
        } else if (g_loc_has_coords) {
            if (g_verified_location.length() > 0) {
                snprintf(locCsvBuf, sizeof(locCsvBuf), "%s (%.5f,%.5f)", g_verified_location.c_str(), g_loc_lat, g_loc_lon);
            } else {
                snprintf(locCsvBuf, sizeof(locCsvBuf), "%.5f,%.5f", g_loc_lat, g_loc_lon);
            }
            csvLoc = locCsvBuf;
        }
        char row[640];
        if (!sonometri_poc::formatCsv(r, row, sizeof(row), false, g_node_id.c_str(), csvLoc)) {
            Serial.printf("SONO_LOCAL seq=%lu end_uptime_us=%llu timestamp_unsynced\n",
                          static_cast<unsigned long>(r.sequence), static_cast<unsigned long long>(r.end_uptime_us));
            continue;
        }
        const bool saved = appendMinuteCsv(kSonometriCsv, sonometri_poc::kCsvHeader, row);
        if (saved) {
            g_sono_saved.fetch_add(1, std::memory_order_relaxed);
            enqueuePreviewRecord(r);
        }
        char endUtc[32]{};
        sonometri_poc::formatUtc(r.interval_end_ms, endUtc, sizeof(endUtc), true);
        char line[900];
        snprintf(line, sizeof(line),
                      "SONO_LOCAL seq=%lu end_uptime_us=%llu csv_saved=%u end_utc=%s boundary_error_us=%ld raw_rms_dbfs=%.2f clips=%lu slot=%c cal_off=%.2f user_cal=%d csv=%s",
                      static_cast<unsigned long>(r.sequence), static_cast<unsigned long long>(r.end_uptime_us),
                      static_cast<unsigned>(saved), endUtc, static_cast<long>(r.boundary_error_us), r.raw_rms_dbfs,
                      static_cast<unsigned long>(r.clip_count), r.mic_slot, r.calibration_offset_db,
                      static_cast<int>(r.user_calibrated), row);
        Serial.println(line);
#if ARDUINO_USB_CDC_ON_BOOT
        Serial0.println(line);
#endif
    }
}

// [FLOWCHART 1 - REAL-TIME I2S ACQUISITION, 31-BAND DSP, & 10s/60s AGGREGATION] (Core 1, Pri 6)
static void audioDspTask(void* /*arg*/) {
    static int32_t dma_stereo[1024]; // 512 stereo pairs (L, R)
    constexpr size_t kDspBlock = 1000u;
    static_assert(suara_dsp::kSampleRateHz % kDspBlock == 0u, "A one-second window must contain whole DSP blocks");
    static int32_t mono_buf[kDspBlock];
    size_t mono_fill = 0;
    constexpr uint32_t kLiveWindowSec = 2u; // 2 detik = 96.000 sampel (30 jendela = 60 detik eksak)
    constexpr uint32_t kLiveWindowSamples = suara_dsp::kSampleRateHz * kLiveWindowSec;
    constexpr uint32_t kWindowsPer10s     = 10u / kLiveWindowSec; // 5 jendela = 10 detik (480.000 sampel) untuk OLED
    constexpr uint32_t kWindowsPerMinute  = 60u / kLiveWindowSec;
    uint32_t octave_windows = 0;
    uint32_t oled10s_windows = 0;
    uint32_t octave_seq = 0;
    size_t prev_dom_band = 17u; // Default awal 1000 Hz (indeks 17 pada 31 pita 20..20000 Hz)
    bool has_prev_dom = false;
    double minute_a_energy = 0.0, minute_z_energy = 0.0, minute_raw_energy = 0.0;
    double minute_band_energy[oct31::kNumBands] = {};
    double oled10s_band_energy[oct31::kNumBands] = {};
    uint32_t minute_clips = 0;
    uint32_t minute_queue_drops = 0;
    float last_octave_db[oct31::kNumBands]{};
    float win_octave_db[oct31::kNumBands]{};
    int locked_slot = 1; // Hardware wired L/R=VDD (Right slot=1); auto-detect ignores tri-state floating slot!
    uint32_t samples_in_win = 0;
    uint32_t blocks_since_spec = 0;
    int64_t utc_start_target = 0, utc_end_target = 0, last_saved_end = 0;
    int64_t old_wall_offset = 0;
    auto discardMinute = [&]() {
        mono_fill = samples_in_win = octave_windows = oled10s_windows = blocks_since_spec = 0;
        has_prev_dom = false;
        minute_a_energy = minute_z_energy = minute_raw_energy = 0.0;
        for (size_t b = 0; b < oct31::kNumBands; ++b) {
            minute_band_energy[b] = 0.0;
            oled10s_band_energy[b] = 0.0;
        }
        minute_clips = 0;
        g_meter.finalizeWindow();
        g_meter.resetMinuteTimeStats();
        float discarded[oct31::kNumBands]{};
        g_meter.finishOctaveWindow(discarded);
        utc_start_target = utc_end_target = 0;
        g_sono_minute_frames.store(0, std::memory_order_relaxed);
        g_sono_measure_phase.store(0, std::memory_order_relaxed);
    };

    while (true) {
        if (!g_mic_ready || !g_i2s_rx) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        size_t bytes_read = 0;
        if (i2s_channel_read(g_i2s_rx, dma_stereo, sizeof(dma_stereo), &bytes_read, pdMS_TO_TICKS(100)) == ESP_OK &&
            bytes_read > 0) {
            g_sono_rx_frames.fetch_add(bytes_read / (2u * sizeof(int32_t)), std::memory_order_relaxed);
            const int64_t readEndMono = esp_timer_get_time();
            struct timeval now{};
            gettimeofday(&now, nullptr);
            const int64_t readEndUtc = static_cast<int64_t>(now.tv_sec) * 1000000 + now.tv_usec;
            const int64_t wallOffset = readEndUtc - readEndMono;
            if (g_sono_i2s_overrun.exchange(false, std::memory_order_relaxed)) {
                // Keep accumulating continuously (320 ms ring prevents drops; never skip a whole minute on a brief Flash stall)
                if (utc_end_target) Serial.println("SONO_WARN DMA_OVERFLOW_CONTINUED");
            }
            if (!g_sono_ntp_ready.load(std::memory_order_relaxed) ||
                readEndUtc < sonometri_poc::kValidUtcUs) {
                if (utc_start_target || utc_end_target) discardMinute();
                old_wall_offset = 0;
                g_sono_measure_phase.store(1, std::memory_order_relaxed);
                continue;
            }
            if (old_wall_offset && llabs(wallOffset - old_wall_offset) > 5000000LL) {
                // Only reset if wall clock jumped by >5 seconds (e.g. initial coarse NTP step), never on minor NTP slews
                discardMinute();
            }
            old_wall_offset = wallOffset;
            const size_t n_pairs = bytes_read / (2u * sizeof(int32_t));
            const int64_t firstUtc = readEndUtc - static_cast<int64_t>(n_pairs) * 1000000 / suara_dsp::kSampleRateHz;
            uint32_t nz_l = 0, nz_r = 0;
            uint32_t real_l = 0, real_r = 0;
            for (size_t i = 0; i < n_pairs; ++i) {
                const int32_t vl = dma_stereo[i * 2u] >> 8;
                const int32_t vr = dma_stereo[i * 2u + 1u] >> 8;
                if (vl != 0 && vl != -1) ++nz_l;
                if (vr != 0 && vr != -1) ++nz_r;
                const uint32_t bl = static_cast<uint32_t>(vl) & 0xFFu;
                const uint32_t br = static_cast<uint32_t>(vr) & 0xFFu;
                if (bl != 0x00u && bl != 0xFFu) ++real_l;
                if (br != 0x00u && br != 0xFFu) ++real_r;
                if (i < 8u) { g_dbg_raw_l[i] = vl; g_dbg_raw_r[i] = vr; }
            }
            g_dbg_nz_l = nz_l;
            g_dbg_nz_r = nz_r;
            // Distinguish real 24-bit INMP441 audio (active LSB noise) from tri-state floating slot (0x00/0xFF tails)
            if (real_r > 256u && real_l < 64u) {
                locked_slot = 1;
            } else if (real_l > 256u && real_r < 16u) {
                locked_slot = 0;
            }
            g_dbg_slot = (locked_slot == 1) ? 'R' : 'L';
            const size_t slot_off = (locked_slot == 1) ? 1u : 0u;
            size_t firstPair = 0;
            if (!utc_end_target) {
                g_sono_measure_phase.store(2, std::memory_order_relaxed);
                if (!utc_start_target || firstUtc > utc_start_target + sonometri_poc::kBoundaryMaxErrorUs)
                    utc_start_target = sonometri_poc::nextMinute(readEndUtc);
                firstPair = sonometri_poc::framesBefore(utc_start_target, firstUtc, n_pairs, suara_dsp::kSampleRateHz);
                if (firstPair == n_pairs) continue;
                utc_end_target = utc_start_target + sonometri_poc::kUtcMinuteUs;
                g_meter.resetMinuteTimeStats();
                g_sono_measure_phase.store(3, std::memory_order_relaxed);
            }
            static uint32_t s_sim_phase = 0u;
            for (size_t i = firstPair; i < n_pairs; ++i) {
                mono_buf[mono_fill++] = dma_stereo[i * 2u + slot_off];
                if (mono_fill < kDspBlock) continue;
                const uint8_t simMode = g_sim_mode.load(std::memory_order_relaxed);
                if (simMode != 0u) {
                    generateSimI2sBlock(simMode, mono_buf, kDspBlock, s_sim_phase);
                }
                g_meter.processI2sBlock(mono_buf, kDspBlock);
                mono_fill = 0;
                samples_in_win += kDspBlock;
                // Pure Time-Domain DSP: setiap 2 detik (96.000 sampel) hitung Leq 31 pita, LAeq/LZeq 2s, dom_hz, dan klasifikasi suara
                (void)blocks_since_spec;

            if (samples_in_win >= kLiveWindowSamples) {
                // Jendela 2 detik eksak = 96.000 sampel (terkalibrasi Layer1po + Layer2 + mitigasi daya EMI OLED 315 Hz)
                g_meter.finishOctaveWindow(win_octave_db);
                suara_cal::calSubtractOled315HzEmi(win_octave_db, g_oled_ready && g_oled_enabled && (simMode == 0u));
                float win_laeq_db = 0.0f, win_lzeq_db = 0.0f;
                g_meter.dspStep5_ComputeLeqFromBands(win_octave_db, win_laeq_db, win_lzeq_db);

                // Deteksi frekuensi dominan setiap 2 detik pada seluruh 31 pita (20 Hz .. 20000 Hz) mengikuti nama band Hz
                size_t bestBand = 0;
                float bestDbZ = win_octave_db[0];
                for (size_t b = 1; b < oct31::kNumBands; ++b) {
                    if (win_octave_db[b] > bestDbZ) {
                        bestDbZ = win_octave_db[b];
                        bestBand = b;
                    }
                }
                if (has_prev_dom && prev_dom_band < oct31::kNumBands && bestBand != prev_dom_band) {
                    const float prevDbZ = win_octave_db[prev_dom_band];
                    if (bestDbZ < prevDbZ + 1.0f) {
                        bestBand = prev_dom_band;
                    }
                }
                prev_dom_band = bestBand;
                has_prev_dom = true;
                const float win_dom_hz = (win_octave_db[bestBand] > -100.0f)
                    ? suara_dsp::kOctave31CentersHz[bestBand]
                    : 0.0f;

                // Akumulasi energi linear tiap pita untuk snapshot OLED 10 detik (5 x 2s) dan rekap 60 detik (30 x 2s)
                for (size_t b = 0; b < oct31::kNumBands; ++b) {
                    const double lin_e = pow(10.0, static_cast<double>(win_octave_db[b]) / 10.0);
                    oled10s_band_energy[b] += lin_e;
                    minute_band_energy[b]  += lin_e;
                }
                ++oled10s_windows;
                ++octave_windows;

                // Setiap 10 detik (5 x 96.000 = 480.000 sampel), perbarui snapshot statis untuk OLED
                Oled10sSnapshot newOled10s{};
                bool oled10sReady = false;
                if (oled10s_windows >= kWindowsPer10s) {
                    float oct10s[oct31::kNumBands]{};
                    for (size_t b = 0; b < oct31::kNumBands; ++b) {
                        oct10s[b] = static_cast<float>(10.0 * log10((oled10s_band_energy[b] / static_cast<double>(oled10s_windows)) + 1e-18));
                        oled10s_band_energy[b] = 0.0;
                    }
                    oled10s_windows = 0;
                    g_meter.dspStep5_ComputeLeqFromBands(oct10s, newOled10s.laeq_db, newOled10s.lzeq_db);
                    memcpy(newOled10s.band_db, oct10s + 5u, sizeof(newOled10s.band_db));
                    size_t best10 = 0;
                    float bestDb10 = oct10s[0];
                    for (size_t b = 1; b < oct31::kNumBands; ++b) {
                        if (oct10s[b] > bestDb10) {
                            bestDb10 = oct10s[b];
                            best10 = b;
                        }
                    }
                    newOled10s.dominant_hz = (bestDb10 > -100.0f)
                        ? suara_dsp::kOctave31CentersHz[best10]
                        : 0.0f;
                    // Concept C: Zero-Heat Acoustic Physics Profiler (Frequency Char + Time Char)
                    float l10_10s = 0.0f, l90_10s = 0.0f, lafmax_minus_laeq = 0.0f;
                    g_meter.computeRecent10sTimeStats(l10_10s, l90_10s, lafmax_minus_laeq);
                    suara_dsp::computeAcousticCharProfile(
                        oct10s,
                        newOled10s.laeq_db,
                        newOled10s.lzeq_db,
                        lafmax_minus_laeq,
                        l10_10s - l90_10s,
                        newOled10s.char_profile);
                    if (g_tinyml_enabled.load(std::memory_order_relaxed)) {
                        suara_tinyml::TinyMlInputFrame ml10In{};
                        memcpy(ml10In.oct31_db, oct10s, sizeof(ml10In.oct31_db));
                        ml10In.laeq_2s_db  = newOled10s.laeq_db;
                        ml10In.lzeq_2s_db  = newOled10s.lzeq_db;
                        ml10In.dominant_hz = newOled10s.dominant_hz;
                        suara_tinyml::dspStep7_ClassifySoundTinyMl(ml10In, newOled10s.sound_class);
                    }
                    newOled10s.valid = true;
                    oled10sReady = true;
                }

                auto snap = g_meter.finalizeWindow();
                snap.laeq_1s_db  = win_laeq_db;
                snap.lzeq_1s_db  = win_lzeq_db;
                snap.dominant_hz = win_dom_hz;

                // Step 7: Klasifikasi jenis suara berbasis fitur DSP murni (hanya jalan jika TinyML ON)
                suara_tinyml::TinyMlResult mlOut{};
                if (g_tinyml_enabled.load(std::memory_order_relaxed)) {
                    suara_tinyml::TinyMlInputFrame mlIn{};
                    memcpy(mlIn.oct31_db, win_octave_db, sizeof(mlIn.oct31_db));
                    mlIn.laeq_2s_db  = win_laeq_db;
                    mlIn.lzeq_2s_db  = win_lzeq_db;
                    mlIn.dominant_hz = win_dom_hz;
                    mlIn.lf_ratio_db = snap.lf_ratio_db;
                    mlIn.crest_db    = snap.crest_db;
                    suara_tinyml::dspStep7_ClassifySoundTinyMl(mlIn, mlOut);
                }

                g_sono_minute_frames.store(octave_windows * kLiveWindowSamples, std::memory_order_relaxed);
                minute_a_energy += pow(10.0, snap.laeq_1s_db / 10.0);
                minute_z_energy += pow(10.0, snap.lzeq_1s_db / 10.0);
                minute_raw_energy += snap.raw_sum_norm2;
                minute_clips += snap.clip_count;
                if (octave_windows == kWindowsPerMinute) {
                    for (size_t b = 0; b < oct31::kNumBands; ++b) {
                        last_octave_db[b] = static_cast<float>(10.0 * log10((minute_band_energy[b] / static_cast<double>(kWindowsPerMinute)) + 1e-18));
                        minute_band_energy[b] = 0.0;
                    }
                    ++octave_seq;
                    octave_windows = 0;
                    g_sono_minute_frames.store(0, std::memory_order_relaxed);
                    sonometri_poc::MinuteRecord r{};
                    r.end_uptime_us = static_cast<uint64_t>(readEndMono -
                        static_cast<int64_t>(n_pairs - i - 1u) * 1000000 / suara_dsp::kSampleRateHz);
                    const int64_t observedEnd = firstUtc + static_cast<int64_t>(i + 1u) * 1000000 / suara_dsp::kSampleRateHz;
                    int64_t emit_end_utc = utc_end_target;
                    int64_t error = observedEnd - emit_end_utc;
                    if (!sonometri_poc::nearBoundary(error)) {
                        emit_end_utc = ((observedEnd + 30000000LL) / 60000000LL) * 60000000LL;
                        error = observedEnd - emit_end_utc;
                    }
                    if (emit_end_utc <= last_saved_end) {
                        emit_end_utc = last_saved_end + sonometri_poc::kUtcMinuteUs;
                    }
                    r.interval_end_ms = emit_end_utc / 1000;
                    r.boundary_error_us = static_cast<int32_t>(error);
                    last_saved_end = emit_end_utc;
                    utc_end_target = emit_end_utc + sonometri_poc::kUtcMinuteUs;
                    r.sequence = octave_seq;
                    // Step 5: Hitung LAeq dan LZeq 60 detik langsung dari 31 pita terkalibrasi (Layer 1 + Layer 2)
                    g_meter.dspStep5_ComputeLeqFromBands(last_octave_db, r.laeq_db, r.lzeq_db);
                    r.raw_rms_dbfs = static_cast<float>(10.0 * log10(
                        minute_raw_energy / (60.0 * suara_dsp::kSampleRateHz) + 1e-24));
                    r.clip_count = minute_clips;
                    r.calibration_offset_db = snap.cal_offset_db;
                    r.user_calibrated = snap.user_calibrated;
                    r.mic_slot = locked_slot == 1 ? 'R' : 'L';
                    memcpy(r.band_db, last_octave_db + 5u, sizeof(r.band_db));
                    for (size_t j = 0; j < 5; ++j) r.outside_core_db[j] = last_octave_db[j];
                    for (size_t j = 5; j < 9; ++j) r.outside_core_db[j] = last_octave_db[22u + j];
                    // Deteksi frekuensi dominan 60 detik pada seluruh 31 pita (20 Hz .. 20000 Hz) mengikuti nama band Hz
                    size_t bestBand = 0;
                    float bestDbZ = last_octave_db[0];
                    for (size_t b = 1; b < oct31::kNumBands; ++b) {
                        if (last_octave_db[b] > bestDbZ) {
                            bestDbZ = last_octave_db[b];
                            bestBand = b;
                        }
                    }
                    r.dominant_hz = (bestDbZ > -100.0f)
                        ? suara_dsp::kOctave31CentersHz[bestBand]
                        : 0.0f;
                    // Compute exact 60-second Concept C characteristics (LZeq-LAeq, LAFmax-LAeq, L10-L90, Freq & Time Characteristics)
                    float min_l10 = 0.0f, min_l90 = 0.0f, min_peak_delta = 0.0f;
                    g_meter.finishMinuteTimeStats(min_l10, min_l90, min_peak_delta);
                    suara_dsp::AcousticCharProfile minChar{};
                    suara_dsp::computeAcousticCharProfile(
                        last_octave_db, r.laeq_db, r.lzeq_db,
                        min_peak_delta, min_l10 - min_l90, minChar);
                    r.laf_max_db           = r.laeq_db + minChar.lafmax_minus_laeq_db;
                    r.l10_db               = min_l10;
                    r.l90_db               = min_l90;
                    r.lzeq_minus_laeq_db   = minChar.lz_minus_la_db;
                    r.lafmax_minus_laeq_db = minChar.lafmax_minus_laeq_db;
                    r.l10_minus_l90_db     = minChar.l10_minus_l90_db;
                    r.tonal_freq_hz        = minChar.tonal_detected ? minChar.tonal_hz : 0.0f;
                    r.tonal_prominence_db  = minChar.tonal_detected ? minChar.tone_prom_db : 0.0f;
                    snprintf(r.freq_characteristics, sizeof(r.freq_characteristics), "%s", minChar.freq_label);
                    snprintf(r.time_characteristics, sizeof(r.time_characteristics), "%s", minChar.time_label);
                    snprintf(r.freq_char_type, sizeof(r.freq_char_type), "%s", minChar.freq_type);
                    snprintf(r.time_char_type, sizeof(r.time_char_type), "%s", minChar.time_type);
                    if (xSemaphoreTake(g_state_mtx, 0) == pdTRUE) {
                        g_live_dom_hz = r.dominant_hz;
                        for (size_t j = 0; j < oct31::kNumBands && j < suara_dsp::kNumOctave31; ++j) {
                            g_live_oct31[j] = last_octave_db[j];
                        }
                        g_live_octave_seq = octave_seq;
                        xSemaphoreGive(g_state_mtx);
                    }
                    minute_a_energy = minute_z_energy = minute_raw_energy = 0.0;
                    minute_clips = 0;
                    if (!g_sonometri_minutes || xQueueSend(g_sonometri_minutes, &r, 0) != pdTRUE) {
                        ++minute_queue_drops;
                        Serial.printf("SONO_QUEUE_DROP seq=%lu total=%lu\n", static_cast<unsigned long>(r.sequence),
                                      static_cast<unsigned long>(minute_queue_drops));
                    }
                }
                samples_in_win = 0;

                if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(20)) == pdTRUE) {
                    g_latest_ac = snap;
                    g_sound_class = mlOut;
                    if (oled10sReady) {
                        g_oled_10s = newOled10s;
                    }
                    g_live_dom_hz = win_dom_hz;
                    for (size_t j = 0; j < oct31::kNumBands && j < suara_dsp::kNumOctave31; ++j) {
                        g_live_oct31[j] = win_octave_db[j];
                    }

                    // Accumulate 1-minute energy + dominant frequency for local LittleFS storage
                    if (snap.valid) {
                        const double lin_a = pow(10.0, snap.laeq_1s_db / 10.0);
                        g_min_acc.sum_a_lin += lin_a;
                        g_min_acc.sum_c_lin += pow(10.0, snap.lceq_1s_db / 10.0);
                        g_min_acc.sum_z_lin += pow(10.0, snap.lzeq_1s_db / 10.0);
                        if (snap.laf_max_db > g_min_acc.max_laf) g_min_acc.max_laf = snap.laf_max_db;
                        if (snap.lc_peak_db > g_min_acc.max_lcpk) g_min_acc.max_lcpk = snap.lc_peak_db;
                        if (g_live_dom_hz > 15.0f && g_live_dom_hz < 22000.0f) {
                            g_min_acc.sum_dom_w += static_cast<double>(g_live_dom_hz) * lin_a;
                            g_min_acc.sum_dom_lin += lin_a;
                            g_min_acc.last_dom_hz = g_live_dom_hz;
                            if (snap.laeq_1s_db >= g_min_acc.peak_laeq_1s) {
                                g_min_acc.peak_laeq_1s = snap.laeq_1s_db;
                                g_min_acc.peak_dom_hz  = g_live_dom_hz;
                            }
                        }
                        g_min_acc.clips += snap.clip_count;
                        g_min_acc.secs++;
                    }
                    xSemaphoreGive(g_state_mtx);
                }
            }
            }
        } else if (utc_start_target || utc_end_target) {
            discardMinute();
        }
    }
}

// Core 1 Dedicated Spectral Analyzer Task (optional FFT diagnostic)
static void spectrumTask(void* /*arg*/) {
    float* local_snap = static_cast<float*>(
        heap_caps_calloc(suara_dsp::kFftSizeSpec, sizeof(float),
                         psramFound() ? (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : MALLOC_CAP_INTERNAL));
    float local_octave_db[oct31::kNumBands]{};
    uint32_t local_octave_seq = 0;
    int64_t local_minute_end_us = 0;

    while (true) {
        if (!g_fft_snap_ready || !local_snap || !g_fft_snap_buf) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        bool got = false;
        if (xSemaphoreTake(g_snap_mtx, pdMS_TO_TICKS(10)) == pdTRUE) {
            if (g_fft_snap_ready) {
                memcpy(local_snap, g_fft_snap_buf, suara_dsp::kFftSizeSpec * sizeof(float));
                memcpy(local_octave_db, g_octave_db_snap, sizeof(local_octave_db));
                local_octave_seq = g_octave_seq_snap;
                local_minute_end_us = g_fft_minute_end_us;
                g_fft_snap_ready = false;
                got = true;
            }
            xSemaphoreGive(g_snap_mtx);
        }
        if (got) {
            const uint64_t t0 = esp_timer_get_time();
            float dom_hz = 0.0f;
            float oct31[suara_dsp::kNumOctave31]{};
            float fft96[suara_dsp::kNumFftLogPts]{};
            float top3_hz[3]{}, top3_db[3]{};
            int8_t wave64[suara_dsp::kWavePoints]{};
            float rawHz = 0.0f, rawPower = 0.0f;
            g_meter.analyzeSnapshot(local_snap, local_octave_db, dom_hz, oct31, wave64, fft96, top3_hz, top3_db, &rawHz, &rawPower);
            g_fft_compute_us = static_cast<uint32_t>(esp_timer_get_time() - t0);

            if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(10)) == pdTRUE) {
                g_live_dom_hz = dom_hz;
                if (local_minute_end_us && rawHz > 0.0f && rawPower > 0.0f &&
                    (local_minute_end_us > g_peak_minute_end_us ||
                    (local_minute_end_us == g_peak_minute_end_us && rawPower > g_peak_power))) {
                    g_peak_minute_end_us = local_minute_end_us;
                    g_peak_frequency_hz = rawHz;
                    g_peak_power = rawPower;
                }
                if (local_octave_seq != g_live_octave_seq) {
                    memcpy(g_live_oct31, oct31, sizeof(oct31));
                    g_live_octave_seq = local_octave_seq;
                }
                memcpy(g_live_fft96, fft96, sizeof(fft96));
                memcpy(g_live_top3_hz, top3_hz, sizeof(top3_hz));
                memcpy(g_live_top3_db, top3_db, sizeof(top3_db));
                memcpy(g_live_wave64, wave64, sizeof(wave64));
                xSemaphoreGive(g_state_mtx);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(15));
    }
}

// Core 0 Vision and TinyML Inference Task (disabled when SUARA_ENABLE_CAMERA_CV = 0)
static void visionAiTask(void* /*arg*/) {
    while (true) {
        suara_dsp::AcousticSnapshot ac_copy{};
        if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(5)) == pdTRUE) {
            ac_copy = g_latest_ac;
            xSemaphoreGive(g_state_mtx);
        }

        const uint64_t t0 = esp_timer_get_time();
        suara_ai::AvNetV7Output ai_out{};

        if (g_cam_ready && !g_cam_sleeping) {
            camera_fb_t* fb = esp_camera_fb_get();
            if (fb) {
                const uint64_t t_inf0 = esp_timer_get_time();
                if (g_preview_jpg && fb->len > 0 && fb->len <= kMaxJpegBytes) {
                    if (xSemaphoreTake(g_cam_mtx, pdMS_TO_TICKS(5)) == pdTRUE) {
                        memcpy(g_preview_jpg, fb->buf, fb->len);
                        g_preview_jpg_len = fb->len;
                        g_cam_frame_seq++;
                        g_preview_ready = true;
                        xSemaphoreGive(g_cam_mtx);
                    }
                }
                // Ultra-lightweight HW-JPEG metadata + acoustic fusion (<0.2 ms CPU -> stays cool!)
                ai_out = g_avnet.infer(nullptr, 0, 0, ac_copy, t0);
                ai_out.inference_us = static_cast<uint32_t>(esp_timer_get_time() - t_inf0);
                esp_camera_fb_return(fb);
            } else {
                vTaskDelay(pdMS_TO_TICKS(5));
                continue;
            }
        } else {
            ai_out = g_avnet.infer(nullptr, 0, 0, ac_copy, t0);
            ai_out.inference_us = static_cast<uint32_t>(esp_timer_get_time() - t0);
            vTaskDelay(pdMS_TO_TICKS(50));
        }

        if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(5)) == pdTRUE) {
            g_latest_ai = ai_out;
            g_min_acc.cnt_moto  += ai_out.class_counts[suara_ai::kMotorcycle];
            g_min_acc.cnt_car   += ai_out.class_counts[suara_ai::kCar];
            g_min_acc.cnt_truck += ai_out.class_counts[suara_ai::kTruck];
            g_min_acc.cnt_heavy += ai_out.class_counts[suara_ai::kHeavyVehicle];
            xSemaphoreGive(g_state_mtx);
        }

        // Brief 5 ms sleep allows Core 0 WAITI idle -> dramatically lower temperature while keeping 25-30 FPS
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

// Port 81 Color MJPEG Stream Server
static esp_err_t mjpegStreamHandler(httpd_req_t* req) {
    static const char* kStreamContentType = "multipart/x-mixed-replace;boundary=suaraframe";
    static const char* kStreamBoundary    = "\r\n--suaraframe\r\n";
    static const char* kStreamPart        = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

    httpd_resp_set_type(req, kStreamContentType);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    uint8_t* local_jpg = static_cast<uint8_t*>(
        heap_caps_malloc(kMaxJpegBytes, psramFound() ? MALLOC_CAP_SPIRAM : MALLOC_CAP_INTERNAL));
    if (!local_jpg) {
        return ESP_ERR_NO_MEM;
    }

    uint32_t last_seq = 0;
    uint64_t last_tx_us = 0;
    char part_hdr[64];
    esp_err_t res = ESP_OK;

    while (res == ESP_OK) {
        if (!g_cam_ready || !g_preview_ready) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        uint32_t wait_ms = 0;
        while (g_cam_frame_seq == last_seq && wait_ms < 100) {
            vTaskDelay(pdMS_TO_TICKS(3));
            wait_ms += 3;
        }
        size_t jpg_len = 0;
        if (xSemaphoreTake(g_cam_mtx, pdMS_TO_TICKS(15)) != pdTRUE) {
            continue;
        }
        jpg_len = g_preview_jpg_len;
        if (jpg_len > 0 && jpg_len <= kMaxJpegBytes) {
            memcpy(local_jpg, g_preview_jpg, jpg_len);
        }
        last_seq = g_cam_frame_seq;
        xSemaphoreGive(g_cam_mtx);

        if (jpg_len == 0) continue;

        res = httpd_resp_send_chunk(req, kStreamBoundary, strlen(kStreamBoundary));
        if (res == ESP_OK) {
            const int hlen = snprintf(part_hdr, sizeof(part_hdr), kStreamPart, static_cast<unsigned>(jpg_len));
            res = httpd_resp_send_chunk(req, part_hdr, hlen);
        }
        if (res == ESP_OK) {
            res = httpd_resp_send_chunk(req, reinterpret_cast<const char*>(local_jpg), jpg_len);
        }

        const uint64_t now_us = esp_timer_get_time();
        if (last_tx_us > 0 && now_us > last_tx_us) {
            const float inst = 1e6f / static_cast<float>(now_us - last_tx_us);
            g_stream_fps = (g_stream_fps <= 0.0f) ? inst : (0.80f * g_stream_fps + 0.20f * inst);
        }
        last_tx_us = now_us;
    }

    free(local_jpg);
    g_stream_fps = 0.0f;
    return res;
}

static void startCameraStreamServer() {
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 81;
    cfg.ctrl_port   = 32769;
    cfg.max_open_sockets = 2;
    cfg.send_wait_timeout = 3;
    cfg.recv_wait_timeout = 3;
    cfg.lru_purge_enable = true;
    cfg.stack_size = 6144;
    cfg.core_id = 0;
    if (httpd_start(&g_stream_httpd, &cfg) == ESP_OK) {
        httpd_uri_t uri = {};
        uri.uri      = "/stream";
        uri.method   = HTTP_GET;
        uri.handler  = mjpegStreamHandler;
        uri.user_ctx = nullptr;
        httpd_register_uri_handler(g_stream_httpd, &uri);
        Serial.println("[CAM] Color MJPEG stream server started on port 81 (/stream)");
    }
}

// JSON Builders and Embedded Web Dashboard
static String buildStatusJson() {
    suara_dsp::AcousticSnapshot ac{};
    suara_ai::AvNetV7Output ai{};
    if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(20)) == pdTRUE) {
        ac = g_latest_ac;
        ai = g_latest_ai;
        xSemaphoreGive(g_state_mtx);
    }

    char buf[1280];
    snprintf(buf, sizeof(buf),
             "{"
             "\"firmware\":\"SUARA-V7-Arduino\",\"build_id\":\"" __DATE__ " " __TIME__ "\",\"board\":\"ESP32-S3-WROOM-N16R8-CAM\","
             "\"uptime_s\":%lu,"
             "\"memory\":{\"sram_free\":%u,\"psram_total\":%u,\"psram_free\":%u,\"flash_mb\":%u},"
             "\"hardware\":{\"mic_ok\":%s,\"mic_signal\":%s,\"cam_ok\":%s,\"ina219_ok\":%s,\"gps_uart\":%s,\"gps_fix\":%s,\"rtc_ok\":%s,\"oled_ok\":%s,\"ntp_ok\":%s},"
             "\"acoustics\":{\"laeq_db\":%.2f,\"lceq_db\":%.2f,\"lzeq_db\":%.2f,"
             "\"laf_db\":%.2f,\"laf_max_db\":%.2f,\"lc_peak_db\":%.2f,\"clips\":%lu},"
             "\"ai\":{\"model\":\"SUARA-AVNet-Tiny-V7\",\"tinyml_enabled\":%s,\"tflite_loaded\":%s,\"fps\":%.1f,\"stream_fps\":%.1f,\"infer_us\":%lu,"
             "\"counts\":{\"motorcycle\":%u,\"car\":%u,\"truck\":%u,\"heavy_vehicle\":%u},"
             "\"probs\":{\"motorcycle\":%.2f,\"car\":%.2f,\"truck\":%.2f,\"heavy_vehicle\":%.2f,"
             "\"background\":%.2f,\"unknown_residual\":%.2f},"
             "\"reconstructed_laeq\":{\"mute_motorcycle\":%.2f,\"mute_car\":%.2f,"
             "\"mute_truck\":%.2f,\"mute_heavy_vehicle\":%.2f}},"
             "\"storage\":{\"mounted\":%s,\"records\":%lu,\"last_seq\":%llu,\"last_synced_seq\":%llu,"
             "\"used_bytes\":%u,\"total_bytes\":%u,\"capacity_days\":%.1f},"
             "\"power\":{\"bus_v\":%.2f,\"current_ma\":%.1f,\"power_mw\":%.1f,\"battery_pct\":%d},"
             "\"gps\":{\"nmea_ok\":%lu,\"fix\":%s,\"sats\":%u,\"lat\":%.5f,\"lon\":%.5f}"
             "}",
             millis() / 1000UL,
             static_cast<unsigned>(ESP.getFreeHeap()),
             static_cast<unsigned>(ESP.getPsramSize()),
             static_cast<unsigned>(ESP.getFreePsram()),
             static_cast<unsigned>(ESP.getFlashChipSize() / (1024u * 1024u)),
             g_mic_ready ? "true" : "false",
             ac.signal_ok ? "true" : "false",
             g_cam_ready ? "true" : "false",
             g_ina219_ready ? "true" : "false",
             g_gps_uart_ready ? "true" : "false",
             g_gps_fix ? "true" : "false",
             g_rtc_ready ? "true" : "false",
             g_oled_ready ? "true" : "false",
             (time(nullptr) >= 1700000000L) ? "true" : "false",
             ac.laeq_1s_db, ac.lceq_1s_db, ac.lzeq_1s_db,
             ac.laf_db, ac.laf_max_db, ac.lc_peak_db,
             static_cast<unsigned long>(ac.clip_count),
             g_tinyml_enabled.load(std::memory_order_relaxed) ? "true" : "false",
             ai.tflite_loaded ? "true" : "false",
             ai.measured_fps,
             static_cast<double>(g_stream_fps),
             static_cast<unsigned long>(ai.inference_us),
             ai.class_counts[0], ai.class_counts[1], ai.class_counts[2], ai.class_counts[3],
             ai.prob_motorcycle, ai.prob_car, ai.prob_truck, ai.prob_heavy,
             ai.prob_background, ai.prob_unknown,
             ai.laeq_muted_motorcycle_db, ai.laeq_muted_car_db,
             ai.laeq_muted_truck_db, ai.laeq_muted_heavy_db,
             g_storage.mounted() ? "true" : "false",
             static_cast<unsigned long>(g_storage.recordCount()),
             static_cast<unsigned long long>(g_storage.lastSeq()),
             static_cast<unsigned long long>(g_storage.lastSyncedSeq()),
             static_cast<unsigned>(g_storage.usedBytes()),
             static_cast<unsigned>(g_storage.totalBytes()),
             g_storage.retentionDaysCapacity(),
             g_bus_voltage_v, g_current_ma, g_power_mw,
             (g_ina219_ready && g_bus_voltage_v > 0.5f) ? estimateBatteryPct(g_bus_voltage_v) : -1,
             static_cast<unsigned long>(g_gps_nmea_count),
             g_gps_fix ? "true" : "false",
             static_cast<unsigned>(g_gps_sats),
             g_gps_lat, g_gps_lon);
    return String(buf);
}

static String buildLiveJson() {
    suara_dsp::AcousticSnapshot ac{};
    suara_ai::AvNetV7Output ai{};
    float dom_hz = 0.0f;
    float oct31[suara_dsp::kNumOctave31]{};
    float fft96[suara_dsp::kNumFftLogPts]{};
    float top3_hz[3]{}, top3_db[3]{};
    int8_t wave64[suara_dsp::kWavePoints]{};

    if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(15)) == pdTRUE) {
        ac = g_latest_ac;
        ai = g_latest_ai;
        dom_hz = g_live_dom_hz;
        memcpy(oct31, g_live_oct31, sizeof(oct31));
        memcpy(fft96, g_live_fft96, sizeof(fft96));
        memcpy(top3_hz, g_live_top3_hz, sizeof(top3_hz));
        memcpy(top3_db, g_live_top3_db, sizeof(top3_db));
        memcpy(wave64, g_live_wave64, sizeof(wave64));
        xSemaphoreGive(g_state_mtx);
    }

    String s;
    s.reserve(2600);
    char hdr[640];
    snprintf(hdr, sizeof(hdr),
             "{\"t_ms\":%lu,\"laeq\":%.2f,\"laeq_sess\":%.2f,\"lae_sel\":%.2f,"
             "\"lceq\":%.2f,\"lzeq\":%.2f,\"laf\":%.2f,\"laf_max\":%.2f,\"laf_min\":%.2f,"
             "\"las\":%.2f,\"las_max\":%.2f,\"las_min\":%.2f,\"lc_peak\":%.2f,\"la_peak\":%.2f,"
             "\"l10\":%.1f,\"l50\":%.1f,\"l90\":%.1f,\"l95\":%.1f,\"dom_hz\":%.1f,"
             "\"top3\":[[%.1f,%.1f],[%.1f,%.1f],[%.1f,%.1f]],"
             "\"cal_off\":%.2f,\"user_cal\":%s,\"ovl\":%s,\"und\":%s,\"sess_s\":%lu,\"fft_us\":%lu,"
             "\"ai_fps\":%.1f,\"stream_fps\":%.1f,\"infer_us\":%lu,\"det\":[",
             millis(), ac.laeq_1s_db, ac.laeq_session_db, ac.lae_sel_db,
             ac.lceq_1s_db, ac.lzeq_1s_db, ac.laf_db, ac.laf_max_db, ac.laf_min_db,
             ac.las_db, ac.las_max_db, ac.las_min_db, ac.lc_peak_db, ac.la_peak_db,
             ac.l10_db, ac.l50_db, ac.l90_db, ac.l95_db, dom_hz,
             top3_hz[0], top3_db[0], top3_hz[1], top3_db[1], top3_hz[2], top3_db[2],
             ac.cal_offset_db, ac.user_calibrated ? "true" : "false",
             ac.overload ? "true" : "false", ac.underrange ? "true" : "false",
             static_cast<unsigned long>(ac.session_secs),
             static_cast<unsigned long>(g_fft_compute_us),
             ai.measured_fps, static_cast<double>(g_stream_fps),
             static_cast<unsigned long>(ai.inference_us));
    s += hdr;
    for (uint8_t i = 0; i < ai.detection_count; ++i) {
        if (i > 0) s += ',';
        char db[48];
        snprintf(db, sizeof(db), "[%u,%u,%u,%.2f]",
                 ai.detections[i].class_id, ai.detections[i].cx_grid,
                 ai.detections[i].cy_grid, ai.detections[i].confidence);
        s += db;
    }
    s += "],\"oct\":[";
    for (size_t i = 0; i < suara_dsp::kNumOctave31; ++i) {
        if (i > 0) s += ',';
        char ob[16];
        snprintf(ob, sizeof(ob), "%.1f", oct31[i]);
        s += ob;
    }
    s += "],\"fft\":[";
    for (size_t i = 0; i < suara_dsp::kNumFftLogPts; ++i) {
        if (i > 0) s += ',';
        char fb[16];
        snprintf(fb, sizeof(fb), "%.1f", fft96[i]);
        s += fb;
    }
    s += "],\"wave\":[";
    for (size_t i = 0; i < suara_dsp::kWavePoints; ++i) {
        if (i > 0) s += ',';
        s += String(static_cast<int>(wave64[i]));
    }
    s += "]}";
    return s;
}

// Dashboard HTML is provided by web_ui.h (Editorial Mobile-Friendly SUARA UI)

static void setupWebServer() {
    g_server.on("/", []() {
        g_server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
        g_server.send_P(200, "text/html; charset=utf-8", kDashboardHtml);
    });
    g_server.on("/api/live", []() {
        g_server.sendHeader("Cache-Control", "no-store");
        g_server.send(200, "application/json; charset=utf-8", buildLiveJson());
    });
    g_server.on("/api/session/reset", []() {
        if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(30)) == pdTRUE) {
            g_meter.resetSession();
            xSemaphoreGive(g_state_mtx);
        }
        g_server.send(200, "application/json", "{\"ok\":true}");
    });
    g_server.on("/api/hpf5", []() {
        if (g_server.hasArg("enable")) {
            const bool en = (g_server.arg("enable").toInt() != 0) ||
                            g_server.arg("enable").equalsIgnoreCase("true");
            if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(20)) == pdTRUE) {
                g_meter.setHpfOrder5Enabled(en);
                xSemaphoreGive(g_state_mtx);
            }
        }
        char resp[64];
        snprintf(resp, sizeof(resp), "{\"ok\":true,\"hpf_order5\":%s}",
                 g_meter.isHpfOrder5Enabled() ? "true" : "false");
        g_server.send(200, "application/json", resp);
    });
    g_server.on("/api/sim", []() {
        if (g_server.hasArg("mode")) {
            const uint8_t m = parseSimMode(g_server.arg("mode"));
            g_sim_mode.store(m, std::memory_order_relaxed);
            logBoth("[SIM] Validation test signal = %s\n", simModeName(m));
        }
        const uint8_t cur = g_sim_mode.load(std::memory_order_relaxed);
        char resp[128];
        snprintf(resp, sizeof(resp), "{\"ok\":true,\"sim_mode\":\"%s\",\"modes\":[\"off\",\"tone1k\",\"lfn\",\"impulsive\",\"night\",\"road\"]}",
                 simModeName(cur));
        g_server.sendHeader("Cache-Control", "no-store");
        g_server.send(200, "application/json", resp);
    });
    g_server.on("/api/tinyml", []() {
        if (g_server.hasArg("toggle")) {
            setTinyMlEnabled(!g_tinyml_enabled.load(std::memory_order_relaxed), true);
        } else if (g_server.hasArg("enable")) {
            const bool en = (g_server.arg("enable").toInt() != 0) ||
                            g_server.arg("enable").equalsIgnoreCase("true") ||
                            g_server.arg("enable").equalsIgnoreCase("on");
            setTinyMlEnabled(en, true);
        }
        const bool en = g_tinyml_enabled.load(std::memory_order_relaxed);
        char resp[128];
        snprintf(resp, sizeof(resp),
                 "{\"ok\":true,\"tinyml_enabled\":%s,\"oled_page_40_59\":\"%s\"}",
                 en ? "true" : "false",
                 en ? "SOUND CLASSIFIER" : "FREQ & TIME CHARACTERISTICS");
        g_server.sendHeader("Cache-Control", "no-store");
        g_server.send(200, "application/json", resp);
    });
    g_server.on("/api/cal", []() {
        float new_off = g_meter.calibrationOffsetDb();
        bool user_cal = g_meter.isUserCalibrated();
        if (g_server.hasArg("reset")) {
            new_off = 0.0f;
            user_cal = false;
        } else if (g_server.hasArg("ref_db")) {
            const float ref_db = g_server.arg("ref_db").toFloat();
            float cur_laeq = 0.0f;
            if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(20)) == pdTRUE) {
                cur_laeq = g_latest_ac.laeq_1s_db;
                xSemaphoreGive(g_state_mtx);
            }
            if (cur_laeq > 20.0f) {
                new_off = g_meter.calibrationOffsetDb() + (ref_db - cur_laeq);
                user_cal = true;
            }
        } else if (g_server.hasArg("offset_db")) {
            new_off = g_server.arg("offset_db").toFloat();
            user_cal = true;
        }
        if (new_off < -40.0f) new_off = -40.0f;
        if (new_off >  40.0f) new_off =  40.0f;
        if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(20)) == pdTRUE) {
            g_meter.setCalibrationOffsetDb(new_off, user_cal);
            g_sono_cal_e2.store(static_cast<int32_t>(lroundf(new_off * 100.0f)), std::memory_order_relaxed);
            g_sono_user_cal.store(user_cal, std::memory_order_relaxed);
            xSemaphoreGive(g_state_mtx);
        }
        Preferences prefs;
        if (prefs.begin("suara_cal", false)) {
            prefs.putFloat("offset_db", new_off);
            prefs.putBool("user_cal", user_cal);
            prefs.end();
        }
        char resp[96];
        snprintf(resp, sizeof(resp), "{\"ok\":true,\"offset_db\":%.2f,\"user_cal\":%s}",
                 new_off, user_cal ? "true" : "false");
        g_server.send(200, "application/json", resp);
    });
    g_server.on("/api/camera/ctrl", []() {
        sensor_t* s = esp_camera_sensor_get();
        if (s) {
            if (g_server.hasArg("vflip"))   s->set_vflip(s, g_server.arg("vflip").toInt() ? 1 : 0);
            if (g_server.hasArg("hmirror")) s->set_hmirror(s, g_server.arg("hmirror").toInt() ? 1 : 0);
            if (g_server.hasArg("sleep")) {
                const bool slp = g_server.arg("sleep").toInt() != 0;
                g_cam_sleeping = slp;
                // OV5640 SCCB 0x3008 bit 6: hardware standby (<10 mA, cools camera rapidly!)
                s->set_reg(s, 0x3008, 0x40, slp ? 0x40 : 0x00);
            }
        }
        g_server.send(200, "application/json", "{\"ok\":true}");
    });
    g_server.on("/api/camera/frame", []() {
        if (!g_cam_ready || !g_preview_jpg || !g_preview_ready) {
            g_server.send(503, "application/json", "{\"error\":\"CAMERA_NOT_READY\"}");
            return;
        }
        static uint8_t* s_snap_jpg = nullptr;
        if (!s_snap_jpg) {
            s_snap_jpg = static_cast<uint8_t*>(
                heap_caps_malloc(kMaxJpegBytes, psramFound() ? MALLOC_CAP_SPIRAM : MALLOC_CAP_INTERNAL));
            if (!s_snap_jpg) { g_server.send(500, "text/plain", "OOM"); return; }
        }
        size_t len = 0;
        if (xSemaphoreTake(g_cam_mtx, pdMS_TO_TICKS(30)) == pdTRUE) {
            len = g_preview_jpg_len;
            if (len > 0 && len <= kMaxJpegBytes) {
                memcpy(s_snap_jpg, g_preview_jpg, len);
            }
            xSemaphoreGive(g_cam_mtx);
        }
        if (len == 0) {
            g_server.send(503, "text/plain", "EMPTY_FRAME");
            return;
        }
        g_server.sendHeader("Cache-Control", "no-store");
        g_server.send_P(200, "image/jpeg", reinterpret_cast<const char*>(s_snap_jpg), len);
    });
    g_server.on("/api/status", []() {
        g_server.sendHeader("Cache-Control", "no-store");
        g_server.send(200, "application/json; charset=utf-8", buildStatusJson());
    });
    g_server.on("/api/pins", []() {
        String json = "[";
        for (size_t i = 0; i < suara_pins::kPinMapCount; ++i) {
            if (i > 0) json += ",";
            char b[128];
            snprintf(b, sizeof(b), "{\"subsystem\":\"%s\",\"signal\":\"%s\",\"gpio\":%d,\"active\":%s}",
                     suara_pins::kPinMap[i].subsystem,
                     suara_pins::kPinMap[i].signal,
                     suara_pins::kPinMap[i].gpio,
                     suara_pins::kPinMap[i].active_default ? "true" : "false");
            json += b;
        }
        json += "]";
        g_server.send(200, "application/json", json);
    });
    g_server.on("/api/sync", []() {
        const uint64_t after_seq = g_server.hasArg("after_seq")
                                       ? strtoull(g_server.arg("after_seq").c_str(), nullptr, 10)
                                       : g_storage.lastSyncedSeq();
        g_server.send(200, "application/json", g_storage.exportSinceJson(after_seq, 32));
    });
    g_server.on("/api/ack", []() {
        if (g_server.hasArg("seq")) {
            const uint64_t seq = strtoull(g_server.arg("seq").c_str(), nullptr, 10);
            g_storage.acknowledgeSync(seq);
        }
        g_server.send(200, "application/json", "{\"ok\":true}");
    });
    g_server.on("/api/history.csv", []() {
        g_server.sendHeader("Cache-Control", "no-store");
        uint32_t max_n = 180u;
        if (g_server.hasArg("n")) {
            long req_n = g_server.arg("n").toInt();
            if (req_n >= 1 && req_n <= 400) max_n = static_cast<uint32_t>(req_n);
        }
        if (!g_server.hasArg("inline")) {
            g_server.sendHeader("Content-Disposition", "attachment; filename=\"sonometri_lokal_history.csv\"");
        }
        g_server.send(200, "text/csv; charset=utf-8", g_storage.exportRecentCsv(max_n));
    });
    g_server.on("/api/sonometri.csv", HTTP_GET, []() {
        File f = LittleFS.open(kSonometriCsv, FILE_READ);
        if (!f) {
            g_server.send(200, "text/csv", String(sonometri_poc::kCsvHeader) + "\r\n");
            return;
        }
        g_server.streamFile(f, "text/csv");
        f.close();
    });
    g_server.on("/api/sonometri_reference.csv", HTTP_GET, []() {
        File f = LittleFS.open(kSonometriExtendedCsv, FILE_READ);
        if (!f) {
            g_server.send(200, "text/csv", String(sonometri_poc::kExtendedHeader) + "\r\n");
            return;
        }
        g_server.streamFile(f, "text/csv");
        f.close();
    });
    g_server.on("/sonometri", HTTP_GET, []() {
        g_server.send_P(200, "text/html; charset=utf-8", kSonometriWeb);
    });
    g_server.on("/api/sonometri/status", HTTP_GET, []() {
        char clock[32]{}, endMinute[24]{}, field[96]{};
        const auto& r = g_sonometri_display;  // WebServer and OLED both run on the Arduino loop.
        const bool synced = g_sono_ntp_ready.load(std::memory_order_relaxed) &&
            sonometri_poc::formatUtc(static_cast<int64_t>(time(nullptr)) * 1000,
                                                     clock, sizeof(clock), true);
        const bool hasEnd = sonometri_poc::formatUtc(r.interval_end_ms, endMinute, sizeof(endMinute), false);
        char startUtc[40]{};
        const bool hasStart = hasEnd && sonometri_poc::formatUtc(
            r.interval_end_ms - 60000, startUtc, sizeof(startUtc), true);
        const bool ready = r.sequence != 0;
        String json = "{\"node_id\":\"";
        json += g_node_id;
        json += "\",\"location\":";
        if (g_verified_location.length() > 0) { json += "\""; json += g_verified_location; json += "\""; } else { json += "null"; }
        snprintf(field, sizeof(field), ",\"preview_acked\":%lu,\"preview_pending\":%lu",
                 static_cast<unsigned long>(g_preview_acked.load(std::memory_order_relaxed)),
                 static_cast<unsigned long>(g_preview_pending.load(std::memory_order_relaxed)));
        json += field;
        snprintf(field, sizeof(field), ",\"cloud_pending\":%lu,\"cloud_tx_ok\":%lu,\"tinyml_enabled\":%s,\"sim_mode\":\"%s\"",
                 static_cast<unsigned long>(g_cloud_pending.load(std::memory_order_relaxed)),
                 static_cast<unsigned long>(g_cloud_tx_ok),
                 g_tinyml_enabled.load(std::memory_order_relaxed) ? "true" : "false",
                 simModeName(g_sim_mode.load(std::memory_order_relaxed)));
        json += field;
        {
            Oled10sSnapshot s10{};
            if (g_state_mtx && xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(10)) == pdTRUE) {
                s10 = g_oled_10s;
                xSemaphoreGive(g_state_mtx);
            }
            if (s10.valid && s10.char_profile.valid) {
                char cbuf[200];
                snprintf(cbuf, sizeof(cbuf),
                         ",\"live_10s\":{\"laeq\":%.2f,\"lzeq\":%.2f,\"lz_minus_la\":%.2f,"
                         "\"lafmax_minus_laeq\":%.2f,\"l10_minus_l90\":%.2f,"
                         "\"freq_characteristics\":\"%s\",\"time_characteristics\":\"%s\"}",
                         s10.laeq_db, s10.lzeq_db, s10.char_profile.lz_minus_la_db,
                         s10.char_profile.lafmax_minus_laeq_db, s10.char_profile.l10_minus_l90_db,
                         s10.char_profile.freq_label, s10.char_profile.time_label);
                json += cbuf;
            }
        }
        json += ",\"clock_utc\":";
        if (synced) { json += "\""; json += clock; json += "\""; } else { json += "null"; }
        json += ",\"interval_start_utc\":";
        if (hasStart) { json += "\""; json += startUtc; json += "\""; } else { json += "null"; }
        json += ",\"interval_end_utc_min\":";
        if (hasEnd) { json += "\""; json += endMinute; json += "\""; } else { json += "null"; }
        json += ",\"ready\":";
        json += ready ? "true" : "false";
        if (ready) {
            snprintf(field, sizeof(field), ",\"laeq_60s\":%.2f", r.laeq_db); json += field;
            snprintf(field, sizeof(field), ",\"lzeq_60s\":%.2f", r.lzeq_db); json += field;
            if (r.dominant_hz > 0.0f) {
                snprintf(field, sizeof(field), ",\"dominant_frequency_Hz\":%.1f", r.dominant_hz); json += field;
            } else { json += ",\"dominant_frequency_Hz\":null"; }
            snprintf(field, sizeof(field), ",\"raw_rms_dbfs\":%.2f", r.raw_rms_dbfs); json += field;
            snprintf(field, sizeof(field), ",\"cal_off\":%.2f", r.calibration_offset_db); json += field;
            snprintf(field, sizeof(field), ",\"clips\":%lu,\"slot\":\"%c\"", 
                     static_cast<unsigned long>(r.clip_count), r.mic_slot); json += field;
            json += r.user_calibrated ? ",\"user_cal\":true" : ",\"user_cal\":false";
        } else {
            json += ",\"laeq_60s\":null,\"lzeq_60s\":null";
        }
        json += ",\"band_db\":[";
        if (ready) for (size_t k = 0; k < sonometri_poc::kBandCount; ++k) {
            if (k) json += ',';
            snprintf(field, sizeof(field), "%.2f", r.band_db[k]); json += field;
        }
        json += "]}";
        g_server.sendHeader("Cache-Control", "no-store");
        g_server.send(200, "application/json", json);
    });
    g_server.on("/api/memory", HTTP_GET, []() {
        const size_t heapTotal   = ESP.getHeapSize();
        const size_t heapFree    = ESP.getFreeHeap();
        const size_t heapMinFree = ESP.getMinFreeHeap();
        const size_t heapMaxBlk  = ESP.getMaxAllocHeap();
        const size_t psTotal     = ESP.getPsramSize();
        const size_t psFree      = ESP.getFreePsram();
        const size_t psMinFree   = ESP.getMinFreePsram();
        const size_t fsTotal     = LittleFS.totalBytes();
        const size_t fsUsed      = LittleFS.usedBytes();
        const uint32_t stkAudio  = g_task_audio ? static_cast<uint32_t>(uxTaskGetStackHighWaterMark(g_task_audio)) * sizeof(StackType_t) : 0u;
        const uint32_t stkCloud  = g_task_cloud ? static_cast<uint32_t>(uxTaskGetStackHighWaterMark(g_task_cloud)) * sizeof(StackType_t) : 0u;
        const uint32_t stkLog    = g_task_log   ? static_cast<uint32_t>(uxTaskGetStackHighWaterMark(g_task_log))   * sizeof(StackType_t) : 0u;
        const uint32_t stkLoop   = g_task_loop  ? static_cast<uint32_t>(uxTaskGetStackHighWaterMark(g_task_loop))  * sizeof(StackType_t) : 0u;

        String json;
        json.reserve(1600);
        char b[768];
        snprintf(b, sizeof(b),
                 "{\"node_id\":\"%s\",\"uptime_s\":%lu,"
                 "\"sram\":{\"heap_total\":%u,\"heap_used\":%u,\"heap_free\":%u,\"heap_min_free\":%u,\"largest_free_block\":%u},"
                 "\"psram\":{\"total\":%u,\"used\":%u,\"free\":%u,\"min_free\":%u},"
                 "\"flash\":{\"chip_bytes\":%u,\"sketch_used\":%u,\"sketch_free\":%u,\"littlefs_total\":%u,\"littlefs_used\":%u,\"littlefs_free\":%u},"
                 "\"pipeline_bytes\":{\"i2s_dma\":32768,\"dma_stereo_buf\":4096,\"mono_dsp_block\":4000,"
                 "\"acoustic_meter\":%u,\"minute_record\":%u,\"cloud_queue_64\":%u,\"oled_fb\":%u},"
                 "\"task_stacks\":{\"audio_total\":8192,\"audio_free_min\":%lu,"
                 "\"cloud_total\":8192,\"cloud_free_min\":%lu,"
                 "\"log_total\":4096,\"log_free_min\":%lu,"
                 "\"loop_total\":8192,\"loop_free_min\":%lu},\"files\":[",
                 g_node_id.c_str(), millis() / 1000UL,
                 static_cast<unsigned>(heapTotal),
                 static_cast<unsigned>(heapTotal > heapFree ? heapTotal - heapFree : 0u),
                 static_cast<unsigned>(heapFree),
                 static_cast<unsigned>(heapMinFree),
                 static_cast<unsigned>(heapMaxBlk),
                 static_cast<unsigned>(psTotal),
                 static_cast<unsigned>(psTotal > psFree ? psTotal - psFree : 0u),
                 static_cast<unsigned>(psFree),
                 static_cast<unsigned>(psMinFree),
                 static_cast<unsigned>(ESP.getFlashChipSize()),
                 static_cast<unsigned>(ESP.getSketchSize()),
                 static_cast<unsigned>(ESP.getFreeSketchSpace()),
                 static_cast<unsigned>(fsTotal),
                 static_cast<unsigned>(fsUsed),
                 static_cast<unsigned>(fsTotal > fsUsed ? fsTotal - fsUsed : 0u),
                 static_cast<unsigned>(sizeof(g_meter)),
                 static_cast<unsigned>(sizeof(sonometri_poc::MinuteRecord)),
                 static_cast<unsigned>(64u * sizeof(sonometri_poc::MinuteRecord)),
                 static_cast<unsigned>(sizeof(g_oled)),
                 static_cast<unsigned long>(stkAudio),
                 static_cast<unsigned long>(stkCloud),
                 static_cast<unsigned long>(stkLog),
                 static_cast<unsigned long>(stkLoop));
        json += b;
        File root = LittleFS.open("/");
        bool firstFile = true;
        if (root) {
            File f = root.openNextFile();
            while (f) {
                if (!firstFile) json += ',';
                firstFile = false;
                char fb[128];
                snprintf(fb, sizeof(fb), "{\"name\":\"%s\",\"bytes\":%u}",
                         f.name(), static_cast<unsigned>(f.size()));
                json += fb;
                f.close();
                f = root.openNextFile();
            }
            root.close();
        }
        json += "]}";
        g_server.sendHeader("Cache-Control", "no-store");
        g_server.send(200, "application/json", json);
    });
    g_server.on("/api/storage/wipe", HTTP_GET, []() {
        // Wipes ALL local LittleFS data files (.csv/.bin/.jsonl) on this ESP32-S3 node; NEVER touches Neon cloud or NVS
        if (g_queue_mtx) xSemaphoreTake(g_queue_mtx, pdMS_TO_TICKS(500));
        uint32_t removed = 0;
        String toDelete[24];
        size_t delCount = 0;
        File root = LittleFS.open("/");
        if (root) {
            File f = root.openNextFile();
            while (f && delCount < 24u) {
                String nm = String(f.name());
                if (!nm.startsWith("/")) nm = "/" + nm;
                String lower = nm;
                lower.toLowerCase();
                if (lower.endsWith(".csv") || lower.endsWith(".bin") || lower.endsWith(".jsonl")) {
                    toDelete[delCount++] = nm;
                }
                f.close();
                f = root.openNextFile();
            }
            root.close();
        }
        for (size_t k = 0; k < delCount; ++k) {
            if (LittleFS.remove(toDelete[k].c_str())) ++removed;
        }
        g_storage.clearLocal();
        g_sono_saved.store(0, std::memory_order_relaxed);
        g_preview_pending.store(0, std::memory_order_relaxed);
        g_cloud_pending.store(0, std::memory_order_relaxed);
        g_sonometri_display = sonometri_poc::MinuteRecord{};
        if (g_queue_mtx) xSemaphoreGive(g_queue_mtx);
        char resp[256];
        snprintf(resp, sizeof(resp),
                 "{\"ok\":true,\"node_id\":\"%s\",\"scope\":\"local_littlefs_only\",\"neon_untouched\":true,"
                 "\"files_removed\":%lu,\"littlefs_used_bytes\":%u,\"littlefs_total_bytes\":%u}",
                 g_node_id.c_str(), static_cast<unsigned long>(removed),
                 static_cast<unsigned>(LittleFS.usedBytes()),
                 static_cast<unsigned>(LittleFS.totalBytes()));
        g_server.sendHeader("Cache-Control", "no-store");
        g_server.send(200, "application/json", resp);
    });
    g_server.begin();
}

// Interactive Serial Diagnostics CLI (115200 baud)
static void printPinTable() {
    Serial.println("[PINS] SUARA V7 ESP32-S3 N16R8 Pin Map");
    for (size_t i = 0; i < suara_pins::kPinMapCount; ++i) {
        Serial.printf("  %-8s %-10s -> GPIO%-2d (%s)\n",
                      suara_pins::kPinMap[i].subsystem,
                      suara_pins::kPinMap[i].signal,
                      suara_pins::kPinMap[i].gpio,
                      suara_pins::kPinMap[i].active_default ? "ACTIVE" : "OPT/OFF");
    }
}

static String g_wifi_last_err = "";
// PoC candidate NEVER targets production sonometri.vercel.app.
static const char* kDefaultCloudUrl = "";
static String g_cloud_url     = kDefaultCloudUrl;
static String g_cloud_key     = "";
static uint32_t g_wifi_last_failover_ms = 0;

static void cacheScannedAps(int n) {
    if (n <= 0) return;
    // Collect indices sorted by strongest RSSI first
    int idx[32];
    int count = (n > 32) ? 32 : n;
    for (int i = 0; i < count; ++i) idx[i] = i;
    for (int i = 0; i < count; ++i) {
        for (int j = i + 1; j < count; ++j) {
            if (WiFi.RSSI(idx[j]) > WiFi.RSSI(idx[i])) {
                int tmp = idx[i]; idx[i] = idx[j]; idx[j] = tmp;
            }
        }
    }
    size_t out = 0;
    for (int i = 0; i < count && out < kMaxWifiAps; ++i) {
        const int k = idx[i];
        String b = WiFi.BSSIDstr(k);
        String s = WiFi.SSID(k);
        if (b.length() < 11) continue;
        // Strip quotes/backslashes from SSID for safe JSON
        s.replace("\"", "");
        s.replace("\\", "");
        strncpy(g_wifi_aps[out].bssid, b.c_str(), sizeof(g_wifi_aps[out].bssid) - 1);
        g_wifi_aps[out].bssid[sizeof(g_wifi_aps[out].bssid) - 1] = '\0';
        strncpy(g_wifi_aps[out].ssid, s.c_str(), sizeof(g_wifi_aps[out].ssid) - 1);
        g_wifi_aps[out].ssid[sizeof(g_wifi_aps[out].ssid) - 1] = '\0';
        g_wifi_aps[out].rssi = static_cast<int8_t>(WiFi.RSSI(k));
        g_wifi_aps[out].ch   = static_cast<uint8_t>(WiFi.channel(k));
        ++out;
    }
    g_wifi_ap_count = out;
}

static void ensureDnsServers() {
    if (WiFi.dnsIP(0) == IPAddress(0, 0, 0, 0)) {
        ip_addr_t d0{}, d1{};
        IP_ADDR4(&d0, 1, 1, 1, 1);
        IP_ADDR4(&d1, 8, 8, 8, 8);
        dns_setserver(0, &d0);
        dns_setserver(1, &d1);
        Serial.println("[NET] DHCP gave dns0=0.0.0.0 -> set fallback DNS 1.1.1.1 & 8.8.8.8");
    }
}

static bool pushSnapshotToCloudWithClient(WiFiClientSecure* tls, HTTPClient& http, bool& http_open,
                                          float laeq, float lceq, float lzeq, float laf_max, float lcpk,
                                          const char* src_mode, bool include_spectrum, bool include_wifi_aps, bool verbose_log) {
    if (g_cloud_url.length() < 10 || WiFi.status() != WL_CONNECTED) return false;
    ensureDnsServers();

    static float s_oct31[suara_dsp::kNumOctave31];
    static float s_fft96[suara_dsp::kNumFftLogPts];
    static int8_t s_wave64[suara_dsp::kWavePoints];
    static char s_hdr[360];

    float dom_hz = 0.0f;
    float l10 = 0.0f, l50 = 0.0f, l90 = 0.0f;
    if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(15)) == pdTRUE) {
        dom_hz = g_live_dom_hz;
        if (include_spectrum) {
            memcpy(s_oct31, g_live_oct31, sizeof(s_oct31));
            memcpy(s_fft96, g_live_fft96, sizeof(s_fft96));
            memcpy(s_wave64, g_live_wave64, sizeof(s_wave64));
        }
        l10 = g_latest_ac.l10_db;
        l50 = g_latest_ac.l50_db;
        l90 = g_latest_ac.l90_db;
        xSemaphoreGive(g_state_mtx);
    }

    String body;
    body.reserve(include_spectrum ? 2200 : 380);
    snprintf(s_hdr, sizeof(s_hdr),
             "{\"device_id\":\"sonometri-esp32s3-01\",\"seq\":%llu,"
             "\"laeq_db\":%.2f,\"lceq_db\":%.2f,\"lzeq_db\":%.2f,"
             "\"laf_max_db\":%.2f,\"lc_peak_db\":%.2f,"
             "\"l10_db\":%.1f,\"l50_db\":%.1f,\"l90_db\":%.1f,"
             "\"dom_hz\":%.1f,\"sram_free\":%u,\"psram_free\":%u,"
             "\"rssi\":%d,\"oled_ok\":%s,\"source_mode\":\"%s\"",
             static_cast<unsigned long long>(g_storage.lastSeq()),
             laeq, lceq, lzeq, laf_max, lcpk,
             l10, l50, l90, dom_hz,
             static_cast<unsigned>(ESP.getFreeHeap()),
             static_cast<unsigned>(ESP.getFreePsram()),
             WiFi.RSSI(), g_oled_ready ? "true" : "false", src_mode);
    body += s_hdr;
    if (include_spectrum) {
        body += ",\"oct31\":[";
        for (size_t i = 0; i < suara_dsp::kNumOctave31; ++i) {
            if (i > 0) body += ',';
            char nb[12];
            snprintf(nb, sizeof(nb), "%.1f", s_oct31[i]);
            body += nb;
        }
        body += "],\"fft96\":[";
        for (size_t i = 0; i < suara_dsp::kNumFftLogPts; ++i) {
            if (i > 0) body += ',';
            char nb[12];
            snprintf(nb, sizeof(nb), "%.1f", s_fft96[i]);
            body += nb;
        }
        body += "],\"wave64\":[";
        for (size_t i = 0; i < suara_dsp::kWavePoints; ++i) {
            if (i > 0) body += ',';
            body += String(static_cast<int>(s_wave64[i]));
        }
        body += "]";
    }
    if (include_wifi_aps && g_wifi_ap_count > 0) {
        body += ",\"wifi_aps\":[";
        for (size_t i = 0; i < g_wifi_ap_count; ++i) {
            if (i > 0) body += ',';
            char ab[112];
            snprintf(ab, sizeof(ab), "{\"mac\":\"%s\",\"rssi\":%d,\"ch\":%u,\"ssid\":\"%s\"}",
                     g_wifi_aps[i].bssid, static_cast<int>(g_wifi_aps[i].rssi),
                     static_cast<unsigned>(g_wifi_aps[i].ch), g_wifi_aps[i].ssid);
            body += ab;
        }
        body += "]";
    }
    body += "}";

    if (!http_open) {
        http.setReuse(true);
        http.setConnectTimeout(6000);
        http.setTimeout(6000);
        if (g_cloud_url.startsWith("https://")) {
            tls->setInsecure();
            tls->setHandshakeTimeout(10);
            tls->setTimeout(6);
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
        g_storage.acknowledgeSync(g_storage.lastSeq());
        if (verbose_log) {
            Serial.printf("[CLOUD] 1s POST %d OK (ok=%lu err=%lu LAeq=%.1f dB spec=%s)\n",
                          code, static_cast<unsigned long>(g_cloud_tx_ok),
                          static_cast<unsigned long>(g_cloud_tx_err), laeq,
                          include_spectrum ? "FULL" : "1S");
        }
        return true;
    } else {
        ++g_cloud_tx_err;
        http.end();
        http_open = false;
        if (verbose_log) {
            Serial.printf("[CLOUD] POST FAIL code=%d (%s) ok=%lu err=%lu\n",
                          code, HTTPClient::errorToString(code).c_str(),
                          static_cast<unsigned long>(g_cloud_tx_ok),
                          static_cast<unsigned long>(g_cloud_tx_err));
        }
        return false;
    }
}

static volatile bool g_cloud_force_verbose = false;

static void cloudPushTask(void* /*arg*/) {
    WiFiClientSecure* tls = new WiFiClientSecure();
    HTTPClient http;
    bool http_open = false;
    uint32_t tick_cnt = 0;
    TickType_t last_wake = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(1000));
        if (g_cloud_url.length() < 10 || WiFi.status() != WL_CONNECTED) {
            if (http_open) { http.end(); http_open = false; }
            continue;
        }

        suara_dsp::AcousticSnapshot ac{};
        if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(15)) == pdTRUE) {
            ac = g_latest_ac;
            xSemaphoreGive(g_state_mtx);
        }
        if (ac.laeq_1s_db <= -90.0f) continue;

        const bool include_spec = (tick_cnt % 5u == 0u) || g_cloud_force_verbose;
        const bool include_aps  = (tick_cnt % 30u == 0u) || (tick_cnt < 3u) || g_cloud_force_verbose;
        const bool verbose = (tick_cnt % 15u == 0u) || g_cloud_force_verbose;
        g_cloud_force_verbose = false;
        ++tick_cnt;

        pushSnapshotToCloudWithClient(tls, http, http_open,
                                      ac.laeq_1s_db, ac.lceq_1s_db, ac.lzeq_1s_db,
                                      ac.laf_max_db, ac.lc_peak_db,
                                      "1_esp32s3", include_spec, include_aps, verbose);
    }
}

static void pushLiveNowToCloud() {
    g_cloud_force_verbose = true;
}

static String findExactSsidCaseInsensitive(const String& target) {
    int n = WiFi.scanNetworks(false, false, false, 200);
    String best = target;
    int best_rssi = -999;
    String target_lo = target;
    target_lo.toLowerCase();
    for (int i = 0; i < n; ++i) {
        String s = WiFi.SSID(i);
        String slo = s;
        slo.toLowerCase();
        if (slo == target_lo && WiFi.RSSI(i) > best_rssi) {
            best = s;
            best_rssi = WiFi.RSSI(i);
        }
    }
    WiFi.scanDelete();
    return best;
}

static void connectEnterpriseWifi(const String& ssid, const String& user, const String& pass, uint8_t method) {
    WiFi.disconnect(true, true);
    delay(200);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(true);
    WiFi.setTxPower(WIFI_POWER_15dBm);
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    String exact_ssid = findExactSsidCaseInsensitive(ssid);
    g_wifi_last_err = "";
    const char* mname = (method == 1) ? "TTLS-PAP" : ((method == 2) ? "TTLS-MSCHAPV2" : "PEAP");
    Serial.printf("[NET] Enterprise %s connecting to '%s' as '%s'...\n", mname, exact_ssid.c_str(), user.c_str());
    if (method == 1) {
        WiFi.begin(exact_ssid.c_str(), WPA2_AUTH_TTLS, user.c_str(), user.c_str(), pass.c_str(),
                   nullptr, nullptr, nullptr, ESP_EAP_TTLS_PHASE2_PAP);
    } else if (method == 2) {
        WiFi.begin(exact_ssid.c_str(), WPA2_AUTH_TTLS, user.c_str(), user.c_str(), pass.c_str(),
                   nullptr, nullptr, nullptr, ESP_EAP_TTLS_PHASE2_MSCHAPV2);
    } else {
        WiFi.begin(exact_ssid.c_str(), WPA2_AUTH_PEAP, user.c_str(), user.c_str(), pass.c_str());
    }
}

// Priority Wi-Fi manager:
// 1) All previously saved PSK Wi-Fi networks FIRST (ssid, psk2_ssid, psk3_ssid)
// 2) Enterprise EAP (Eduroam) strictly LAST as fallback when no saved PSK AP is nearby
static void connectBestSavedWifi(bool allow_ap_fallback) {
    Preferences prefs;
    String psk_ssids[3];
    String psk_passes[3];
    bool eap_en = false;
    String eap_ssid, eap_user, eap_pass;
    uint8_t eap_method = 0;

    if (prefs.begin("suara_net", true)) {
        psk_ssids[0]  = prefs.getString("ssid", kStaSsid);
        psk_passes[0] = prefs.getString("pass", kStaPass);
        psk_ssids[1]  = prefs.getString("psk2_ssid", "");
        psk_passes[1] = prefs.getString("psk2_pass", "");
        psk_ssids[2]  = prefs.getString("psk3_ssid", "");
        psk_passes[2] = prefs.getString("psk3_pass", "");
        eap_en        = prefs.getBool("eap_en", false);
        eap_ssid      = prefs.getString("eap_ssid", "");
        eap_user      = prefs.getString("eap_user", "");
        eap_pass      = prefs.getString("eap_pass", "");
        eap_method    = prefs.getUChar("eap_method", 0);
        prefs.end();
    }

    bool has_any_psk = (psk_ssids[0].length() > 0 || psk_ssids[1].length() > 0 || psk_ssids[2].length() > 0);
    bool has_eap     = (eap_en && eap_ssid.length() > 0 && eap_user.length() > 0);

    if (!has_any_psk && !has_eap) {
        if (allow_ap_fallback) {
            String apSsid = String("SUARA-") + g_node_id;
            WiFi.mode(WIFI_AP);
            WiFi.setSleep(false);
            WiFi.setTxPower(WIFI_POWER_15dBm);
            WiFi.softAP(apSsid.c_str(), kApPass);
            Serial.printf("[NET] SoftAP SSID='%s' PASS='%s' -> http://%s\n",
                          apSsid.c_str(), kApPass, WiFi.softAPIP().toString().c_str());
        }
        return;
    }

    WiFi.mode(WIFI_STA);
    WiFi.disconnect(true, false);
    delay(180);
    WiFi.setSleep(true);
    WiFi.setTxPower(WIFI_POWER_15dBm);
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    WiFi.scanDelete();

    int n = WiFi.scanNetworks(false, false, false, 250);
    logBoth("[NET] Wi-Fi scan found %d APs (2.4 GHz)\n", n);
    if (n > 0) cacheScannedAps(n);

    // 1) Priority #1: Enterprise EAP (e.g. Eduroam) FIRST if visible on 2.4 GHz
    if (has_eap) {
        String target_lo = eap_ssid;
        target_lo.toLowerCase();
        for (int i = 0; i < n; ++i) {
            String slo = WiFi.SSID(i);
            slo.toLowerCase();
            if (slo == target_lo) {
                int rssi = WiFi.RSSI(i);
                String exact_eap = WiFi.SSID(i);
                WiFi.scanDelete();
                logBoth("[NET] Priority #1 EAP '%s' visible (RSSI=%d) -> connecting...\n",
                        exact_eap.c_str(), rssi);
                connectEnterpriseWifi(exact_eap, eap_user, eap_pass, eap_method);
                return;
            }
        }
    }

    // 2) Priority #2..#4: Saved PSK networks in order (ssid -> psk2_ssid -> psk3_ssid)
    for (int p = 0; p < 3; ++p) {
        if (psk_ssids[p].length() == 0) continue;
        for (int i = 0; i < n; ++i) {
            if (WiFi.SSID(i) == psk_ssids[p]) {
                int rssi = WiFi.RSSI(i);
                WiFi.scanDelete();
                WiFi.disconnect(true, true);
                delay(80);
                WiFi.begin(psk_ssids[p].c_str(), psk_passes[p].c_str());
                logBoth("[NET] Priority #%d PSK '%s' visible (RSSI=%d) -> connecting...\n",
                        p + 2, psk_ssids[p].c_str(), rssi);
                return;
            }
        }
    }

    WiFi.scanDelete();

    // None visible in scan yet: alternate between Priority #1 EAP and PSK #2 so we never deadlock
    static uint32_t s_blind_try = 0;
    bool try_eap_now = has_eap && ((psk_ssids[0].length() == 0) || ((s_blind_try & 1u) == 0u));
    ++s_blind_try;
    if (try_eap_now) {
        logBoth("[NET] Saved APs not in scan yet; trying Priority #1 EAP '%s'...\n", eap_ssid.c_str());
        connectEnterpriseWifi(eap_ssid, eap_user, eap_pass, eap_method);
    } else if (psk_ssids[0].length() > 0) {
        WiFi.begin(psk_ssids[0].c_str(), psk_passes[0].c_str());
        logBoth("[NET] Saved APs not in scan yet; trying Priority #2 PSK '%s'...\n", psk_ssids[0].c_str());
    }
}

static void logBoth(const char* fmt, ...) {
    char buf[384];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    Serial.print(buf);
#if ARDUINO_USB_CDC_ON_BOOT
    Serial0.print(buf);
#endif
}

// Option A (ultra-low Neon egress < 100 MB/month): disable 4s live_only push and send 60s UTC recaps only.
// Set true only temporarily when live 4s cloud spectrum updates are explicitly needed during a short demo.
static constexpr bool kEnableCloudLiveOnlyPush = false;

// [FLOWCHART 3 - STAGGERED HTTPS CLOUD PUSH & OFFLINE RETRY QUEUE] (Core 0, Pri 1)
static void sonometriVercelMinuteTask(void* /*arg*/) {
    WiFiClientSecure* tls = new WiFiClientSecure();
    HTTPClient http;
    bool http_open = false;
    uint32_t lastLivePushMs = 0;

    if (g_queue_mtx && xSemaphoreTake(g_queue_mtx, pdMS_TO_TICKS(200)) == pdTRUE) {
        g_cloud_pending.store(countPendingCloudRecordsLocked(), std::memory_order_relaxed);
        xSemaphoreGive(g_queue_mtx);
    }

    auto postJson = [&](const String& payload, String* respOut = nullptr) -> int {
        if (!http_open) {
            http.setReuse(true);
            http.setConnectTimeout(6000);
            http.setTimeout(8000);
            tls->setInsecure();
            tls->setHandshakeTimeout(10);
            tls->setTimeout(8);
            http_open = http.begin(*tls, kSonometriVercelIngestUrl);
            if (!http_open) return -1;
        }
        http.addHeader("Content-Type", "application/json");
        if (g_cloud_key.length() > 0) {
            http.addHeader("Authorization", "Bearer " + g_cloud_key);
        }
        const int code = http.POST(payload);
        if (respOut) *respOut = (code > 0) ? http.getString() : "";
        if (code < 200 || code >= 300) {
            http.end();
            http_open = false;
        }
        return code;
    };

    for (;;) {
        if (WiFi.status() != WL_CONNECTED) {
            if (http_open) { http.end(); http_open = false; }
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }

        // Priority 1: Drain Flash-persistent 60-second UTC recaps (survives power loss & 30-min offline outage)
        const uint32_t curPending = g_cloud_pending.load(std::memory_order_relaxed);
        if (curPending == 1u) {
            const time_t nowSec = time(nullptr);
            if (nowSec >= 1700000000L) {
                const int secInMin = static_cast<int>(nowSec % 60);
                const int staggerSec = cloudStaggerSecForNode(g_node_id);
                if (secInMin < staggerSec) {
                    vTaskDelay(pdMS_TO_TICKS(500));
                    continue;
                }
            }
        }
        String pendingLine;
        if (curPending > 0 &&
            g_queue_mtx && xSemaphoreTake(g_queue_mtx, pdMS_TO_TICKS(150)) == pdTRUE) {
            File f = LittleFS.open(kSonometriCloudQueue, FILE_READ);
            if (f) {
                while (f.available()) {
                    String line = f.readStringUntil('\n');
                    line.trim();
                    if (line.length() > 2) { pendingLine = line; break; }
                }
                f.close();
            }
            if (pendingLine.length() <= 2) {
                g_cloud_pending.store(0, std::memory_order_relaxed);
            }
            xSemaphoreGive(g_queue_mtx);
        }

        if (pendingLine.length() > 2) {
            String resp;
            const int code = postJson(pendingLine, &resp);
            const bool ackOk = (code >= 200 && code < 300) && (resp.indexOf("\"ok\":true") >= 0);
            if (ackOk) {
                if (g_queue_mtx && xSemaphoreTake(g_queue_mtx, pdMS_TO_TICKS(200)) == pdTRUE) {
                    popFirstPendingCloudRecordLocked();
                    xSemaphoreGive(g_queue_mtx);
                }
                ++g_cloud_tx_ok;
                g_cloud_last_code = code;
                logBoth("[SONO_CLOUD] ACK %d OK pending=%lu\n",
                        code, static_cast<unsigned long>(g_cloud_pending.load(std::memory_order_relaxed)));
                lastLivePushMs = millis();
            } else {
                ++g_cloud_tx_err;
                g_cloud_last_code = code;
                logBoth("[SONO_CLOUD] RETRY code=%d pending=%lu\n",
                        code, static_cast<unsigned long>(g_cloud_pending.load(std::memory_order_relaxed)));
                vTaskDelay(pdMS_TO_TICKS(5000));
            }
            continue;
        }

        vTaskDelay(pdMS_TO_TICKS(1000));

        // Priority 2 (disabled in Option A): optional 4s live_only spectrum push
        if (kEnableCloudLiveOnlyPush) {
            const uint32_t nowMs = millis();
            if (nowMs - lastLivePushMs >= 4000u) {
                lastLivePushMs = nowMs;
                float liveOct[31]{};
                float liveLa = -120.0f, liveLz = -120.0f, liveDom = 0.0f;
                if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(15)) == pdTRUE) {
                    memcpy(liveOct, g_live_oct31, sizeof(liveOct));
                    liveLa  = g_latest_ac.laeq_1s_db;
                    liveLz  = g_latest_ac.lzeq_1s_db;
                    liveDom = g_live_dom_hz;
                    xSemaphoreGive(g_state_mtx);
                }
                if (liveLa > -90.0f) {
                    const char* devId = cloudDeviceIdForNode(g_node_id);
                    String lbody;
                    lbody.reserve(350);
                    char lhdr[160];
                    snprintf(lhdr, sizeof(lhdr),
                             "{\"live_only\":true,\"device_id\":\"%s\",\"laeq_db\":%.1f,\"lzeq_db\":%.1f,\"dom_hz\":%.1f,\"oct31\":[",
                             devId, liveLa, liveLz, liveDom);
                    lbody += lhdr;
                    for (size_t i = 0; i < 31; ++i) {
                        if (i > 0) lbody += ',';
                        char nb[12];
                        snprintf(nb, sizeof(nb), "%.1f", liveOct[i]);
                        lbody += nb;
                    }
                    lbody += "]}";
                    postJson(lbody);
                }
            }
        }
    }
}

static void handleSerialCli() {
    Stream* port = nullptr;
    if (Serial.available()) port = &Serial;
    else if (Serial0.available()) port = &Serial0;
    if (!port) return;
    String raw = port->readStringUntil('\n');
    raw.trim();
    if (raw.length() == 0) return;

    // Handle Node ID provisioning: node <Node-1|Node-2|Node-3>
    if (raw.startsWith("node ") || raw.startsWith("NODE ")) {
        String nid = raw.substring(5);
        nid.trim();
        if (nid.startsWith("Node-") || nid.startsWith("NODE_")) {
            g_node_id = nid;
            Preferences prefs;
            if (prefs.begin("suara_meta", false)) {
                prefs.putString("node_id", g_node_id);
                prefs.end();
            }
            logBoth("[META] Saved node_id='%s' (device_id='%s')\n",
                    g_node_id.c_str(), cloudDeviceIdForNode(g_node_id));
        } else {
            logBoth("Usage: node <Node-1|Node-2|Node-3>\n");
        }
        return;
    }

    // Handle Verified Location provisioning: loc <Label> or loc <Label>|<lat>,<lon> or loc clear
    if (raw.startsWith("loc ") || raw.startsWith("LOC ")) {
        String args = raw.substring(4);
        args.trim();
        Preferences prefs;
        if (args.equalsIgnoreCase("clear")) {
            g_verified_location = "";
            g_loc_has_coords = false;
            g_loc_lat = 0.0;
            g_loc_lon = 0.0;
            if (prefs.begin("suara_meta", false)) {
                prefs.putString("loc_label", "");
                prefs.putBool("loc_has_xy", false);
                prefs.end();
            }
            logBoth("[META] Cleared verified location\n");
        } else {
            int sep = args.indexOf('|');
            if (sep > 0) {
                g_verified_location = args.substring(0, sep);
                g_verified_location.trim();
                String xy = args.substring(sep + 1);
                int comma = xy.indexOf(',');
                if (comma > 0) {
                    g_loc_lat = xy.substring(0, comma).toDouble();
                    g_loc_lon = xy.substring(comma + 1).toDouble();
                    g_loc_has_coords = true;
                }
            } else {
                g_verified_location = args;
                g_loc_has_coords = false;
            }
            if (prefs.begin("suara_meta", false)) {
                prefs.putString("loc_label", g_verified_location);
                prefs.putBool("loc_has_xy", g_loc_has_coords);
                prefs.putDouble("loc_lat", g_loc_lat);
                prefs.putDouble("loc_lon", g_loc_lon);
                prefs.end();
            }
            logBoth("[META] Saved verified location='%s' coords=%s (%.5f,%.5f)\n",
                    g_verified_location.c_str(), g_loc_has_coords ? "YES" : "NO", g_loc_lat, g_loc_lon);
        }
        return;
    }

    // Handle Isolated Preview ACK uplink provisioning: preview <URL>|<TOKEN> or preview off
    if (raw.startsWith("preview ") || raw.startsWith("PREVIEW ")) {
        String args = raw.substring(8);
        args.trim();
        Preferences prefs;
        if (args.equalsIgnoreCase("off")) {
            g_preview_url = "";
            g_preview_token = "";
            if (prefs.begin("suara_meta", false)) {
                prefs.putString("prev_url", "");
                prefs.putString("prev_tok", "");
                prefs.end();
            }
            logBoth("[PREVIEW] ACK uplink DISABLED\n");
        } else {
            int sep = args.indexOf('|');
            String u = (sep > 0) ? args.substring(0, sep) : "";
            String t = (sep > 0) ? args.substring(sep + 1) : "";
            u.trim(); t.trim();
            if (!isSafePreviewUrl(u) || t.length() == 0) {
                logBoth("[PREVIEW] REJECTED: use dedicated Preview /api/minute URL (never sonometri.vercel.app) and non-empty token\n");
            } else {
                g_preview_url = u;
                g_preview_token = t;
                if (prefs.begin("suara_meta", false)) {
                    prefs.putString("prev_url", g_preview_url);
                    prefs.putString("prev_tok", g_preview_token);
                    prefs.end();
                }
                logBoth("[PREVIEW] Saved isolated Preview endpoint '%s'\n", g_preview_url.c_str());
            }
        }
        return;
    }

    // Handle Cloud Push provisioning: cloud <URL>|<API_KEY>  or  cloud off
    if (raw.startsWith("cloud ") || raw.startsWith("CLOUD ")) {
        String args = raw.substring(6);
        args.trim();
        Preferences prefs;
        if (args.equalsIgnoreCase("off")) {
            g_cloud_url = "";
            g_cloud_key = "";
            if (prefs.begin("suara_net", false)) {
                prefs.putBool("cloud_off", true);
                prefs.putString("cloud_url", "");
                prefs.putString("cloud_key", "");
                prefs.end();
            }
            Serial.println("[CLOUD] Push DISABLED");
        } else {
            int sep = args.indexOf('|');
            g_cloud_url = (sep > 0) ? args.substring(0, sep) : args;
            g_cloud_key = (sep > 0) ? args.substring(sep + 1) : "";
            if (prefs.begin("suara_net", false)) {
                prefs.putBool("cloud_off", false);
                prefs.putString("cloud_url", g_cloud_url);
                prefs.putString("cloud_key", g_cloud_key);
                prefs.end();
            }
            Serial.printf("[CLOUD] Saved push endpoint '%s' (auth=%s)\n",
                          g_cloud_url.c_str(), g_cloud_key.length() ? "BEARER" : "NONE");
        }
        return;
    }

    // Handle WPA2-Enterprise Wi-Fi provisioning: wifi_eap <SSID>|<USERNAME>|<PASSWORD>[|peap|ttls_pap|ttls_mschapv2]
    if (raw.startsWith("wifi_eap ") || raw.startsWith("WIFI_EAP ")) {
        String args = raw.substring(9);
        int p1 = args.indexOf('|');
        int p2 = (p1 > 0) ? args.indexOf('|', p1 + 1) : -1;
        if (p1 > 0 && p2 > p1) {
            String ssid = args.substring(0, p1);
            String user = args.substring(p1 + 1, p2);
            int p3 = args.indexOf('|', p2 + 1);
            String pass = (p3 > p2) ? args.substring(p2 + 1, p3) : args.substring(p2 + 1);
            uint8_t method = 0; // PEAP default
            if (p3 > p2) {
                String m = args.substring(p3 + 1);
                m.toLowerCase();
                if (m == "ttls_pap" || m == "pap") method = 1;
                else if (m == "ttls_mschapv2" || m == "ttls") method = 2;
            }
            Preferences prefs;
            if (prefs.begin("suara_net", false)) {
                prefs.putBool("eap_en", true);
                prefs.putString("eap_ssid", ssid);
                prefs.putString("eap_user", user);
                prefs.putString("eap_pass", pass);
                prefs.putUChar("eap_method", method);
                prefs.end();
            }
            Serial.printf("[NET] Saved Enterprise EAP '%s' (user='%s') as LAST fallback priority.\n",
                          ssid.c_str(), user.c_str());
            if (WiFi.status() != WL_CONNECTED) {
                connectBestSavedWifi(false);
            } else {
                Serial.printf("[NET] Keeping active Priority Wi-Fi '%s' (IP=%s); Eduroam ready as fallback.\n",
                              WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
            }
        } else {
            Serial.println("Usage: wifi_eap <SSID>|<USERNAME>|<PASSWORD>[|peap|ttls_pap|ttls_mschapv2]");
        }
        return;
    }

    // Handle explicit backup slots: wifi2 <SSID>|<PASS> (Priority #3) and wifi3 <SSID>|<PASS> (Priority #4)
    if (raw.startsWith("wifi2 ") || raw.startsWith("WIFI2 ") || raw.startsWith("wifi3 ") || raw.startsWith("WIFI3 ")) {
        const bool isSlot3 = (raw[4] == '3');
        String args = raw.substring(6);
        int sep = args.indexOf('|');
        if (sep > 0) {
            String ssid = args.substring(0, sep);
            String pass = args.substring(sep + 1);
            Preferences prefs;
            if (prefs.begin("suara_net", false)) {
                prefs.putString(isSlot3 ? "psk3_ssid" : "psk2_ssid", ssid);
                prefs.putString(isSlot3 ? "psk3_pass" : "psk2_pass", pass);
                prefs.end();
            }
            logBoth("[NET] Saved Priority #%d PSK '%s'\n", isSlot3 ? 4 : 3, ssid.c_str());
        } else {
            logBoth("Usage: wifi2|wifi3 <SSID>|<PASSWORD>\n");
        }
        return;
    }

    // Handle adding extra backup PSK Wi-Fi without replacing Priority #2: wifi_add <SSID>|<PASS>
    if (raw.startsWith("wifi_add ") || raw.startsWith("WIFI_ADD ")) {
        String args = raw.substring(9);
        int sep = args.indexOf('|');
        if (sep > 0) {
            String ssid = args.substring(0, sep);
            String pass = args.substring(sep + 1);
            Preferences prefs;
            if (prefs.begin("suara_net", false)) {
                if (prefs.getString("psk2_ssid", "").length() == 0 || prefs.getString("psk2_ssid", "") == ssid) {
                    prefs.putString("psk2_ssid", ssid);
                    prefs.putString("psk2_pass", pass);
                    logBoth("[NET] Saved Priority #3 PSK '%s'\n", ssid.c_str());
                } else {
                    prefs.putString("psk3_ssid", ssid);
                    prefs.putString("psk3_pass", pass);
                    logBoth("[NET] Saved Priority #4 PSK '%s'\n", ssid.c_str());
                }
                prefs.end();
            }
        } else {
            logBoth("Usage: wifi_add <SSID>|<PASSWORD>\n");
        }
        return;
    }

    // Handle case-sensitive Wi-Fi provisioning command: wifi <ssid>|<pass>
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
            WiFi.disconnect(true, true);
            delay(100);
            WiFi.mode(WIFI_STA);
            WiFi.setSleep(false);
            WiFi.setTxPower(WIFI_POWER_15dBm);
            WiFi.begin(ssid.c_str(), pass.c_str());
            logBoth("[NET] Saved Priority #1 PSK & connecting STA to '%s'...\n", ssid.c_str());
        } else {
            logBoth("Usage: wifi <SSID>|<PASSWORD>\n");
        }
        return;
    }

    String cmd = raw;
    cmd.toLowerCase();

    if (cmd.startsWith("sim ")) {
        const uint8_t m = parseSimMode(cmd.substring(4));
        g_sim_mode.store(m, std::memory_order_relaxed);
        logBoth("[SIM] Validation test signal = %s (off|tone1k|lfn|impulsive|night|road)\n", simModeName(m));
    } else if (cmd == "sim") {
        logBoth("[SIM] Current mode = %s (usage: sim off|tone1k|lfn|impulsive|night|road)\n",
                simModeName(g_sim_mode.load(std::memory_order_relaxed)));
    } else if (cmd == "help") {
        Serial.println("Commands: help | status | ip | gps | hpf5 on/off | tinyml on/off | calshow | wifi <SSID>|<PASS> | node <Node-1|Node-2|Node-3> | loc <Label>|<lat,lon> | preview <URL>|<TOK> | pins | i2cscan | i2sraw | oled on/off | selftest | storage | csv");
    } else if (cmd == "gps") {
        const char* st = g_gps_fix ? "FIX" : (g_gps_nmea_count > 0 ? "NO_FIX" : "WAITING_NMEA");
        logBoth("[GPS] u-blox UART1 (RX=%d,TX=%d) status=%s nmea=%lu sats=%u lat=%.5f lon=%.5f\n",
                suara_pins::kGpsUartRxPin, suara_pins::kGpsUartTxPin, st,
                static_cast<unsigned long>(g_gps_nmea_count),
                static_cast<unsigned>(g_gps_sats), g_gps_lat, g_gps_lon);
    } else if (cmd == "tinyml on" || cmd == "tinyml true") {
        setTinyMlEnabled(true, true);
    } else if (cmd == "tinyml off" || cmd == "tinyml false") {
        setTinyMlEnabled(false, true);
    } else if (cmd == "tinyml toggle") {
        setTinyMlEnabled(!g_tinyml_enabled.load(std::memory_order_relaxed), true);
    } else if (cmd == "tinyml") {
        const bool en = g_tinyml_enabled.load(std::memory_order_relaxed);
        logBoth("[TINYML] Mode = %s (OLED 40..59s: %s)\n",
                en ? "ON" : "OFF",
                en ? "Sound Classifier" : "Freq & Time Characteristics");
    } else if (cmd == "hpf5 on" || cmd == "hpf5 true") {
        g_meter.setHpfOrder5Enabled(true);
        logBoth("[DSP] HPF Order-5 (fc=14 Hz) = TRUE (aktif)\n");
    } else if (cmd == "hpf5 off" || cmd == "hpf5 false") {
        g_meter.setHpfOrder5Enabled(false);
        logBoth("[DSP] HPF Order-5 (fc=14 Hz) = FALSE (bypass)\n");
    } else if (cmd == "hpf5") {
        logBoth("[DSP] HPF Order-5 (fc=14 Hz) = %s\n", g_meter.isHpfOrder5Enabled() ? "TRUE" : "FALSE");
    } else if (cmd == "calshow") {
        logBoth("[CAL] Layer1po=%.2f dB | user_offset=%.2f dB | HPF5=%s\n",
                suara_cal::Layer1po, g_meter.calibrationOffsetDb(),
                g_meter.isHpfOrder5Enabled() ? "TRUE" : "FALSE");
        for (size_t i = 0; i < suara_cal::kNumBands31; ++i) {
            logBoth("  Band[%02u] %7.1f Hz: Layer2=%+6.2f dB (Total=%+6.2f dB)\n",
                    static_cast<unsigned>(i), suara_dsp::kOctave31CentersHz[i],
                    suara_cal::kLayer2BandDb[i], suara_cal::Layer1po + suara_cal::kLayer2BandDb[i]);
        }
    } else if (cmd == "i2sraw") {
        logBoth("I2S slot=%c nz_l=%lu nz_r=%lu\n  L:", g_dbg_slot, static_cast<unsigned long>(g_dbg_nz_l), static_cast<unsigned long>(g_dbg_nz_r));
        for (int i = 0; i < 8; ++i) logBoth(" %ld", static_cast<long>(g_dbg_raw_l[i]));
        logBoth("\n  R:");
        for (int i = 0; i < 8; ++i) logBoth(" %ld", static_cast<long>(g_dbg_raw_r[i]));
        logBoth("\n");
    } else if (cmd == "dspcheck") {
        auto* fb = new oct31::Oct31FilterBank<false>();
        if (!fb) { logBoth("DSPCHECK OOM\n"); return; }
        logBoth("DSPCHECK sizeof(Oct31FilterBank)=%u bands=%u\n",
                static_cast<unsigned>(sizeof(*fb)), static_cast<unsigned>(oct31::kNumBands));
        static constexpr float kTestHz[6] = { 62.5f, 180.0f, 1000.0f, 2000.0f, 8000.0f, 20158.74f };
        float chunk[100];
        float out[oct31::kNumBands];
        for (int t = 0; t < 6; ++t) {
            fb->init(1.0f, suara_cal::kEnableHpfOrder5);
            const double w = 2.0 * 3.14159265358979323846 * static_cast<double>(kTestHz[t]) / 48000.0;
            uint32_t n = 0;
            uint64_t sum_us = 0, max_us = 0, cnt = 0;
            // 1.5 s warm-up + 0.5 s measurement (960 chunks of 100 samples)
            for (int c = 0; c < 960; ++c) {
                for (int i = 0; i < 100; ++i) chunk[i] = static_cast<float>(1.41421356 * sin(w * static_cast<double>(n++)));
                const uint64_t t0 = esp_timer_get_time();
                fb->processChunk(chunk, 100u);
                const uint64_t dt = esp_timer_get_time() - t0;
                if (c >= 720) { sum_us += dt; if (dt > max_us) max_us = dt; ++cnt; }
                if (c == 719) fb->resetAccumulators();
            }
            fb->getBandsDb(out, oct31::ReadMode::LEQ_WINDOW);
            int pk = 0;
            for (int b = 1; b < static_cast<int>(oct31::kNumBands); ++b) if (out[b] > out[pk]) pk = b;
            logBoth("  f=%.1fHz -> peak[%d]=%.1fHz (%.2fdBZ) avg=%luus max=%luus\n",
                    kTestHz[t], pk, oct31::kBandCenterHz[pk], out[pk],
                    static_cast<unsigned long>(cnt ? (sum_us / cnt) : 0ULL),
                    static_cast<unsigned long>(max_us));
            delay(2);
        }
        delete fb;
    } else if (cmd == "oled off") {
        g_oled_enabled = false;
        g_oled.setDisplayPower(false);
        Serial.println("OLED HW power + charge-pump OFF");
    } else if (cmd == "oled on") {
        g_oled_enabled = true;
        g_oled_ready = g_oled.begin(kOledUseSsd1306);
        Serial.printf("OLED re-init -> %s (0x%02X)\n", g_oled_ready ? "OK" : "FAIL", g_oled.address());
    } else if (cmd == "oled reinit") {
        Wire.end();
        delay(20);
        initAuxI2c();
        Serial.printf("OLED full bus reset + re-init -> %s (0x%02X)\n", g_oled_ready ? "OK" : "FAIL", g_oled.address());
    } else if (cmd == "i2cdebug") {
        Wire.end();
        pinMode(kOledI2cSdaPin, INPUT_PULLUP);
        pinMode(kOledI2cSclPin, INPUT_PULLUP);
        delay(5);
        const int sda_lvl = digitalRead(kOledI2cSdaPin);
        const int scl_lvl = digitalRead(kOledI2cSclPin);
        Serial.printf("I2C idle levels (with internal pull-up): SDA(GPIO%d)=%d SCL(GPIO%d)=%d\n",
                      kOledI2cSdaPin, sda_lvl, kOledI2cSclPin, scl_lvl);
        initAuxI2c();
        Serial.printf("Re-init OLED=%s (0x%02X)\n", g_oled_ready ? "OK" : "FAIL", g_oled.address());
    } else if (cmd == "micdiag") {
        g_mic_ready = false;
        delay(120);
        Serial.println("[DIAG] SUARA INMP441 Diagnostic");
        auto runTest = [](const char* name, uint32_t fs, bool msb, bool pulldown) {
            if (g_i2s_rx) { i2s_channel_disable(g_i2s_rx); i2s_del_channel(g_i2s_rx); g_i2s_rx = nullptr; }
            gpio_reset_pin(static_cast<gpio_num_t>(suara_pins::kI2sSckPin));
            gpio_reset_pin(static_cast<gpio_num_t>(suara_pins::kI2sWsPin));
            gpio_reset_pin(static_cast<gpio_num_t>(suara_pins::kI2sSdPin));
            i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
            cc.dma_desc_num = 8; cc.dma_frame_num = 256; cc.auto_clear = true;
            if (i2s_new_channel(&cc, nullptr, &g_i2s_rx) != ESP_OK) { Serial.printf("[%s] new_chan FAIL\n", name); return; }
            i2s_std_config_t sc = {
                .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(fs),
                .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
                .gpio_cfg = { I2S_GPIO_UNUSED, static_cast<gpio_num_t>(suara_pins::kI2sSckPin),
                              static_cast<gpio_num_t>(suara_pins::kI2sWsPin), I2S_GPIO_UNUSED,
                              static_cast<gpio_num_t>(suara_pins::kI2sSdPin), {false, false, false} },
            };
            sc.slot_cfg.bit_shift = !msb; // true = Philips (1-BCLK shift), false = MSB-justified
            sc.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;
            sc.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
            if (i2s_channel_init_std_mode(g_i2s_rx, &sc) != ESP_OK) { Serial.printf("[%s] init FAIL\n", name); return; }
            gpio_set_pull_mode(static_cast<gpio_num_t>(suara_pins::kI2sSdPin),
                               pulldown ? GPIO_PULLDOWN_ONLY : GPIO_FLOATING);
            i2s_channel_enable(g_i2s_rx);
            delay(150); // Allow full INMP441 83ms wakeup + settling
            static int32_t b[1024];
            size_t br = 0;
            // Discard first 2 buffers (wakeup transient)
            i2s_channel_read(g_i2s_rx, b, sizeof(b), &br, pdMS_TO_TICKS(100));
            i2s_channel_read(g_i2s_rx, b, sizeof(b), &br, pdMS_TO_TICKS(100));
            i2s_channel_read(g_i2s_rx, b, sizeof(b), &br, pdMS_TO_TICKS(100));
            const size_t np = br / (2u * sizeof(int32_t));
            int32_t lmin = 2147483647, lmax = -2147483647, rmin = 2147483647, rmax = -2147483647;
            uint32_t nzl = 0, nzr = 0;
            for (size_t i = 0; i < np; ++i) {
                int32_t l = b[i * 2u] >> 8;
                int32_t r = b[i * 2u + 1u] >> 8;
                if (l != 0 && l != -1) ++nzl;
                if (r != 0 && r != -1) ++nzr;
                if (l < lmin) lmin = l; if (l > lmax) lmax = l;
                if (r < rmin) rmin = r; if (r > rmax) rmax = r;
            }
            Serial.printf("[%s] fs=%lu | L: nz=%lu [%ld..%ld] p2p=%ld | R: nz=%lu [%ld..%ld] p2p=%ld\n",
                          name, static_cast<unsigned long>(fs),
                          static_cast<unsigned long>(nzl), static_cast<long>(lmin), static_cast<long>(lmax), static_cast<long>(lmax - lmin),
                          static_cast<unsigned long>(nzr), static_cast<long>(rmin), static_cast<long>(rmax), static_cast<long>(rmax - rmin));
            Serial.printf("  HEX L[0..3]: %08lX %08lX %08lX %08lX | R[0..3]: %08lX %08lX %08lX %08lX\n",
                          static_cast<unsigned long>(b[0]), static_cast<unsigned long>(b[2]),
                          static_cast<unsigned long>(b[4]), static_cast<unsigned long>(b[6]),
                          static_cast<unsigned long>(b[1]), static_cast<unsigned long>(b[3]),
                          static_cast<unsigned long>(b[5]), static_cast<unsigned long>(b[7]));
        };
        runTest("48k_PHILIPS_FLT", 48000, false, false);
        runTest("48k_PHILIPS_PD ", 48000, false, true);
        runTest("16k_PHILIPS_PD ", 16000, false, true);
        runTest("48k_MSB_PD     ", 48000, true,  true);
        if (g_i2s_rx) { i2s_channel_disable(g_i2s_rx); i2s_del_channel(g_i2s_rx); g_i2s_rx = nullptr; }
        g_mic_ready = initInmp441();
        Serial.println("[DIAG] Restored 48 kHz Philips");
    } else if (cmd == "rawdump") {
        g_mic_ready = false;
        delay(120);
        Serial.println("[DIAG] Deep Settled 6-Mode I2S Test");
        auto testSettled = [](const char* label, i2s_port_t port, uint32_t fs, bool b24, bool bclk_inv, bool ws_inv) {
            if (g_i2s_rx) { i2s_channel_disable(g_i2s_rx); i2s_del_channel(g_i2s_rx); g_i2s_rx = nullptr; }
            gpio_reset_pin(static_cast<gpio_num_t>(suara_pins::kI2sSckPin));
            gpio_reset_pin(static_cast<gpio_num_t>(suara_pins::kI2sWsPin));
            gpio_reset_pin(static_cast<gpio_num_t>(suara_pins::kI2sSdPin));
            i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(port, I2S_ROLE_MASTER);
            cc.dma_desc_num = 8; cc.dma_frame_num = 256; cc.auto_clear = true;
            if (i2s_new_channel(&cc, nullptr, &g_i2s_rx) != ESP_OK) { Serial.printf("[%s] new_chan FAIL\n", label); return; }
            i2s_std_config_t sc = {
                .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(fs),
                .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
                    b24 ? I2S_DATA_BIT_WIDTH_24BIT : I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
                .gpio_cfg = { I2S_GPIO_UNUSED, static_cast<gpio_num_t>(suara_pins::kI2sSckPin),
                              static_cast<gpio_num_t>(suara_pins::kI2sWsPin), I2S_GPIO_UNUSED,
                              static_cast<gpio_num_t>(suara_pins::kI2sSdPin), {false, bclk_inv, ws_inv} },
            };
            sc.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;
            sc.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
            if (i2s_channel_init_std_mode(g_i2s_rx, &sc) != ESP_OK) { Serial.printf("[%s] init FAIL\n", label); return; }
            gpio_set_pull_mode(static_cast<gpio_num_t>(suara_pins::kI2sSdPin), GPIO_PULLDOWN_ONLY);
            i2s_channel_enable(g_i2s_rx);
            // Actively drain DMA for 650 ms so INMP441 internal HPF settles 100%!
            static int32_t b[1024];
            size_t br = 0;
            const uint32_t t_end = millis() + 650u;
            while (millis() < t_end) {
                i2s_channel_read(g_i2s_rx, b, sizeof(b), &br, pdMS_TO_TICKS(50));
            }
            // Now capture 4 consecutive blocks (2048 stereo pairs = 42.6 ms @ 48 kHz)
            int32_t lmin = 2147483647, lmax = -2147483647;
            double sum_l = 0.0, sum_l2 = 0.0;
            uint32_t cnt = 0, big_cnt = 0;
            int32_t first16[16]{};
            uint32_t first8hex[8]{};
            for (int blk = 0; blk < 4; ++blk) {
                if (i2s_channel_read(g_i2s_rx, b, sizeof(b), &br, pdMS_TO_TICKS(100)) == ESP_OK && br > 0) {
                    const size_t np = br / (2u * sizeof(int32_t));
                    for (size_t i = 0; i < np; ++i) {
                        const int32_t raw32 = b[i * 2u];
                        const int32_t v = raw32 >> 8;
                        if (blk == 0 && i < 16u) first16[i] = v;
                        if (blk == 0 && i < 8u)  first8hex[i] = static_cast<uint32_t>(raw32);
                        if (v < lmin) lmin = v;
                        if (v > lmax) lmax = v;
                        if (v > 500 || v < -500) ++big_cnt;
                        sum_l += static_cast<double>(v);
                        sum_l2 += static_cast<double>(v) * static_cast<double>(v);
                        ++cnt;
                    }
                }
            }
            const double mean = (cnt > 0) ? (sum_l / cnt) : 0.0;
            const double var  = (cnt > 0) ? ((sum_l2 / cnt) - mean * mean) : 0.0;
            const double rms  = (var > 0.0) ? sqrt(var) : 0.0;
            Serial.printf("[%s] n=%lu min=%ld max=%ld rms=%.1f big(>500)=%lu\n",
                          label, static_cast<unsigned long>(cnt), static_cast<long>(lmin), static_cast<long>(lmax),
                          rms, static_cast<unsigned long>(big_cnt));
            Serial.print("  S16:");
            for (int i = 0; i < 16; ++i) Serial.printf(" %ld", static_cast<long>(first16[i]));
            Serial.print("\n  HEX:");
            for (int i = 0; i < 8; ++i) Serial.printf(" %08lX", static_cast<unsigned long>(first8hex[i]));
            Serial.println();
        };
        testSettled("I2S0_48k_32b    ", I2S_NUM_0, 48000, false, false, false);
        testSettled("I2S0_16k_32b    ", I2S_NUM_0, 16000, false, false, false);
        testSettled("I2S0_48k_24b    ", I2S_NUM_0, 48000, true,  false, false);
        testSettled("I2S1_48k_32b    ", I2S_NUM_1, 48000, false, false, false);
        testSettled("I2S0_48k_BCLKINV", I2S_NUM_0, 48000, false, true,  false);
        testSettled("I2S0_48k_WSINV  ", I2S_NUM_0, 48000, false, false, true);
        if (g_i2s_rx) { i2s_channel_disable(g_i2s_rx); i2s_del_channel(g_i2s_rx); g_i2s_rx = nullptr; }
        g_mic_ready = initInmp441();
        Serial.println("[DIAG] RAWDUMP DONE");
    } else if (cmd == "micscan") {
        g_mic_ready = false;
        delay(120);
        const int combos[][3] = {
            {40, 41, 1}, {41, 40, 1}, {40, 41, 2}, {41, 40, 2}, {42, 41, 1}, {41, 42, 1}, {40, 42, 1}, {39, 40, 1}
        };
        logBoth("[DIAG] INMP441 Pin Combination Scan\n");
        for (auto& c : combos) {
            uint32_t nzl = 0, nzr = 0; int32_t mn = 0, mx = 0;
            probeInmp441Pins(c[0], c[1], c[2], nzl, nzr, mn, mx);
            logBoth("  SCK=%2d WS=%2d SD=%2d -> nzL=%3lu nzR=%3lu range=[%ld..%ld]\n",
                    c[0], c[1], c[2], static_cast<unsigned long>(nzl), static_cast<unsigned long>(nzr),
                    static_cast<long>(mn), static_cast<long>(mx));
        }
        // Restore default pins
        if (g_i2s_rx) { i2s_channel_disable(g_i2s_rx); i2s_del_channel(g_i2s_rx); g_i2s_rx = nullptr; }
        g_mic_ready = initInmp441();
        logBoth("[DIAG] Restored SCK=40 WS=41 SD=1\n");
    } else if (cmd == "i2cscan") {
        Serial.printf("[DIAG] I2C Scan (SDA=%d, SCL=%d)\n", kOledI2cSdaPin, kOledI2cSclPin);
        int found = 0;
        for (uint8_t a = 1; a < 127; ++a) {
            if (i2cProbe(a)) {
                Serial.printf("  FOUND device at 0x%02X\n", a);
                ++found;
            }
        }
        if (found == 0) Serial.println("  (no I2C devices found)");
    } else if (cmd == "wifiscan") {
        logBoth("[NET] 2.4 GHz Wi-Fi Scan (with BSSID for WPS)\n");
        int n = WiFi.scanNetworks(false, false, false, 200);
        cacheScannedAps(n);
        for (int i = 0; i < n; ++i) {
            const auto auth = WiFi.encryptionType(i);
            const char* aname = (auth == WIFI_AUTH_OPEN) ? "OPEN" :
                                (auth == WIFI_AUTH_WPA2_ENTERPRISE) ? "WPA2_ENT" :
                                (auth == WIFI_AUTH_WPA3_ENT_192) ? "WPA3_ENT" :
                                (auth == WIFI_AUTH_WPA3_PSK || auth == WIFI_AUTH_WPA2_WPA3_PSK) ? "WPA3" : "WPA2";
            logBoth("  [%2d] %-24s BSSID=%s RSSI=%4d ch=%2d auth=%s\n",
                    i, WiFi.SSID(i).c_str(), WiFi.BSSIDstr(i).c_str(), WiFi.RSSI(i), WiFi.channel(i), aname);
        }
        WiFi.scanDelete();
        logBoth("Total APs: %d (cached %u for WPS)\n", n, static_cast<unsigned>(g_wifi_ap_count));
    } else if (cmd == "wifi_psk") {
        Preferences prefs;
        String ssid, pass;
        if (prefs.begin("suara_net", false)) {
            prefs.putBool("eap_en", false);
            ssid = prefs.getString("ssid", "");
            pass = prefs.getString("pass", "");
            prefs.end();
        }
        if (ssid.length() > 0) {
            WiFi.disconnect(true, true);
            delay(100);
            WiFi.mode(WIFI_STA);
            WiFi.setSleep(false);
            WiFi.setTxPower(WIFI_POWER_15dBm);
            WiFi.begin(ssid.c_str(), pass.c_str());
            Serial.printf("[NET] Switched back to PSK STA '%s'\n", ssid.c_str());
        } else {
            Serial.println("[NET] No saved PSK SSID in NVS");
        }
    } else if (cmd == "wifi_list") {
        Preferences prefs;
        if (prefs.begin("suara_net", true)) {
            logBoth("[NET] Saved Wi-Fi Priority Order\n");
            logBoth("  1) EAP Primary : '%s' (enabled=%s user='%s')\n",
                    prefs.getString("eap_ssid", "").c_str(),
                    prefs.getBool("eap_en", false) ? "YES" : "NO",
                    prefs.getString("eap_user", "").c_str());
            logBoth("  2) PSK Backup2 : '%s'\n", prefs.getString("ssid", kStaSsid).c_str());
            logBoth("  3) PSK Backup3 : '%s'\n", prefs.getString("psk2_ssid", "").c_str());
            logBoth("  4) PSK Last    : '%s'\n", prefs.getString("psk3_ssid", "").c_str());
            logBoth("  Preview URL    : '%s' (acked=%lu pending=%lu)\n",
                    g_preview_url.c_str(),
                    static_cast<unsigned long>(g_preview_acked.load(std::memory_order_relaxed)),
                    static_cast<unsigned long>(g_preview_pending.load(std::memory_order_relaxed)));
            prefs.end();
        }
    } else if (cmd == "cloudtest") {
        logBoth("[CLOUD] Legacy V7 push disabled in B200 PoC; use 'preview <URL>|<TOKEN>'\n");
    } else if (cmd == "ip") {
        logBoth("STA=%s SSID=%s IP=%s GW=%s RSSI=%d LAST_ERR=%s AP=%s\n",
                (WiFi.status() == WL_CONNECTED) ? "CONNECTED" : "CONNECTING",
                WiFi.SSID().c_str(),
                WiFi.localIP().toString().c_str(),
                WiFi.gatewayIP().toString().c_str(),
                (WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0,
                g_wifi_last_err.length() ? g_wifi_last_err.c_str() : "NONE",
                WiFi.softAPIP().toString().c_str());
    } else if (cmd == "csv") {
        Serial.print(g_storage.exportRecentCsv(32));
    } else if (cmd == "status") {
        String sj = buildStatusJson();
        Serial.println(sj);
        Serial0.println(sj);
    } else if (cmd == "pins") {
        printPinTable();
    } else if (cmd == "storage") {
        Serial.printf("LittleFS=%s records=%lu last_seq=%llu synced=%llu used=%u/%u B cap=%.1f days\n",
                      g_storage.mounted() ? "OK" : "FAIL",
                      static_cast<unsigned long>(g_storage.recordCount()),
                      static_cast<unsigned long long>(g_storage.lastSeq()),
                      static_cast<unsigned long long>(g_storage.lastSyncedSeq()),
                      static_cast<unsigned>(g_storage.usedBytes()),
                      static_cast<unsigned>(g_storage.totalBytes()),
                      g_storage.retentionDaysCapacity());
    } else if (cmd == "selftest") {
        Serial.println("[TEST] SUARA V7 Hardware Self-Test");
        Serial.printf("  Flash   : %u MiB\n", static_cast<unsigned>(ESP.getFlashChipSize() / (1024u * 1024u)));
        Serial.printf("  PSRAM   : %s (%u bytes free)\n", psramFound() ? "OK (OPI)" : "MISSING",
                      static_cast<unsigned>(ESP.getFreePsram()));
        Serial.printf("  INMP441 : %s\n", g_mic_ready ? "OK" : "FAIL");
        Serial.printf("  OV5640  : %s\n", g_cam_ready ? "OK" : "FAIL");
        Serial.printf("  Storage : %s (cap %.1f days)\n", g_storage.mounted() ? "OK" : "FAIL",
                      g_storage.retentionDaysCapacity());
        Serial.printf("  INA219  : %s\n", g_ina219_ready ? "DETECTED (0x40)" : "NOT POPULATED");
        Serial.printf("  RTC     : %s\n", g_rtc_ready ? "DETECTED (0x68)" : "NOT POPULATED");
        Serial.printf("  OLED1.3 : %s (0x%02X)\n", g_oled_ready ? "DETECTED" : "NOT POPULATED", g_oled.address());
    }
}

// Arduino setup() and loop()
static void sonometriHeartbeatTask(void*) {
    for (;;) {
        char line[256];
        const bool wifiOk = (WiFi.status() == WL_CONNECTED);
        snprintf(line, sizeof(line),
                 "SONO_ALIVE up_ms=%lu stage=%lu wifi=%u ip=%s utc_sync=%u phase=%lu rx_frames=%lu minute_frames=%lu overruns=%lu records_saved=%lu cal_off_x100=%ld user_cal=%u node=%s",
                 static_cast<unsigned long>(millis()),
                 static_cast<unsigned long>(g_sono_stage.load(std::memory_order_relaxed)),
                 static_cast<unsigned>(wifiOk),
                 wifiOk ? WiFi.localIP().toString().c_str() : "0.0.0.0",
                 static_cast<unsigned>(g_sono_ntp_ready.load(std::memory_order_relaxed)),
                 static_cast<unsigned long>(g_sono_measure_phase.load(std::memory_order_relaxed)),
                 static_cast<unsigned long>(g_sono_rx_frames.load(std::memory_order_relaxed)),
                 static_cast<unsigned long>(g_sono_minute_frames.load(std::memory_order_relaxed)),
                 static_cast<unsigned long>(g_sono_overruns.load(std::memory_order_relaxed)),
                 static_cast<unsigned long>(g_sono_saved.load(std::memory_order_relaxed)),
                 static_cast<long>(g_sono_cal_e2.load(std::memory_order_relaxed)),
                 static_cast<unsigned>(g_sono_user_cal.load(std::memory_order_relaxed)),
                 g_node_id.c_str());
        Serial.println(line);   // Native USB CDC or UART0.
#if ARDUINO_USB_CDC_ON_BOOT
        Serial0.println(line);  // Dedicated 3.3 V UART on GPIO43/44.
#endif
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}
// [FLOWCHART 0 - SEQUENTIAL HARDWARE STARTUP, WIFI, NTP SYNC, & TASK LAUNCH]
void setup() {
    Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxTimeoutMs(10);
    Serial0.begin(115200, SERIAL_8N1, suara_pins::kUart0RxPin, suara_pins::kUart0TxPin);
#endif
    g_sono_stage.store(1, std::memory_order_relaxed);
    g_task_loop = xTaskGetCurrentTaskHandle();
    xTaskCreatePinnedToCore(sonometriHeartbeatTask, "sono_log", 4096, nullptr, 1, &g_task_log, 1);
    delay(400);
    Serial.println("\n[BOOT] SUARA V7 ESP32-S3 (HPF Order-5 + Layer1po + Layer2 31-Band Cal)");
    Serial.printf("[CAL ] Layer1po=%.2f dB | HPF5=%s\n",
                  suara_cal::Layer1po, suara_cal::kEnableHpfOrder5 ? "TRUE" : "FALSE");

    g_state_mtx = xSemaphoreCreateMutex();
    g_cam_mtx   = xSemaphoreCreateMutex();
    g_snap_mtx  = xSemaphoreCreateMutex();
    g_queue_mtx = xSemaphoreCreateMutex();
    g_sonometri_minutes = xQueueCreate(4, sizeof(sonometri_poc::MinuteRecord));
    for (float& band : g_live_oct31) band = -120.0f;  // Display floor until first complete window.
    // Pure Time-Domain Audio-Only mode: skip allocating unused FFT tables, FFT snapshot, and camera JPEG buffers!

    Serial.printf("[MEM] Flash=%u MiB | PSRAM=%s (%u MiB) | SRAM Free=%u B\n",
                  static_cast<unsigned>(ESP.getFlashChipSize() / (1024u * 1024u)),
                  psramFound() ? "OPI OK" : "NONE",
                  static_cast<unsigned>(ESP.getPsramSize() / (1024u * 1024u)),
                  static_cast<unsigned>(ESP.getFreeHeap()));

    // SEQUENTIAL INIT STEP 1: OLED first so status is visible immediately
#if SUARA_ENABLE_OLED
    initAuxI2c();
    Serial.printf("[I2C] Aux I2C (SDA=%d,SCL=%d) | INA219=%s | RTC=%s | OLED=%s (0x%02X)\n",
                  kOledI2cSdaPin, kOledI2cSclPin,
                  g_ina219_ready ? "OK" : "N/A", g_rtc_ready ? "OK" : "N/A",
                  g_oled_ready ? "OK" : "N/A", g_oled.address());
    refreshOledDisplay();
#else
    g_ina219_ready = false;
    g_rtc_ready    = false;
    g_oled_ready   = false;
    g_oled_enabled = false;
#endif

    // SEQUENTIAL INIT STEP 2: Storage & NVS Metadata/Calibration
    g_sono_stage.store(2, std::memory_order_relaxed);
    g_storage.begin();
    Serial.printf("[FS ] LittleFS=%s | Capacity=%.1f days\n",
                  g_storage.mounted() ? "OK" : "FAIL", g_storage.retentionDaysCapacity());
    {
        Preferences prefs;
        if (prefs.begin("suara_meta", true)) {
            String savedNode = prefs.getString("node_id", sonometri_poc::kNodeId);
            if (savedNode.length() > 0) g_node_id = savedNode;
            g_verified_location = prefs.getString("loc_label", sonometri_poc::kVerifiedLocation);
            g_loc_has_coords = prefs.getBool("loc_has_xy", false);
            g_loc_lat = prefs.getDouble("loc_lat", 0.0);
            g_loc_lon = prefs.getDouble("loc_lon", 0.0);
            g_tinyml_enabled.store(prefs.getBool("tinyml_en", suara_tinyml::kDefaultTinyMlEnabled),
                                   std::memory_order_relaxed);
            prefs.end();
        }
        if (prefs.begin("suara_cal", true)) {
            const float off = prefs.getFloat("offset_db", 0.0f);
            const bool ucal = prefs.getBool("user_cal", false);
            prefs.end();
            g_meter.setCalibrationOffsetDb(off, ucal);
            g_sono_cal_e2.store(static_cast<int32_t>(lroundf(off * 100.0f)), std::memory_order_relaxed);
            g_sono_user_cal.store(ucal, std::memory_order_relaxed);
            Serial.printf("[CAL] Loaded NVS offset=%.2f dB (%s)\n", off, ucal ? "USER" : "FACTORY");
        }
    }
    g_cam_ready = false;

    // SEQUENTIAL INIT STEP 3: Wi-Fi (15 dBm clean power) & NTP BEFORE INMP441 init (prevents RF boot surge on mic!)
    sntp_set_time_sync_notification_cb([](struct timeval*) {
        g_sono_ntp_ready.store(true, std::memory_order_relaxed);
    });
    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
        if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
            g_wifi_last_err = "";
            ensureDnsServers();
            configTime(0, 0, "pool.ntp.org", "time.google.com", "time.nist.gov");
            logBoth("[NET] CONNECTED SSID='%s' IP=%s GW=%s DNS=%s RSSI=%d (NTP UTC syncing)\n",
                    WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(),
                    WiFi.gatewayIP().toString().c_str(), WiFi.dnsIP(0).toString().c_str(), WiFi.RSSI());
        } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            char eb[48];
            snprintf(eb, sizeof(eb), "reason=%u", static_cast<unsigned>(info.wifi_sta_disconnected.reason));
            g_wifi_last_err = eb;
            logBoth("[NET] DISCONNECTED %s\n", eb);
        }
    });
    {
        Preferences prefs;
        if (prefs.begin("suara_net", true)) {
            g_cloud_key = prefs.getString("cloud_key", "");
            prefs.end();
        }
        g_sono_stage.store(4, std::memory_order_relaxed);
        connectBestSavedWifi(true);
        g_wifi_last_failover_ms = millis();
        // Wait briefly (up to 6s) for Wi-Fi association to settle before waking INMP441
        const uint32_t wStart = millis();
        while (WiFi.status() != WL_CONNECTED && (millis() - wStart) < 6000u) {
            delay(100);
        }
    }

    // SEQUENTIAL INIT STEP 4: Wake INMP441 I2S0 cleanly after Wi-Fi association settles
    delay(150);
    g_mic_ready = initInmp441();
    g_sono_stage.store(g_mic_ready ? 5 : 6, std::memory_order_relaxed);
    g_sono_measure_phase.store(1, std::memory_order_relaxed); // Hardware ready -> enter UTC sync phase immediately
#if SUARA_ENABLE_OLED
    if (g_oled_ready && g_oled_enabled) refreshOledDisplay();
#endif
    Serial.printf("[MIC] INMP441 I2S0 (SCK=%d,WS=%d,SD=%d) -> %s\n",
                  suara_pins::kI2sSckPin, suara_pins::kI2sWsPin, suara_pins::kI2sSdPin,
                  g_mic_ready ? "OK" : "FAIL");

    pinMode(kTinyMlButtonPin, INPUT_PULLUP);
    Serial1.begin(9600, SERIAL_8N1, suara_pins::kGpsUartRxPin, suara_pins::kGpsUartTxPin);
    g_gps_uart_ready = true;
    Serial.printf("[GPS] u-blox UART1 ready (RX=GPIO%d, TX=GPIO%d, 9600 baud)\n",
                  suara_pins::kGpsUartRxPin, suara_pins::kGpsUartTxPin);
    setupWebServer();

    // Keep audio on Core 1 and cloud traffic on Core 0 with Wi-Fi.
    // 64-slot queue buffers up to 64 minutes of 1-minute UTC recaps (> 2x safety margin for 30-min offline recovery).
    g_sonometri_cloud_queue = xQueueCreate(64, sizeof(sonometri_poc::MinuteRecord));
    xTaskCreatePinnedToCore(audioDspTask,            "suara_audio",   8192, nullptr, 6, &g_task_audio, 1);
    xTaskCreatePinnedToCore(sonometriVercelMinuteTask,"sono_cloud",   8192, nullptr, 1, &g_task_cloud, 0);
    Serial.println("[CLI] Sequential B200 Ready. Commands: help | status | ip | i2sraw | micscan | wifi_list");
}

// [FLOWCHART 2B - MAIN LOOP: LOCAL CSV SAVE, OLED 10s SYNC, GPS, HTTP SERVER, & SERIAL CLI]
void loop() {
    // Step 6: Simpan CSV lokal, update OLED, baca GPS u-blox, layani HTTP/CLI, cek tombol BOOT (GPIO0)
    dspStep6_SaveLocalAndDisplayOled();
    pollUbloxGps();
    g_server.handleClient();
    handleSerialCli();

    const uint32_t now_ms = millis();
    static bool     s_btn_pressed = false;
    static uint32_t s_btn_down_ms = 0;
    const bool btnLow = (digitalRead(kTinyMlButtonPin) == LOW);
    if (btnLow && !s_btn_pressed) {
        s_btn_pressed = true;
        s_btn_down_ms = now_ms;
    } else if (!btnLow && s_btn_pressed) {
        s_btn_pressed = false;
        const uint32_t held_ms = now_ms - s_btn_down_ms;
        if (held_ms >= 60u && held_ms < 5000u) {
            setTinyMlEnabled(!g_tinyml_enabled.load(std::memory_order_relaxed), true);
        }
    }
#if SUARA_ENABLE_OLED
    static time_t   last_oled_sec = 0;
    static uint32_t last_oled_fallback_ms = 0;
    static uint32_t last_oled_probe_ms = 0;
    if (!g_oled_ready && (now_ms - last_oled_probe_ms >= 3000u)) {
        last_oled_probe_ms = now_ms;
        if (g_oled.begin(kOledUseSsd1306)) {
            g_oled_ready = true;
            Serial.printf("[OLED] Hot-plug detected at 0x%02X! Live display started.\n", g_oled.address());
        }
    }
    if (g_oled_ready && g_oled_enabled) {
        const time_t cur_sec = time(nullptr);
        if (cur_sec >= 1700000000L) {
            // Sinkron tepat ke pergantian detik UTC agar angka detik tidak pernah meloncat
            if (cur_sec != last_oled_sec) {
                last_oled_sec = cur_sec;
                refreshOledDisplay();
            }
        } else if (now_ms - last_oled_fallback_ms >= 1000u) {
            last_oled_fallback_ms = now_ms;
            refreshOledDisplay();
        }
    }
#endif

    static uint32_t last_1s_ms = 0;
    if (now_ms - last_1s_ms >= 1000u) {
        last_1s_ms = now_ms;
        if (!g_ina219_ready && ((now_ms / 1000u) % 5u == 0u)) {
            g_ina219_ready = i2cProbe(0x40);
        }
        if (g_ina219_ready) {
            if (!readIna219(g_bus_voltage_v, g_current_ma, g_power_mw)) {
                g_ina219_ready = false;
                g_bus_voltage_v = g_current_ma = g_power_mw = 0.0f;
            }
        }
        // Automatic Wi-Fi Priority Failover every 45s ONLY when disconnected
        if (WiFi.status() != WL_CONNECTED && (now_ms - g_wifi_last_failover_ms >= 45000u)) {
            g_wifi_last_failover_ms = now_ms;
            connectBestSavedWifi(false);
        }
    }
    delay(10);
}
