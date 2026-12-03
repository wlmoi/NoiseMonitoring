#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace suara {
namespace camera {

enum class CameraStatus : uint8_t {
    DISABLED = 0,
    UNAVAILABLE = 1, // CAMERA_UNAVAILABLE
    READY = 2,
    CAPTURE_ERROR = 3,
};

enum class PixelMode : uint8_t {
    JPEG_QVGA = 0,      // 320x240 JPEG for web preview
    GRAYSCALE_QVGA = 1, // 320x240 8-bit grayscale for CV
};

struct CameraConfig {
    bool enabled = true;
    PixelMode pixel_mode = PixelMode::GRAYSCALE_QVGA;
    int jpeg_quality = 14;         // 10..63 (lower = higher quality)
    int exposure_value = 0;        // -2..+2 AEC offset
    bool auto_exposure = true;
    uint32_t xclk_freq_hz = 20000000u;
    uint8_t fb_count = 1;          // Single PSRAM framebuffer to bound RAM
};

struct CameraFrame {
    uint64_t seq = 0;
    int64_t timestamp_us = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    PixelMode mode = PixelMode::GRAYSCALE_QVGA;
    bool valid = false;
    std::vector<uint8_t> data;
};

class CameraDriver {
public:
    CameraDriver() = default;
    ~CameraDriver();

    bool init(const CameraConfig& cfg = CameraConfig{});
    void deinit();

    // Capture a frame into caller's CameraFrame buffer (returns false & sets CAMERA_UNAVAILABLE if absent)
    bool capture(CameraFrame& out_frame);
    bool captureGrayscale2x2(uint8_t* dst, uint16_t dst_w, uint16_t dst_h, uint64_t& timestamp_us);

    // Adjust exposure / quality dynamically
    bool setExposure(bool auto_exp, int ae_level);
    bool setJpegQuality(int quality);

    CameraStatus status() const { return status_.load(); }
    const char* statusString() const;
    const CameraConfig& config() const { return cfg_; }
    uint64_t framesCaptured() const { return frames_captured_; }
    uint64_t captureErrors() const { return capture_errors_; }

    // Downsample 320x240 8-bit grayscale to 160x120 grayscale (2x2 box average) for edge-ai VisionClassifier
    static bool downsampleGrayscale2x2(const uint8_t* src, uint16_t src_w, uint16_t src_h,
                                       uint8_t* dst, uint16_t dst_w, uint16_t dst_h);

private:
    CameraConfig cfg_{};
    mutable std::mutex capture_mtx_;
    std::atomic<CameraStatus> status_{CameraStatus::DISABLED};
    std::atomic<uint32_t> frames_captured_{0};
    std::atomic<uint32_t> capture_errors_{0};
    bool initialized_ = false;
};

} // namespace camera
} // namespace suara
