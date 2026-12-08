/*
 * ============================================================================
 * SUARA V7 — Autonomous Traffic Noise Monitoring & Audio-Visual TinyML
 * Target: ESP32-S3-WROOM-1-N16R8 CAM (16 MiB QIO Flash, 8 MiB Octal PSRAM)
 * ============================================================================
 * Arduino IDE Tools Settings (WAJIB):
 *   - Board            : ESP32S3 Dev Module
 *   - USB CDC On Boot  : Enabled
 *   - CPU Frequency    : 240MHz (WiFi)
 *   - Flash Mode       : QIO 80MHz
 *   - Flash Size       : 16MB (128Mb)
 *   - Partition Scheme : 16M Flash (3MB APP/9.9MB FATFS)  [atau Default 16MB]
 *   - PSRAM            : OPI PSRAM
 *   - Upload Speed     : 921600
 *
 * Pinout Reference: ESP32/pinplanning.md & pin_config.h (0 GPIO conflicts)
 *   - INMP441 I2S0     : SCK=GPIO40, WS=GPIO41, SD=GPIO1 (+ 100k pull-down)
 *   - OV5640 Camera    : XCLK=15, PCLK=13, VSYNC=6, HREF=7, SIOD=4, SIOC=5,
 *                        D0..D7=11,9,8,10,12,18,17,16
 *   - Aux I2C (INA219) : SDA=GPIO47, SCL=GPIO21 (auto-detected, optional)
 *   - GPS UART1        : RX=GPIO14, TX=GPIO2 (9600 baud, optional)
 * ============================================================================
 */

#include <Arduino.h>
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

#include "pin_config.h"
#include "acoustic_dsp.h"
#include "storage_31d.h"
#include "avnet_v7.h"
#include "oled_display.h"
#include "web_ui.h"

// ============================================================================
// Feature Toggle: Set 0 to disable OV5640 Camera & Computer Vision (Cool Audio-Only)
//                 Set 1 to re-enable OV5640 Camera & CV
// ============================================================================
#define SUARA_ENABLE_CAMERA_CV 0
#define SUARA_ENABLE_OLED      1

// Set true ONLY if you swap in a 0.96" SSD1306 OLED (default false = 1.3" SH1106)
static constexpr bool kOledUseSsd1306 = false;

// Conflict-free Aux I2C pins from pinplanning.md (100% isolated from OV5640 & INMP441)
static constexpr int kOledI2cSdaPin = suara_pins::kAuxI2cSdaPin; // GPIO47
static constexpr int kOledI2cSclPin = suara_pins::kAuxI2cSclPin; // GPIO21

// ============================================================================
// User Wi-Fi Configuration (SoftAP always active for offline field access)
// ============================================================================
static const char* kApSsid     = "SUARA-ESP32S3";
static const char* kApPass     = "suara1234";
static const char* kStaSsid    = ""; // Optional: fill to also join router
static const char* kStaPass    = "";

// ============================================================================
// Global Subsystems & State
// ============================================================================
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

// Contiguous 4096-sample snapshot handoff from Core 0 (I2S DMA) -> Core 1 (Spectral FFT Task)
static float*  g_fft_snap_buf = nullptr;
static double  g_fft_lf_snap[6] = {};
static volatile bool     g_fft_snap_ready = false;
static volatile uint32_t g_fft_compute_us = 0;

static suara_dsp::AcousticSnapshot g_latest_ac{};
static suara_ai::AvNetV7Output g_latest_ai{};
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
static volatile uint32_t g_dbg_nz_r = 0;

static float g_bus_voltage_v = 0.0f;
static float g_current_ma    = 0.0f;
static float g_power_mw      = 0.0f;

// 1-minute accumulator for 31-day persistent journal
struct MinuteAccum {
    double sum_a_lin = 0.0;
    double sum_c_lin = 0.0;
    double sum_z_lin = 0.0;
    float max_laf    = 0.0f;
    float max_lcpk   = 0.0f;
    uint32_t secs    = 0;
    uint32_t clips   = 0;
    uint16_t cnt_moto  = 0;
    uint16_t cnt_car   = 0;
    uint16_t cnt_truck = 0;
    uint16_t cnt_heavy = 0;
};
static MinuteAccum g_min_acc{};

