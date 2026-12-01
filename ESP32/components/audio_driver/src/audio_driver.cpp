#include "audio_driver.h"
#include "board_config.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>
#include <vector>

#ifdef ESP_PLATFORM
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
static const char* kTag = "audio_driver";
#else
#include <chrono>
#endif

namespace suara {
namespace audio {

namespace {
constexpr double kTwoPi = 6.283185307179586476925286766559;
constexpr double kSqrt2 = 1.4142135623730950488016887242097;
constexpr double kPcm24FullScalePeak = 8388608.0; // 2^23
} // namespace

AudioDriver::AudioDriver() = default;

AudioDriver::~AudioDriver() {
    deinit();
}

int64_t AudioDriver::monotonicTimeUs() const {
#ifdef ESP_PLATFORM
    return esp_timer_get_time();
#else
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
#endif
}

bool AudioDriver::init(const AudioDriverConfig& cfg) {
    if (initialized_) {
        deinit();
    }
    cfg_ = cfg;
    if (cfg_.sck_pin < 0) cfg_.sck_pin = board::kI2sSckPin;
    if (cfg_.ws_pin  < 0) cfg_.ws_pin  = board::kI2sWsPin;
    if (cfg_.sd_pin  < 0) cfg_.sd_pin  = board::kI2sSdPin;
    if (cfg_.sample_rate_hz == 0) cfg_.sample_rate_hz = kDefaultSampleRateHz;

    integrity_ = AudioIntegrityMonitor(cfg_.sample_rate_hz);
    seq_counter_ = 0;
    sample_index_ = 0;
    phase_rad_ = 0.0;

#ifdef ESP_PLATFORM
    if (cfg_.source_mode == AudioSourceMode::I2S_HARDWARE) {
        // Allocate stereo DMA buffer (2 slots per frame: Left + Right) so we can
        // diagnose BOTH I2S slots and auto-select whichever slot carries INMP441 data
        dma_raw_buf_ = static_cast<uint32_t*>(
            heap_caps_calloc(kBlockSamples * 2u, sizeof(uint32_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
        if (!dma_raw_buf_) {
            ESP_LOGE(kTag, "Failed to allocate internal DMA buffer for I2S");
            return false;
        }

        i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
        chan_cfg.dma_desc_num = cfg_.dma_desc_num;
        chan_cfg.dma_frame_num = cfg_.dma_frame_num;
        chan_cfg.auto_clear = true;

        i2s_chan_handle_t rx_handle = nullptr;
        esp_err_t err = i2s_new_channel(&chan_cfg, nullptr, &rx_handle);
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "i2s_new_channel failed: %s", esp_err_to_name(err));
            heap_caps_free(dma_raw_buf_);
            dma_raw_buf_ = nullptr;
            return false;
        }

        // Release pins from any alternate IOMUX function (critical on ESP32-S3 for JTAG GPIO39-42!)
        gpio_reset_pin(static_cast<gpio_num_t>(cfg_.sck_pin));
        gpio_reset_pin(static_cast<gpio_num_t>(cfg_.ws_pin));
        gpio_reset_pin(static_cast<gpio_num_t>(cfg_.sd_pin));

        // ESP32-S3 has no APLL; use default PLL_160M clock source.
        // Use STEREO (BOTH slots) to avoid ESP32-S3 mono slot-mask quirks & diagnose L/R directly!
        i2s_std_config_t std_cfg{};
        std_cfg.clk_cfg.sample_rate_hz = cfg_.sample_rate_hz;
        std_cfg.clk_cfg.clk_src = I2S_CLK_SRC_DEFAULT;
        std_cfg.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
        std_cfg.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
        std_cfg.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;
        std_cfg.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
        std_cfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
        std_cfg.gpio_cfg.bclk = static_cast<gpio_num_t>(cfg_.sck_pin);
        std_cfg.gpio_cfg.ws   = static_cast<gpio_num_t>(cfg_.ws_pin);
        std_cfg.gpio_cfg.dout = I2S_GPIO_UNUSED;
        std_cfg.gpio_cfg.din  = static_cast<gpio_num_t>(cfg_.sd_pin);
        std_cfg.gpio_cfg.invert_flags.mclk_inv = false;
        std_cfg.gpio_cfg.invert_flags.bclk_inv = false;
        std_cfg.gpio_cfg.invert_flags.ws_inv   = false;

        err = i2s_channel_init_std_mode(rx_handle, &std_cfg);
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "i2s_channel_init_std_mode failed: %s", esp_err_to_name(err));
            i2s_del_channel(rx_handle);
            heap_caps_free(dma_raw_buf_);
            dma_raw_buf_ = nullptr;
            return false;
        }
        // Enable internal ~45k pull-down on I2S SD so an unconnected mic pin
        // reads clean 0 instead of floating into rail-to-rail clipping spikes
        gpio_set_pull_mode(static_cast<gpio_num_t>(cfg_.sd_pin), GPIO_PULLDOWN_ONLY);
        i2s_rx_handle_ = rx_handle;
    }
#else
    if (cfg_.source_mode == AudioSourceMode::I2S_HARDWARE) {
        cfg_.source_mode = AudioSourceMode::HOST_SIMULATED;
    }
#endif

