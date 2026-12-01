#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include "audio_integrity.h"

namespace suara {
namespace audio {

struct SelfTestSignalConfig {
    bool enabled = false;
    double freq_hz = 1000.0;
    double level_dbfs_rms = -26.0; // Nominal INMP441 94 dB SPL = -26 dBFS RMS
    bool silence = false;
    // Optional custom generator callback: fills pcm24[0..count-1] given sample index start
    std::function<void(int32_t* out, size_t count, uint64_t sample_index)> custom_generator;
};

struct AudioDriverConfig {
    uint32_t sample_rate_hz = kDefaultSampleRateHz;
    int sck_pin = -1; // Defaults to board_config::kI2sSckPin when < 0
    int ws_pin  = -1; // Defaults to board_config::kI2sWsPin when < 0
    int sd_pin  = -1; // Defaults to board_config::kI2sSdPin when < 0
    uint32_t dma_desc_num = 12;
    uint32_t dma_frame_num = 256; // 256 stereo 32-bit frames = 2048 B/desc (< 4092 B ESP32-S3 GDMA max)
    AudioSourceMode source_mode = AudioSourceMode::I2S_HARDWARE;
};

struct I2sProbeResult {
    bool found = false;
    int sck_pin = -1;
    int ws_pin = -1;
    int sd_pin = -1;
    bool right_slot = false;
    int32_t peak_abs = 0;
    uint32_t raw0 = 0;
    uint32_t candidates_tested = 0;
    std::string gpio_scan_summary;
};

struct I2sSlotDiagnostics {
    uint32_t left_nonzero = 0;
    uint32_t right_nonzero = 0;
    int32_t  left_peak_abs = 0;
    int32_t  right_peak_abs = 0;
    uint32_t sample_left_raw[4] = {};
    uint32_t sample_right_raw[4] = {};
    bool     using_right_slot = false;
    bool     mic_detected = false;
};

class AudioDriver {
public:
    AudioDriver();
    ~AudioDriver();

    bool init(const AudioDriverConfig& cfg = AudioDriverConfig{});
    bool start();
    void stop();
    void deinit();

    // Acquire one 512-sample block (blocking up to timeout_ms on ESP32 I2S)
    bool readBlock(AudioBlock& out_block, uint32_t timeout_ms = 50);

    // Digital self-test injection hook (bypasses hardware I2S cleanly)
    void setSelfTestConfig(const SelfTestSignalConfig& cfg);
    const SelfTestSignalConfig& selfTestConfig() const { return self_test_; }
    AudioSourceMode sourceMode() const { return cfg_.source_mode; }

    bool isInitialized() const { return initialized_; }
    bool isRunning() const { return running_; }
    int sckPin() const { return cfg_.sck_pin; }
    int wsPin() const { return cfg_.ws_pin; }
    int sdPin() const { return cfg_.sd_pin; }

    // Hardware auto-probe across safe ESP32-S3 GPIO triplets + electrical scan fallback
    I2sProbeResult autoProbePins(bool camera_active);
    static std::string scanGpioElectricalState();

    AudioIntegrityMonitor& integrity() { return integrity_; }
    const AudioIntegrityMonitor& integrity() const { return integrity_; }
    const I2sSlotDiagnostics& slotDiagnostics() const { return slot_diag_; }

private:
    void generateSelfTestBlock(AudioBlock& out_block);
    int64_t monotonicTimeUs() const;

    AudioDriverConfig cfg_{};
    SelfTestSignalConfig self_test_{};
    AudioIntegrityMonitor integrity_{kDefaultSampleRateHz};
    I2sSlotDiagnostics slot_diag_{};
    bool initialized_ = false;
    bool running_ = false;
    uint64_t seq_counter_ = 0;
    uint64_t sample_index_ = 0;
    double phase_rad_ = 0.0;

#ifdef ESP_PLATFORM
    void* i2s_rx_handle_ = nullptr;
    uint32_t* dma_raw_buf_ = nullptr; // Allocated in MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA
#endif
};

} // namespace audio
} // namespace suara