// ============================================================================
// Hardware Init: INMP441 I2S0 (48 kHz, 32-bit STEREO BOTH slots + JTAG pin reset)
// ============================================================================
static bool initInmp441() {
    // Critical on ESP32-S3: release GPIO40/41 from default JTAG IOMUX function!
    gpio_reset_pin(static_cast<gpio_num_t>(suara_pins::kI2sSckPin));
    gpio_reset_pin(static_cast<gpio_num_t>(suara_pins::kI2sWsPin));
    gpio_reset_pin(static_cast<gpio_num_t>(suara_pins::kI2sSdPin));

    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 16;   // 16 x 256 / 48000 = 85.3 ms GDMA ring (2048 B/desc <= 4092 B max!)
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

// ============================================================================
// Hardware Init: OV5640 Onboard DVP Camera (PSRAM Frame Buffers)
// ============================================================================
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

// ============================================================================
// Optional Aux I2C Probe & INA219 Reader (Zero External Library Required)
// ============================================================================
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

static void refreshOledDisplay() {
    if (!g_oled_ready) return;
    suara_dsp::AcousticSnapshot ac_copy{};
    float dom_hz = 0.0f;
    float oct22[suara_dsp::kNumOctave22]{};
    int8_t wave64[suara_dsp::kWavePoints]{};
    suara_ai::AvNetV7Output ai_copy{};

    if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(10)) == pdTRUE) {
        ac_copy = g_latest_ac;
        dom_hz = g_live_dom_hz;
        memcpy(oct22, g_live_oct31 + 5u, sizeof(oct22));
        memcpy(wave64, g_live_wave64, sizeof(wave64));
        ai_copy = g_latest_ai;
        xSemaphoreGive(g_state_mtx);
    }

    // Alternate every 4 seconds between Page 1 (Spectrum + Waveform) and Page 2 (SLM Metrics or CV)
    const bool show_page2 = ((millis() / 4000u) % 2u) == 1u;
    if (show_page2) {
        String ip_str = (WiFi.status() == WL_CONNECTED)
                            ? WiFi.localIP().toString()
                            : WiFi.softAPIP().toString();
#if SUARA_ENABLE_CAMERA_CV
        const char* top_src = "BG";
        float best_p = 0.35f;
        if (ai_copy.prob_motorcycle > best_p) { best_p = ai_copy.prob_motorcycle; top_src = "MOTO"; }
        if (ai_copy.prob_car        > best_p) { best_p = ai_copy.prob_car;        top_src = "CAR"; }
        if (ai_copy.prob_truck      > best_p) { best_p = ai_copy.prob_truck;      top_src = "TRUCK"; }
        if (ai_copy.prob_heavy      > best_p) { best_p = ai_copy.prob_heavy;      top_src = "HEAVY"; }
        g_oled.renderVisionCvLive(g_cam_ready, ai_copy.measured_fps, ai_copy.inference_us,
                                  ac_copy.laeq_1s_db, ai_copy.detection_count,
                                  ai_copy.class_counts[suara_ai::kMotorcycle],
                                  ai_copy.class_counts[suara_ai::kCar],
                                  ai_copy.class_counts[suara_ai::kTruck],
                                  ai_copy.class_counts[suara_ai::kHeavyVehicle],
                                  top_src, ai_copy.tflite_loaded, ip_str.c_str());
#else
        g_oled.renderSlmMetricsLive(ac_copy.laeq_1s_db, ac_copy.laeq_session_db,
                                    ac_copy.lceq_1s_db, ac_copy.lzeq_1s_db,
                                    ac_copy.laf_db, ac_copy.las_db,
                                    ac_copy.l10_db, ac_copy.l50_db, ac_copy.l90_db,
                                    dom_hz, ip_str.c_str());
#endif
    } else {
        // Page 1: Live LAeq + Dominant Freq (Hz) + 22-band 1/3-Octave Bars + Soundwave
        g_oled.renderAcousticLive(ac_copy.laeq_1s_db, dom_hz, oct22, wave64);
    }
    if (!g_oled.ready()) {
        g_oled_ready = false; // Immediately stop flushing if OLED is unplugged -> zero WebServer stall!
    }
}