    initialized_ = true;
    return true;
}

bool AudioDriver::start() {
    if (!initialized_) return false;
    if (running_) return true;

#ifdef ESP_PLATFORM
    if (i2s_rx_handle_) {
        esp_err_t err = i2s_channel_enable(static_cast<i2s_chan_handle_t>(i2s_rx_handle_));
        if (err != ESP_OK) {
            ESP_LOGE(kTag, "i2s_channel_enable failed: %s", esp_err_to_name(err));
            return false;
        }
    }
#endif
    running_ = true;
    return true;
}

void AudioDriver::stop() {
    if (!running_) return;
#ifdef ESP_PLATFORM
    if (i2s_rx_handle_) {
        i2s_channel_disable(static_cast<i2s_chan_handle_t>(i2s_rx_handle_));
    }
#endif
    running_ = false;
}

void AudioDriver::deinit() {
    stop();
#ifdef ESP_PLATFORM
    if (i2s_rx_handle_) {
        i2s_del_channel(static_cast<i2s_chan_handle_t>(i2s_rx_handle_));
        i2s_rx_handle_ = nullptr;
    }
    if (dma_raw_buf_) {
        heap_caps_free(dma_raw_buf_);
        dma_raw_buf_ = nullptr;
    }
#endif
    initialized_ = false;
}

void AudioDriver::setSelfTestConfig(const SelfTestSignalConfig& cfg) {
    self_test_ = cfg;
    if (self_test_.enabled) {
        cfg_.source_mode = AudioSourceMode::DIGITAL_SELF_TEST;
    }
}

void AudioDriver::generateSelfTestBlock(AudioBlock& out_block) {
    out_block.seq = ++seq_counter_;
    out_block.timestamp_us =
        static_cast<int64_t>((static_cast<double>(sample_index_) * 1e6) /
                             static_cast<double>(cfg_.sample_rate_hz));
    out_block.sample_rate_hz = cfg_.sample_rate_hz;
    out_block.count = static_cast<uint16_t>(kBlockSamples);
    out_block.discontinuity = false;
    out_block.self_test = true;

    if (self_test_.custom_generator) {
        self_test_.custom_generator(out_block.samples, kBlockSamples, sample_index_);
    } else if (self_test_.silence) {
        std::memset(out_block.samples, 0, sizeof(out_block.samples));
    } else {
        // Exact RMS dBFS -> peak amplitude conversion:
        // dBFS_rms = 20*log10(Vrms / (FS_peak / sqrt(2))) => Vpeak = 10^(dBFS/20) * FS_peak
        // Note: For a full-scale sine wave (peak = 2^23), RMS = 2^23/sqrt(2) => 0 dBFS sine RMS!
        // Standard AES17/IEC definition: 0 dBFS sine has peak = 2^23 and RMS = 2^23/sqrt(2).
        // Let's also note: if dBFS is referenced to full-scale square wave (FS_peak), a 0 dBFS
        // sine has RMS = -3.0103 dBFS; INMP441 datasheet specifies -26 dBFS @ 94 dB SPL using
        // sine full-scale (peak = 10^(-26/20) * 2^23, RMS = peak / sqrt(2)).
        const double peak_amp =
            std::pow(10.0, self_test_.level_dbfs_rms / 20.0) * kPcm24FullScalePeak;
        const double dphi = kTwoPi * self_test_.freq_hz / static_cast<double>(cfg_.sample_rate_hz);
        for (size_t i = 0; i < kBlockSamples; ++i) {
            double v = peak_amp * std::sin(phase_rad_);
            phase_rad_ += dphi;
            if (phase_rad_ >= kTwoPi) phase_rad_ -= kTwoPi;
            if (v > static_cast<double>(kPcm24MaxPositive)) v = static_cast<double>(kPcm24MaxPositive);
            if (v < static_cast<double>(kPcm24MinNegative)) v = static_cast<double>(kPcm24MinNegative);
            // Exercise exact 32-bit slot pack + 24-bit sign-extension path
            uint32_t slot = packPcm24ToSlot32(static_cast<int32_t>(std::llround(v)));
            out_block.samples[i] = extractPcm24FromSlot32(slot);
        }
        (void)kSqrt2;
    }

    sample_index_ += kBlockSamples;
    integrity_.observeAcquiredBlock(out_block, false);
}

bool AudioDriver::readBlock(AudioBlock& out_block, uint32_t timeout_ms) {
    if (!initialized_ || !running_) return false;

    if (self_test_.enabled || cfg_.source_mode != AudioSourceMode::I2S_HARDWARE) {
        generateSelfTestBlock(out_block);
        return true;
    }

#ifdef ESP_PLATFORM
    if (!i2s_rx_handle_ || !dma_raw_buf_) return false;
    size_t bytes_read = 0;
    // Read stereo frames: [L0, R0, L1, R1, ...] -> 2 * kBlockSamples uint32_t
    const size_t bytes_req = kBlockSamples * 2u * sizeof(uint32_t);
    esp_err_t err = i2s_channel_read(
        static_cast<i2s_chan_handle_t>(i2s_rx_handle_),
        dma_raw_buf_, bytes_req, &bytes_read, pdMS_TO_TICKS(timeout_ms));

    out_block.timestamp_us = monotonicTimeUs();
    out_block.sample_rate_hz = cfg_.sample_rate_hz;
    out_block.self_test = false;
    out_block.discontinuity = false;

    if (err != ESP_OK || bytes_read == 0) {
        integrity_.reportExplicitLoss(static_cast<uint32_t>(kBlockSamples), err == ESP_ERR_TIMEOUT);
        out_block.valid = false;
        out_block.count = 0;
        slot_diag_.mic_detected = false;
        return false;
    }

    const size_t frames = bytes_read / (2u * sizeof(uint32_t));
    out_block.seq = ++seq_counter_;
    out_block.count = static_cast<uint16_t>(frames > kBlockSamples ? kBlockSamples : frames);

    I2sSlotDiagnostics d{};
    for (size_t i = 0; i < out_block.count; ++i) {
        const uint32_t raw_l = dma_raw_buf_[2u * i];
        const uint32_t raw_r = dma_raw_buf_[2u * i + 1u];
        if (i < 4) {
            d.sample_left_raw[i] = raw_l;
            d.sample_right_raw[i] = raw_r;
        }
        const int32_t sl = extractPcm24FromSlot32(raw_l);
        const int32_t sr = extractPcm24FromSlot32(raw_r);
        if (sl != 0) {
            d.left_nonzero++;
            int32_t al = (sl == kPcm24MinNegative) ? kPcm24MaxPositive : std::abs(sl);
            if (al > d.left_peak_abs) d.left_peak_abs = al;
        }
        if (sr != 0) {
            d.right_nonzero++;
            int32_t ar = (sr == kPcm24MinNegative) ? kPcm24MaxPositive : std::abs(sr);
            if (ar > d.right_peak_abs) d.right_peak_abs = ar;
        }
    }

    // Auto-select Left slot by default; if Left is silent and Right has signal, use Right!
    d.using_right_slot = (d.left_nonzero == 0 && d.right_nonzero > 0);
    for (size_t i = 0; i < out_block.count; ++i) {
        const uint32_t raw = dma_raw_buf_[2u * i + (d.using_right_slot ? 1u : 0u)];
        out_block.samples[i] = extractPcm24FromSlot32(raw);
    }

    const bool short_read = (out_block.count < kBlockSamples);
    if (short_read) {
        integrity_.reportExplicitLoss(static_cast<uint32_t>(kBlockSamples - out_block.count), false);
    }
    sample_index_ += out_block.count;
    integrity_.observeAcquiredBlock(out_block, short_read);
    d.mic_detected = out_block.valid && ((d.using_right_slot ? d.right_nonzero : d.left_nonzero) > 0);
    slot_diag_ = d;
    return true;
#else
    (void)timeout_ms;
    generateSelfTestBlock(out_block);
    return true;
#endif
}

std::string AudioDriver::scanGpioElectricalState() {
#ifdef ESP_PLATFORM
    static const int kScanPins[] = {
        1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18,
        21, 38, 39, 40, 41, 42, 47, 48
    };
    std::vector<int> ext_high;
    std::vector<int> ext_low;
    std::vector<int> toggling;
    for (int pin : kScanPins) {
        gpio_num_t gp = static_cast<gpio_num_t>(pin);
        gpio_reset_pin(gp);
        gpio_set_direction(gp, GPIO_MODE_INPUT);
        gpio_set_pull_mode(gp, GPIO_PULLDOWN_ONLY);
        esp_rom_delay_us(200);
        int lvl_pd = gpio_get_level(gp);
        gpio_set_pull_mode(gp, GPIO_PULLUP_ONLY);
        esp_rom_delay_us(200);
        int lvl_pu = gpio_get_level(gp);
        gpio_set_pull_mode(gp, GPIO_FLOATING);
        if (lvl_pd == 1 && lvl_pu == 1) ext_high.push_back(pin);
        else if (lvl_pd == 0 && lvl_pu == 0) ext_low.push_back(pin);
        else if (lvl_pd == 1 && lvl_pu == 0) toggling.push_back(pin);
    }
    auto fmtList = [](const std::vector<int>& v) {
        std::ostringstream o;
        o << "[";
        for (size_t i = 0; i < v.size(); ++i) {
            if (i > 0) o << ",";
            o << v[i];
        }
        o << "]";
        return o.str();
    };
    std::ostringstream oss;
    oss << "GPIO_SCAN: EXT_HIGH=" << fmtList(ext_high)
        << " EXT_LOW=" << fmtList(ext_low)
        << " TOGGLE=" << fmtList(toggling)
        << " (others FLOAT)";
    return oss.str();
#else
    return "GPIO_SCAN: HOST_SIMULATED";
#endif
}

I2sProbeResult AudioDriver::autoProbePins(bool camera_active) {
    I2sProbeResult res{};
#ifdef ESP_PLATFORM
    const AudioDriverConfig orig_cfg = cfg_;
    struct Triplet { int sck; int ws; int sd; };
    std::vector<Triplet> candidates;

    auto isAllowedPin = [camera_active](int p) -> bool {
        if (!board::isSafePeripheralPin(p) || p < 0) return false;
        if (camera_active && p >= 4 && p <= 18) return false;
        return true;
    };
    auto pushUnique = [&](int sck, int ws, int sd) {
        if (sck == ws || sck == sd || ws == sd) return;
        if (!isAllowedPin(sck) || !isAllowedPin(ws) || !isAllowedPin(sd)) return;
        for (const auto& t : candidates) {
            if (t.sck == sck && t.ws == ws && t.sd == sd) return;
        }
        candidates.push_back({sck, ws, sd});
    };
    auto addPerms = [&](int a, int b, int c) {
        pushUnique(a, b, c);
        pushUnique(a, c, b);
        pushUnique(b, a, c);
        pushUnique(b, c, a);
        pushUnique(c, a, b);
        pushUnique(c, b, a);
    };

    // Most likely exact wirings first for fast lock
    pushUnique(42, 40, 41);
    pushUnique(41, 1, 42);
    pushUnique(47, 21, 2);

    // Priority 1: all 6 permutations of each right-hand header set
    addPerms(40, 41, 42);
    addPerms(1, 41, 42);
    addPerms(2, 21, 47);
    addPerms(1, 2, 42);
    addPerms(1, 2, 41);
    addPerms(41, 42, 47);
    addPerms(38, 39, 40);
    addPerms(14, 21, 47);
    addPerms(1, 2, 47);
    addPerms(2, 41, 42);
    addPerms(14, 41, 42);
    addPerms(1, 14, 21);

    // Priority 2 (when camera unavailable): common ESP32-S3 / RNT breakout sets
    if (!camera_active) {
        pushUnique(4, 5, 6);
        pushUnique(5, 6, 7);
        pushUnique(6, 7, 8);
        pushUnique(4, 5, 15);
        pushUnique(15, 16, 17);
        pushUnique(12, 13, 14);
        pushUnique(7, 8, 9);
        pushUnique(8, 9, 10);
        pushUnique(16, 17, 18);
        pushUnique(17, 18, 8);
        pushUnique(39, 9, 15);
        addPerms(4, 5, 6);
        addPerms(12, 13, 14);
        addPerms(39, 9, 15);
    }

    ESP_LOGI(kTag, "Starting INMP441 I2S auto-probe (%u candidates, camera_active=%d)...",
             static_cast<unsigned>(candidates.size()), camera_active ? 1 : 0);

    std::unique_ptr<AudioBlock> tmp(new AudioBlock{});
    for (const auto& cand : candidates) {
        res.candidates_tested++;
        AudioDriverConfig test_cfg = orig_cfg;
        test_cfg.sck_pin = cand.sck;
        test_cfg.ws_pin  = cand.ws;
        test_cfg.sd_pin  = cand.sd;
        test_cfg.dma_frame_num = 256;
        test_cfg.dma_desc_num = 8;
        test_cfg.source_mode = AudioSourceMode::I2S_HARDWARE;

        if (!init(test_cfg) || !start()) {
            vTaskDelay(pdMS_TO_TICKS(1));
            continue;
        }

        // Pump I2S clocks for ~110 ms so INMP441 passes its 85.3 ms (4096 WS) wakeup time
        for (int w = 0; w < 10; ++w) {
            size_t br = 0;
            i2s_channel_read(static_cast<i2s_chan_handle_t>(i2s_rx_handle_),
                             dma_raw_buf_, kBlockSamples * 2u * sizeof(uint32_t),
                             &br, pdMS_TO_TICKS(25));
        }

        // Inspect 2 full blocks (1024 stereo frames) for true INMP441 signature
        uint32_t l_nz = 0, r_nz = 0, l_clip = 0, r_clip = 0;
        int32_t l_min = kPcm24MaxPositive, l_max = kPcm24MinNegative;
        int32_t r_min = kPcm24MaxPositive, r_max = kPcm24MinNegative;
        int32_t l_pk = 0, r_pk = 0;
        uint32_t l_raw0 = 0, r_raw0 = 0;
        uint32_t total_frames = 0;

        for (int b = 0; b < 2; ++b) {
            size_t br = 0;
            esp_err_t err = i2s_channel_read(static_cast<i2s_chan_handle_t>(i2s_rx_handle_),
                                             dma_raw_buf_, kBlockSamples * 2u * sizeof(uint32_t),
                                             &br, pdMS_TO_TICKS(30));
            if (err != ESP_OK || br < 8) continue;
            size_t nf = br / (2u * sizeof(uint32_t));
            if (nf > kBlockSamples) nf = kBlockSamples;
            for (size_t i = 0; i < nf; ++i) {
                uint32_t rl = dma_raw_buf_[2u * i];
                uint32_t rr = dma_raw_buf_[2u * i + 1u];
                if (total_frames == 0) { l_raw0 = rl; r_raw0 = rr; }
                int32_t sl = extractPcm24FromSlot32(rl);
                int32_t sr = extractPcm24FromSlot32(rr);
                if (sl != 0) {
                    l_nz++;
                    int32_t al = (sl == kPcm24MinNegative) ? kPcm24MaxPositive : std::abs(sl);
                    if (al > l_pk) l_pk = al;
                    if (al >= kPcm24MaxPositive - 16) l_clip++;
                }
                if (sr != 0) {
                    r_nz++;
                    int32_t ar = (sr == kPcm24MinNegative) ? kPcm24MaxPositive : std::abs(sr);
                    if (ar > r_pk) r_pk = ar;
                    if (ar >= kPcm24MaxPositive - 16) r_clip++;
                }
                if (sl < l_min) l_min = sl;
                if (sl > l_max) l_max = sl;
                if (sr < r_min) r_min = sr;
                if (sr > r_max) r_max = sr;
                total_frames++;
            }
        }

        const bool l_valid = (l_nz > 64u) && (l_min != l_max) && (l_clip < (total_frames / 2u));
        const bool r_valid = (r_nz > 64u) && (r_min != r_max) && (r_clip < (total_frames / 2u));
        // Classic INMP441 signature: one channel active & varying, other channel silent (or both valid)
        const bool single_slot_hit = (l_valid && r_nz == 0) || (r_valid && l_nz == 0);
        const bool any_valid_hit   = single_slot_hit || (l_valid && r_valid);

        if (any_valid_hit) {
            const bool use_right = r_valid && !l_valid;
            res.found = true;
            res.sck_pin = cand.sck;
            res.ws_pin  = cand.ws;
            res.sd_pin  = cand.sd;
            res.right_slot = use_right;
            res.peak_abs = use_right ? r_pk : l_pk;
            res.raw0 = use_right ? r_raw0 : l_raw0;
            // Re-init with full dma_desc_num on winning pins
            test_cfg.dma_desc_num = orig_cfg.dma_desc_num;
            init(test_cfg);
            start();
            readBlock(*tmp, 40);
            ESP_LOGI(kTag,
                     "FOUND LIVE INMP441: SCK=%d WS=%d SD=%d (slot=%s, peak=%ld, raw0=0x%08lX, tested=%u)",
                     res.sck_pin, res.ws_pin, res.sd_pin,
                     use_right ? "RIGHT" : "LEFT",
                     static_cast<long>(res.peak_abs),
                     static_cast<unsigned long>(res.raw0),
                     static_cast<unsigned>(res.candidates_tested));
            return res;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }

    // No candidate matched: run GPIO electrical scan & restore default pins
    deinit();
    res.gpio_scan_summary = scanGpioElectricalState();
    ESP_LOGW(kTag, "INMP441 auto-probe: NO HIT across %u candidates. %s",
             static_cast<unsigned>(res.candidates_tested), res.gpio_scan_summary.c_str());
    init(orig_cfg);
    start();
#else
    (void)camera_active;
    res.gpio_scan_summary = "GPIO_SCAN: HOST_SIMULATED";
#endif
    return res;
}

} // namespace audio
} // namespace suara