// ============================================================================
// Core 0 Real-Time Audio Acquisition & IEC 61672 DSP Task
// ============================================================================
static void audioDspTask(void* /*arg*/) {
    static int32_t dma_stereo[1024]; // 512 stereo pairs (L, R)
    static int32_t mono_buf[512];
    int locked_slot = -1; // Lock L(0) or R(1) once active INMP441 slot is detected (exact 10:52 WIB logic!)
    uint32_t samples_in_sec = 0;
    uint32_t blocks_since_spec = 0;

    while (true) {
        if (!g_mic_ready || !g_i2s_rx) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        size_t bytes_read = 0;
        if (i2s_channel_read(g_i2s_rx, dma_stereo, sizeof(dma_stereo), &bytes_read, pdMS_TO_TICKS(100)) == ESP_OK &&
            bytes_read > 0) {
            const size_t n_pairs = bytes_read / (2u * sizeof(int32_t));
            uint32_t nz_l = 0, nz_r = 0;
            uint64_t energy_l = 0, energy_r = 0;
            for (size_t i = 0; i < n_pairs; ++i) {
                const int32_t vl = dma_stereo[i * 2u] >> 8;
                const int32_t vr = dma_stereo[i * 2u + 1u] >> 8;
                if (vl != 0 && vl != -1) ++nz_l;
                if (vr != 0 && vr != -1) ++nz_r;
                if (locked_slot < 0) {
                    energy_l += static_cast<uint64_t>(vl >= 0 ? vl : -vl);
                    energy_r += static_cast<uint64_t>(vr >= 0 ? vr : -vr);
                }
                if (i < 8u) { g_dbg_raw_l[i] = vl; g_dbg_raw_r[i] = vr; }
            }
            g_dbg_nz_l = nz_l;
            g_dbg_nz_r = nz_r;
            if (locked_slot < 0) {
                if (nz_l > 64u && nz_l >= nz_r) locked_slot = 0;
                else if (nz_r > 64u && nz_r > nz_l) locked_slot = 1;
                else if (energy_l > 1000u || energy_r > 1000u) locked_slot = (energy_r > energy_l) ? 1 : 0;
            } else if (locked_slot == 0 && nz_l < 16u && nz_r > 128u) {
                locked_slot = 1; // Auto-failover if L/R pin moved to VDD
            } else if (locked_slot == 1 && nz_r < 16u && nz_l > 128u) {
                locked_slot = 0; // Auto-failover if L/R pin moved to GND
            }
            const size_t slot_off = (locked_slot == 1) ? 1u : 0u;
            for (size_t i = 0; i < n_pairs; ++i) {
                mono_buf[i] = dma_stereo[i * 2u + slot_off];
            }
            const size_t n = n_pairs;
            g_meter.processI2sBlock(mono_buf, n);
            samples_in_sec += static_cast<uint32_t>(n);
            ++blocks_since_spec;

            // Hand off contiguous 4096-sample snapshot to Core 1 spectrumTask every ~170 ms (ZERO FFT blocking here!)
            if (blocks_since_spec >= 16u) {
                blocks_since_spec = 0;
                if (g_fft_snap_buf && xSemaphoreTake(g_snap_mtx, 0) == pdTRUE) {
                    if (g_meter.copyFftSnapshot(g_fft_snap_buf, g_fft_lf_snap)) {
                        g_fft_snap_ready = true;
                    }
                    xSemaphoreGive(g_snap_mtx);
                }
            }

            if (samples_in_sec >= suara_dsp::kSampleRateHz) {
                const auto snap = g_meter.finalizeWindow();
                samples_in_sec = 0;

                if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(20)) == pdTRUE) {
                    g_latest_ac = snap;

                    // Accumulate 1-minute energy for 31-day local storage
                    if (snap.valid) {
                        g_min_acc.sum_a_lin += pow(10.0, snap.laeq_1s_db / 10.0);
                        g_min_acc.sum_c_lin += pow(10.0, snap.lceq_1s_db / 10.0);
                        g_min_acc.sum_z_lin += pow(10.0, snap.lzeq_1s_db / 10.0);
                        if (snap.laf_max_db > g_min_acc.max_laf) g_min_acc.max_laf = snap.laf_max_db;
                        if (snap.lc_peak_db > g_min_acc.max_lcpk) g_min_acc.max_lcpk = snap.lc_peak_db;
                        g_min_acc.clips += snap.clip_count;
                        g_min_acc.secs++;
                    }
                    xSemaphoreGive(g_state_mtx);
                }
            }
        }
    }
}

// ============================================================================
// Core 1 Dedicated Spectral Analyzer Task (LUT FFT + Welch EMA + Parabolic Peak)
// Completely decoupled from Core 0 I2S DMA -> 0% audio sample drops!
// ============================================================================
static void spectrumTask(void* /*arg*/) {
    float* local_snap = static_cast<float*>(
        heap_caps_calloc(suara_dsp::kFftSizeSpec, sizeof(float),
                         psramFound() ? (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : MALLOC_CAP_INTERNAL));
    double local_lf[6]{};

    while (true) {
        if (!g_fft_snap_ready || !local_snap || !g_fft_snap_buf) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        bool got = false;
        if (xSemaphoreTake(g_snap_mtx, pdMS_TO_TICKS(10)) == pdTRUE) {
            if (g_fft_snap_ready) {
                memcpy(local_snap, g_fft_snap_buf, suara_dsp::kFftSizeSpec * sizeof(float));
                memcpy(local_lf, g_fft_lf_snap, sizeof(local_lf));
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
            g_meter.analyzeSnapshot(local_snap, local_lf, dom_hz, oct31, wave64, fft96, top3_hz, top3_db);
            g_fft_compute_us = static_cast<uint32_t>(esp_timer_get_time() - t0);

            if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(10)) == pdTRUE) {
                g_live_dom_hz = dom_hz;
                memcpy(g_live_oct31, oct31, sizeof(oct31));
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

// ============================================================================
// Core 0 Vision + SUARA-AVNet-Tiny V7 Inference Task (Cool HW-JPEG 25-30 FPS)
// ============================================================================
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

// ============================================================================
// Dedicated Port 81 Color MJPEG Stream Server (Zero Software JPEG Encoding!)
// ============================================================================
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

// ============================================================================
// JSON Builders & Embedded Web Dashboard
// ============================================================================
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
             "\"hardware\":{\"mic_ok\":%s,\"mic_signal\":%s,\"cam_ok\":%s,\"ina219_ok\":%s,\"rtc_ok\":%s,\"oled_ok\":%s},"
             "\"acoustics\":{\"laeq_db\":%.2f,\"lceq_db\":%.2f,\"lzeq_db\":%.2f,"
             "\"laf_db\":%.2f,\"laf_max_db\":%.2f,\"lc_peak_db\":%.2f,\"clips\":%lu},"
             "\"ai\":{\"model\":\"SUARA-AVNet-Tiny-V7\",\"tflite_loaded\":%s,\"fps\":%.1f,\"stream_fps\":%.1f,\"infer_us\":%lu,"
             "\"counts\":{\"motorcycle\":%u,\"car\":%u,\"truck\":%u,\"heavy_vehicle\":%u},"
             "\"probs\":{\"motorcycle\":%.2f,\"car\":%.2f,\"truck\":%.2f,\"heavy_vehicle\":%.2f,"
             "\"background\":%.2f,\"unknown_residual\":%.2f},"
             "\"reconstructed_laeq\":{\"mute_motorcycle\":%.2f,\"mute_car\":%.2f,"
             "\"mute_truck\":%.2f,\"mute_heavy_vehicle\":%.2f}},"
             "\"storage\":{\"mounted\":%s,\"records\":%lu,\"last_seq\":%llu,\"last_synced_seq\":%llu,"
             "\"used_bytes\":%u,\"total_bytes\":%u,\"capacity_days\":%.1f},"
             "\"power\":{\"bus_v\":%.2f,\"current_ma\":%.1f,\"power_mw\":%.1f}"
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
             g_rtc_ready ? "true" : "false",
             g_oled_ready ? "true" : "false",
             ac.laeq_1s_db, ac.lceq_1s_db, ac.lzeq_1s_db,
             ac.laf_db, ac.laf_max_db, ac.lc_peak_db,
             static_cast<unsigned long>(ac.clip_count),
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
             g_bus_voltage_v, g_current_ma, g_power_mw);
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
        if (!g_server.hasArg("inline")) {
            g_server.sendHeader("Content-Disposition", "attachment; filename=\"suara_v7_history.csv\"");
        }
        g_server.send(200, "text/csv; charset=utf-8", g_storage.exportRecentCsv(120));
    });
    g_server.begin();
}

// ============================================================================
// Interactive Serial Diagnostics CLI (115200 baud)
// ============================================================================
static void printPinTable() {
    Serial.println("=== SUARA V7 ESP32-S3 N16R8 Pin Map (0 Conflicts) ===");
    for (size_t i = 0; i < suara_pins::kPinMapCount; ++i) {
        Serial.printf("  %-8s %-10s -> GPIO%-2d (%s)\n",
                      suara_pins::kPinMap[i].subsystem,
                      suara_pins::kPinMap[i].signal,
                      suara_pins::kPinMap[i].gpio,
                      suara_pins::kPinMap[i].active_default ? "ACTIVE" : "OPT/OFF");
    }
}

static String g_wifi_last_err = "";
static const char* kDefaultCloudUrl = "https://sonometri.vercel.app/api/ingest";
static String g_cloud_url     = kDefaultCloudUrl;
static String g_cloud_key     = "";
static uint32_t g_cloud_tx_ok  = 0;
static uint32_t g_cloud_tx_err = 0;
static int      g_cloud_last_code = 0;
static uint32_t g_wifi_last_failover_ms = 0;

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
            Serial.printf("[CLOUD] 1s POST %d OK (ok=%lu err=%lu LAeq=%.1f dBA spec=%s)\n",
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
    WiFi.setSleep(false);
    WiFi.setTxPower(WIFI_POWER_19_5dBm);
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
            WiFi.mode(WIFI_AP);
            WiFi.setSleep(false);
            WiFi.setTxPower(WIFI_POWER_15dBm);
            WiFi.softAP(kApSsid, kApPass);
            Serial.printf("[NET] SoftAP SSID='%s' PASS='%s' -> http://%s\n",
                          kApSsid, kApPass, WiFi.softAPIP().toString().c_str());
        }
        return;
    }

    WiFi.mode(WIFI_STA);
    WiFi.disconnect(true, false);
    delay(180);
    WiFi.setSleep(false);
    WiFi.setTxPower(WIFI_POWER_19_5dBm);
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    WiFi.scanDelete();

    int n = WiFi.scanNetworks(false, false, false, 250);
    Serial.printf("[NET] Wi-Fi scan found %d APs (2.4 GHz)\n", n);
    if (n > 0) cacheScannedAps(n);

    // 1) Try saved PSK networks FIRST in priority order
    for (int p = 0; p < 3; ++p) {
        if (psk_ssids[p].length() == 0) continue;
        for (int i = 0; i < n; ++i) {
            if (WiFi.SSID(i) == psk_ssids[p]) {
                int rssi = WiFi.RSSI(i);
                WiFi.scanDelete();
                WiFi.disconnect(true, true);
                delay(80);
                WiFi.begin(psk_ssids[p].c_str(), psk_passes[p].c_str());
                Serial.printf("[NET] Priority #%d PSK '%s' visible (RSSI=%d) -> connecting...\n",
                              p + 1, psk_ssids[p].c_str(), rssi);
                return;
            }
        }
    }

    // 2) LAST priority: Enterprise EAP (e.g. Eduroam) ONLY if no saved PSK AP was found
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
                Serial.printf("[NET] Fallback LAST priority EAP '%s' visible (RSSI=%d) -> connecting...\n",
                              exact_eap.c_str(), rssi);
                connectEnterpriseWifi(exact_eap, eap_user, eap_pass, eap_method);
                return;
            }
        }
    }

    WiFi.scanDelete();

    // None visible in scan yet: alternate between Priority #1 PSK and Enterprise EAP so we never deadlock
    static uint32_t s_blind_try = 0;
    bool try_eap_now = has_eap && ((psk_ssids[0].length() == 0) || ((s_blind_try & 1u) == 1u));
    ++s_blind_try;
    if (try_eap_now) {
        Serial.printf("[NET] Saved APs not in scan yet; trying EAP fallback '%s'...\n", eap_ssid.c_str());
        connectEnterpriseWifi(eap_ssid, eap_user, eap_pass, eap_method);
    } else if (psk_ssids[0].length() > 0) {
        WiFi.begin(psk_ssids[0].c_str(), psk_passes[0].c_str());
        Serial.printf("[NET] Saved APs not in scan yet; trying Priority #1 '%s'...\n", psk_ssids[0].c_str());
    }
}

static void handleSerialCli() {
    if (!Serial.available()) return;
    String raw = Serial.readStringUntil('\n');
    raw.trim();
    if (raw.length() == 0) return;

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

    // Handle adding extra backup PSK Wi-Fi without replacing Priority #1: wifi_add <SSID>|<PASS>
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
                    Serial.printf("[NET] Saved Priority #2 PSK '%s'\n", ssid.c_str());
                } else {
                    prefs.putString("psk3_ssid", ssid);
                    prefs.putString("psk3_pass", pass);
                    Serial.printf("[NET] Saved Priority #3 PSK '%s'\n", ssid.c_str());
                }
                prefs.end();
            }
        } else {
            Serial.println("Usage: wifi_add <SSID>|<PASSWORD>");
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
            WiFi.begin(ssid.c_str(), pass.c_str());
            Serial.printf("[NET] Saved Priority #1 PSK & connecting STA to '%s'...\n", ssid.c_str());
        } else {
            Serial.println("Usage: wifi <SSID>|<PASSWORD>");
        }
        return;
    }

    String cmd = raw;
    cmd.toLowerCase();

    if (cmd == "help") {
        Serial.println("Commands: help | status | ip | wifi <SSID>|<PASS> | pins | i2cscan | i2sraw | oled on/off | selftest | storage | csv");
    } else if (cmd == "i2sraw") {
        Serial.printf("I2S nz_l=%lu nz_r=%lu\n  L:", static_cast<unsigned long>(g_dbg_nz_l), static_cast<unsigned long>(g_dbg_nz_r));
        for (int i = 0; i < 8; ++i) Serial.printf(" %ld", static_cast<long>(g_dbg_raw_l[i]));
        Serial.print("\n  R:");
        for (int i = 0; i < 8; ++i) Serial.printf(" %ld", static_cast<long>(g_dbg_raw_r[i]));
        Serial.println();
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
        Serial.println("=== SUARA INTENSIVE INMP441 DIAGNOSTIC ===");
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
        Serial.println("=== Restored 48kHz Philips ===");
    } else if (cmd == "rawdump") {
        g_mic_ready = false;
        delay(120);
        Serial.println("=== DEEP SETTLED 6-MODE I2S TEST (600ms settle each) ===");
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
        Serial.println("=== RAWDUMP DONE ===");
    } else if (cmd == "micscan") {
        g_mic_ready = false;
        delay(120);
        const int combos[][3] = {
            {40, 41, 1}, {41, 40, 1}, {40, 41, 2}, {41, 40, 2}, {42, 41, 1}, {41, 42, 1}, {40, 42, 1}, {39, 40, 1}
        };
        Serial.println("=== INMP441 Pin Combination Scan ===");
        for (auto& c : combos) {
            uint32_t nzl = 0, nzr = 0; int32_t mn = 0, mx = 0;
            probeInmp441Pins(c[0], c[1], c[2], nzl, nzr, mn, mx);
            Serial.printf("  SCK=%2d WS=%2d SD=%2d -> nzL=%3lu nzR=%3lu range=[%ld..%ld]\n",
                          c[0], c[1], c[2], static_cast<unsigned long>(nzl), static_cast<unsigned long>(nzr),
                          static_cast<long>(mn), static_cast<long>(mx));
        }
        // Restore default pins
        if (g_i2s_rx) { i2s_channel_disable(g_i2s_rx); i2s_del_channel(g_i2s_rx); g_i2s_rx = nullptr; }
        g_mic_ready = initInmp441();
        Serial.println("=== Restored SCK=40 WS=41 SD=1 ===");
    } else if (cmd == "i2cscan") {
        Serial.printf("=== I2C Scan (SDA=%d, SCL=%d) ===\n", kOledI2cSdaPin, kOledI2cSclPin);
        int found = 0;
        for (uint8_t a = 1; a < 127; ++a) {
            if (i2cProbe(a)) {
                Serial.printf("  FOUND device at 0x%02X\n", a);
                ++found;
            }
        }
        if (found == 0) Serial.println("  (no I2C devices found)");
    } else if (cmd == "wifiscan") {
        Serial.println("=== 2.4 GHz Wi-Fi Scan (with BSSID for WPS) ===");
        int n = WiFi.scanNetworks(false, false, false, 200);
        cacheScannedAps(n);
        for (int i = 0; i < n; ++i) {
            const auto auth = WiFi.encryptionType(i);
            const char* aname = (auth == WIFI_AUTH_OPEN) ? "OPEN" :
                                (auth == WIFI_AUTH_WPA2_ENTERPRISE) ? "WPA2_ENT" :
                                (auth == WIFI_AUTH_WPA3_ENT_192) ? "WPA3_ENT" :
                                (auth == WIFI_AUTH_WPA3_PSK || auth == WIFI_AUTH_WPA2_WPA3_PSK) ? "WPA3" : "WPA2";
            Serial.printf("  [%2d] %-24s BSSID=%s RSSI=%4d ch=%2d auth=%s\n",
                          i, WiFi.SSID(i).c_str(), WiFi.BSSIDstr(i).c_str(), WiFi.RSSI(i), WiFi.channel(i), aname);
        }
        WiFi.scanDelete();
        Serial.printf("Total APs: %d (cached %u for WPS)\n", n, static_cast<unsigned>(g_wifi_ap_count));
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
            Serial.println("=== Saved Wi-Fi Priority Order ===");
            Serial.printf("  1) PSK Primary : '%s'\n", prefs.getString("ssid", kStaSsid).c_str());
            Serial.printf("  2) PSK Backup2 : '%s'\n", prefs.getString("psk2_ssid", "").c_str());
            Serial.printf("  3) PSK Backup3 : '%s'\n", prefs.getString("psk3_ssid", "").c_str());
            Serial.printf("  4) LAST EAP    : '%s' (enabled=%s user='%s')\n",
                          prefs.getString("eap_ssid", "").c_str(),
                          prefs.getBool("eap_en", false) ? "YES" : "NO",
                          prefs.getString("eap_user", "").c_str());
            Serial.printf("  Cloud URL      : '%s' (tx_ok=%lu tx_err=%lu last_code=%d)\n",
                          g_cloud_url.c_str(), static_cast<unsigned long>(g_cloud_tx_ok),
                          static_cast<unsigned long>(g_cloud_tx_err), g_cloud_last_code);
            prefs.end();
        }
    } else if (cmd == "cloudtest") {
        Serial.printf("[CLOUD] Triggering immediate direct POST to '%s'...\n", g_cloud_url.c_str());
        pushLiveNowToCloud();
    } else if (cmd == "ip") {
        Serial.printf("STA=%s SSID=%s IP=%s GW=%s RSSI=%d LAST_ERR=%s AP=%s\n",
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
        Serial.println(buildStatusJson());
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
        Serial.println("=== SUARA V7 HARDWARE SELF-TEST ===");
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

// ============================================================================
// Arduino setup() & loop()
// ============================================================================
void setup() {
    Serial.begin(115200);
    delay(400);
    Serial.println("\n====================================================");
    Serial.println("  SUARA V7 — ESP32-S3 WROOM N16R8 CAM (Arduino IDE)");
    Serial.println("====================================================");

    g_state_mtx = xSemaphoreCreateMutex();
    g_cam_mtx   = xSemaphoreCreateMutex();
    g_snap_mtx  = xSemaphoreCreateMutex();
    g_meter.initFftTables();
    g_fft_snap_buf = static_cast<float*>(
        heap_caps_calloc(suara_dsp::kFftSizeSpec, sizeof(float),
                         psramFound() ? (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : MALLOC_CAP_INTERNAL));
    g_preview_jpg = static_cast<uint8_t*>(
        heap_caps_calloc(1, kMaxJpegBytes, psramFound() ? MALLOC_CAP_SPIRAM : MALLOC_CAP_INTERNAL));

    Serial.printf("[MEM] Flash=%u MiB | PSRAM=%s (%u MiB) | SRAM Free=%u B\n",
                  static_cast<unsigned>(ESP.getFlashChipSize() / (1024u * 1024u)),
                  psramFound() ? "OPI OK" : "NONE",
                  static_cast<unsigned>(ESP.getPsramSize() / (1024u * 1024u)),
                  static_cast<unsigned>(ESP.getFreeHeap()));

    g_storage.begin();
    Serial.printf("[FS ] LittleFS=%s | Capacity=%.1f days (96B/min)\n",
                  g_storage.mounted() ? "OK" : "FAIL", g_storage.retentionDaysCapacity());

#if SUARA_ENABLE_OLED
    initAuxI2c();
    Serial.printf("[I2C] Aux I2C (SDA=%d,SCL=%d) | INA219=%s | RTC=%s | OLED=%s (0x%02X)\n",
                  kOledI2cSdaPin, kOledI2cSclPin,
                  g_ina219_ready ? "OK" : "N/A", g_rtc_ready ? "OK" : "N/A",
                  g_oled_ready ? "OK" : "N/A", g_oled.address());
#else
    g_ina219_ready = false;
    g_rtc_ready    = false;
    g_oled_ready   = false;
    g_oled_enabled = false;
    Serial.println("[OLED] DISABLED (SUARA_ENABLE_OLED=0, Pure Audio-Only Mode)");
#endif

    g_mic_ready = initInmp441();
    Serial.printf("[MIC] INMP441 I2S0 (SCK=%d,WS=%d,SD=%d) -> %s\n",
                  suara_pins::kI2sSckPin, suara_pins::kI2sWsPin, suara_pins::kI2sSdPin,
                  g_mic_ready ? "OK" : "FAIL");
    {
        Preferences prefs;
        if (prefs.begin("suara_cal", true)) {
            const float off = prefs.getFloat("offset_db", 0.0f);
            const bool ucal = prefs.getBool("user_cal", false);
            prefs.end();
            g_meter.setCalibrationOffsetDb(off, ucal);
            Serial.printf("[CAL] Loaded NVS offset=%.2f dB (%s)\n", off, ucal ? "USER" : "FACTORY");
        }
    }

#if SUARA_ENABLE_CAMERA_CV
    g_cam_ready = initCamera();
    Serial.printf("[CAM] OV5640 DVP -> %s\n", g_cam_ready ? "OK" : "FAIL");
#else
    g_cam_ready = false;
    Serial.println("[CAM] OV5640 & Computer Vision DISABLED (SUARA_ENABLE_CAMERA_CV=0, Cool Audio-Only Mode)");
#endif

    // Wi-Fi event telemetry for clean diagnostics (never prints credentials)
    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
        if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
            g_wifi_last_err = "";
            ensureDnsServers();
            Serial.printf("[NET] CONNECTED SSID='%s' IP=%s GW=%s DNS=%s RSSI=%d\n",
                          WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(),
                          WiFi.gatewayIP().toString().c_str(), WiFi.dnsIP(0).toString().c_str(), WiFi.RSSI());
        } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
            char eb[48];
            snprintf(eb, sizeof(eb), "reason=%u", static_cast<unsigned>(info.wifi_sta_disconnected.reason));
            g_wifi_last_err = eb;
        }
    });

    // Auto-load Cloud URL + connect Wi-Fi using Priority Order (Saved PSK first, Eduroam LAST)
    {
        Preferences prefs;
        if (prefs.begin("suara_net", true)) {
            String saved_url = prefs.getString("cloud_url", "");
            if (saved_url.length() > 0) g_cloud_url = saved_url;
            else if (!prefs.getBool("cloud_off", false)) g_cloud_url = kDefaultCloudUrl;
            else g_cloud_url = "";
            g_cloud_key = prefs.getString("cloud_key", "");
            prefs.end();
        }
        Serial.printf("[CLOUD] Endpoint='%s'\n", g_cloud_url.c_str());
        connectBestSavedWifi(true);
        g_wifi_last_failover_ms = millis();
    }
    setupWebServer();
#if SUARA_ENABLE_CAMERA_CV
    startCameraStreamServer();
#endif

    // Core 0 (Priority 4): Zero-drop real-time 48 kHz I2S DMA + IEC 61672-1 A/C/Z & 6 kHz LF filterbank
    // Core 1 (Priority 1): Precomputed-LUT 4096-pt FFT + Welch EMA + Consistent 1-second HTTPS Cloud Push
    xTaskCreatePinnedToCore(audioDspTask,  "suara_audio", 8192,  nullptr, 4, nullptr, 0);
    xTaskCreatePinnedToCore(spectrumTask,  "suara_spec",  8192,  nullptr, 1, nullptr, 1);
    xTaskCreatePinnedToCore(cloudPushTask, "suara_cloud", 10240, nullptr, 1, nullptr, 1);
#if SUARA_ENABLE_CAMERA_CV
    xTaskCreatePinnedToCore(visionAiTask, "suara_ai",    8192, nullptr, 2, nullptr, 0);
#endif

    Serial.println("[CLI] Type 'help', 'status', 'pins', 'selftest', or 'storage'");
}

void loop() {
    g_server.handleClient();
    handleSerialCli();

    const uint32_t now_ms = millis();
#if SUARA_ENABLE_OLED
    static uint32_t last_oled_ms = 0;
    static uint32_t last_oled_probe_ms = 0;
    if (!g_oled_ready && (now_ms - last_oled_probe_ms >= 3000u)) {
        last_oled_probe_ms = now_ms;
        if (g_oled.begin(kOledUseSsd1306)) {
            g_oled_ready = true;
            Serial.printf("[OLED] Hot-plug detected at 0x%02X! Live display started.\n", g_oled.address());
        }
    }
    if (g_oled_ready && g_oled_enabled && (now_ms - last_oled_ms >= 125u)) {
        last_oled_ms = now_ms;
        refreshOledDisplay();
    }
#endif

    static uint32_t last_1s_ms = 0;
    if (now_ms - last_1s_ms >= 1000u) {
        last_1s_ms = now_ms;

        if (g_ina219_ready) {
            readIna219(g_bus_voltage_v, g_current_ma, g_power_mw);
        }

        // Flush 1-minute record to 31-day local storage
        bool do_flush = false;
        suara_store::MeasurementRecord96 rec{};
        if (xSemaphoreTake(g_state_mtx, pdMS_TO_TICKS(20)) == pdTRUE) {
            if (g_min_acc.secs >= 60u) {
                do_flush = true;
                const double inv = 1.0 / static_cast<double>(g_min_acc.secs);
                rec.epoch_s = now_ms / 1000u;
                rec.laeq_db = static_cast<float>(10.0 * log10(g_min_acc.sum_a_lin * inv + 1e-12));
                rec.lceq_db = static_cast<float>(10.0 * log10(g_min_acc.sum_c_lin * inv + 1e-12));
                rec.lzeq_db = static_cast<float>(10.0 * log10(g_min_acc.sum_z_lin * inv + 1e-12));
                rec.laf_max_db = g_min_acc.max_laf;
                rec.lc_peak_db = g_min_acc.max_lcpk;
                rec.laeq_no_moto_db  = g_latest_ai.laeq_muted_motorcycle_db;
                rec.laeq_no_heavy_db = g_latest_ai.laeq_muted_heavy_db;
                rec.cnt_motorcycle = g_min_acc.cnt_moto;
                rec.cnt_car        = g_min_acc.cnt_car;
                rec.cnt_truck      = g_min_acc.cnt_truck;
                rec.cnt_heavy      = g_min_acc.cnt_heavy;
                rec.prob_motorcycle = static_cast<uint8_t>(g_latest_ai.prob_motorcycle * 255.0f);
                rec.prob_car        = static_cast<uint8_t>(g_latest_ai.prob_car * 255.0f);
                rec.prob_truck      = static_cast<uint8_t>(g_latest_ai.prob_truck * 255.0f);
                rec.prob_heavy      = static_cast<uint8_t>(g_latest_ai.prob_heavy * 255.0f);
                rec.prob_background = static_cast<uint8_t>(g_latest_ai.prob_background * 255.0f);
                rec.prob_unknown    = static_cast<uint8_t>(g_latest_ai.prob_unknown * 255.0f);
                rec.active_mask     = g_latest_ai.active_acoustic_mask;
                rec.model_mode      = g_latest_ai.tflite_loaded ? 1u : 0u;
                rec.bus_voltage_v   = g_bus_voltage_v;
                rec.power_mw        = g_power_mw;
                rec.flags = (g_mic_ready ? 1u : 0u) |
                            (g_cam_ready ? 2u : 0u) |
                            (g_ina219_ready ? 4u : 0u) |
                            (g_rtc_ready ? 8u : 0u) |
                            (g_min_acc.clips > 0 ? 16u : 0u);
                g_min_acc = MinuteAccum{};
            }
            xSemaphoreGive(g_state_mtx);
        }

        if (do_flush) {
            g_storage.append(rec);
        }

        // Automatic Wi-Fi Priority Failover every 45s when disconnected (gives PEAP + DHCP time to finish)
        if (WiFi.status() != WL_CONNECTED && (now_ms - g_wifi_last_failover_ms >= 45000u)) {
            g_wifi_last_failover_ms = now_ms;
            connectBestSavedWifi(false);
        }
    }
    delay(5);
}
