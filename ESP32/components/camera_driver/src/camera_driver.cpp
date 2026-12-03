#include "camera_driver.h"
#include "board_config.h"

#include <cstring>

#ifdef ESP_PLATFORM
#include "esp_camera.h"
#include "esp_log.h"
#include "esp_timer.h"
static const char* kTag = "camera_driver";
#endif

namespace suara {
namespace camera {

CameraDriver::~CameraDriver() {
    deinit();
}

const char* CameraDriver::statusString() const {
    switch (status()) {
        case CameraStatus::DISABLED: return "DISABLED";
        case CameraStatus::UNAVAILABLE: return "CAMERA_UNAVAILABLE";
        case CameraStatus::READY: return "READY";
        case CameraStatus::CAPTURE_ERROR: return "CAPTURE_ERROR";
    }
    return "CAMERA_UNAVAILABLE";
}

bool CameraDriver::init(const CameraConfig& cfg) {
    if (initialized_) {
        deinit();
    }
    cfg_ = cfg;
    if (!cfg_.enabled) {
        status_ = CameraStatus::DISABLED;
        return false;
    }

#ifdef ESP_PLATFORM
    camera_config_t cam{};
    cam.pin_pwdn     = board::kCamPwdnPin;
    cam.pin_reset    = board::kCamResetPin;
    cam.pin_xclk     = board::kCamXclkPin;
    cam.pin_sccb_sda = board::kCamSdaPin;
    cam.pin_sccb_scl = board::kCamSclPin;
    cam.pin_d7       = board::kCamD7Pin;
    cam.pin_d6       = board::kCamD6Pin;
    cam.pin_d5       = board::kCamD5Pin;
    cam.pin_d4       = board::kCamD4Pin;
    cam.pin_d3       = board::kCamD3Pin;
    cam.pin_d2       = board::kCamD2Pin;
    cam.pin_d1       = board::kCamD1Pin;
    cam.pin_d0       = board::kCamD0Pin;
    cam.pin_vsync    = board::kCamVsyncPin;
    cam.pin_href     = board::kCamHrefPin;
    cam.pin_pclk     = board::kCamPclkPin;

    cam.xclk_freq_hz = static_cast<int>(cfg_.xclk_freq_hz);
    cam.ledc_timer   = LEDC_TIMER_0;
    cam.ledc_channel = LEDC_CHANNEL_0;
    cam.pixel_format = (cfg_.pixel_mode == PixelMode::JPEG_QVGA)
                           ? PIXFORMAT_JPEG
                           : PIXFORMAT_GRAYSCALE;
    cam.frame_size   = FRAMESIZE_QVGA; // 320x240
    cam.jpeg_quality = cfg_.jpeg_quality;
    cam.fb_count     = cfg_.fb_count > 0 ? cfg_.fb_count : 1;
    cam.fb_location  = CAMERA_FB_IN_PSRAM;
    cam.grab_mode    = CAMERA_GRAB_LATEST;

    esp_err_t err = esp_camera_init(&cam);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "OV5640 camera init failed (%s) -> CAMERA_UNAVAILABLE", esp_err_to_name(err));
        status_ = CameraStatus::UNAVAILABLE;
        initialized_ = false;
        return false;
    }

    initialized_ = true;
    setExposure(cfg_.auto_exposure, cfg_.exposure_value);
    status_ = CameraStatus::READY;
    return true;
#else
    status_ = CameraStatus::UNAVAILABLE;
    initialized_ = false;
    return false;
#endif
}

void CameraDriver::deinit() {
    std::lock_guard<std::mutex> lock(capture_mtx_);
#ifdef ESP_PLATFORM
    if (initialized_) {
        esp_camera_deinit();
    }
#endif
    initialized_ = false;
    status_ = CameraStatus::DISABLED;
}

bool CameraDriver::capture(CameraFrame& out_frame) {
    std::lock_guard<std::mutex> lock(capture_mtx_);
    out_frame.valid = false;
    if (!initialized_) {
        return false;
    }

#ifdef ESP_PLATFORM
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb || !fb->buf || fb->len == 0) {
        capture_errors_++;
        status_ = CameraStatus::CAPTURE_ERROR;
        if (fb) esp_camera_fb_return(fb);
        return false;
    }

    out_frame.seq = ++frames_captured_;
    out_frame.timestamp_us = esp_timer_get_time();
    out_frame.width = static_cast<uint16_t>(fb->width);
    out_frame.height = static_cast<uint16_t>(fb->height);
    out_frame.mode = (fb->format == PIXFORMAT_JPEG)
                         ? PixelMode::JPEG_QVGA
                         : PixelMode::GRAYSCALE_QVGA;
    out_frame.data.assign(fb->buf, fb->buf + fb->len);
    out_frame.valid = true;
    status_ = CameraStatus::READY;

    esp_camera_fb_return(fb);
    return true;
#else
    return false;
#endif
}

bool CameraDriver::captureGrayscale2x2(uint8_t* dst, uint16_t dst_w, uint16_t dst_h, uint64_t& timestamp_us) {
    std::lock_guard<std::mutex> lock(capture_mtx_);
#ifdef ESP_PLATFORM
    if (!initialized_ || !dst) return false;
    camera_fb_t* fb = esp_camera_fb_get();
    const bool valid = fb && fb->buf && fb->format == PIXFORMAT_GRAYSCALE &&
        fb->width == 2u * dst_w && fb->height == 2u * dst_h && fb->len >= fb->width * fb->height;
    if (valid) {
        timestamp_us = static_cast<uint64_t>(esp_timer_get_time());
        downsampleGrayscale2x2(fb->buf, fb->width, fb->height, dst, dst_w, dst_h);
        ++frames_captured_;
    } else {
        ++capture_errors_;
    }
    if (fb) esp_camera_fb_return(fb);
    status_ = valid ? CameraStatus::READY : CameraStatus::CAPTURE_ERROR;
    return valid;
#else
    (void)dst;
    (void)dst_w;
    (void)dst_h;
    (void)timestamp_us;
    return false;
#endif
}

bool CameraDriver::setExposure(bool auto_exp, int ae_level) {
    std::lock_guard<std::mutex> lock(capture_mtx_);
    cfg_.auto_exposure = auto_exp;
    if (ae_level < -2) ae_level = -2;
    if (ae_level > 2) ae_level = 2;
    cfg_.exposure_value = ae_level;
#ifdef ESP_PLATFORM
    if (!initialized_) return false;
    sensor_t* s = esp_camera_sensor_get();
    if (!s) return false;
    return s->set_exposure_ctrl(s, auto_exp ? 1 : 0) == 0 &&
           s->set_ae_level(s, ae_level) == 0;
#else
    return false;
#endif
}

bool CameraDriver::setJpegQuality(int quality) {
    std::lock_guard<std::mutex> lock(capture_mtx_);
    if (quality < 10) quality = 10;
    if (quality > 63) quality = 63;
    cfg_.jpeg_quality = quality;
#ifdef ESP_PLATFORM
    if (!initialized_) return false;
    sensor_t* s = esp_camera_sensor_get();
    if (!s) return false;
    s->set_quality(s, quality);
    return true;
#else
    return false;
#endif
}

bool CameraDriver::downsampleGrayscale2x2(const uint8_t* src, uint16_t src_w, uint16_t src_h,
                                          uint8_t* dst, uint16_t dst_w, uint16_t dst_h) {
    if (!src || !dst || src_w < 2 || src_h < 2) return false;
    if (dst_w != src_w / 2 || dst_h != src_h / 2) return false;

    for (uint16_t y = 0; y < dst_h; ++y) {
        const uint8_t* row0 = src + static_cast<size_t>(2 * y) * src_w;
        const uint8_t* row1 = row0 + src_w;
        uint8_t* out_row = dst + static_cast<size_t>(y) * dst_w;
        for (uint16_t x = 0; x < dst_w; ++x) {
            const uint16_t sx = static_cast<uint16_t>(2 * x);
            uint32_t sum = static_cast<uint32_t>(row0[sx]) +
                           static_cast<uint32_t>(row0[sx + 1]) +
                           static_cast<uint32_t>(row1[sx]) +
                           static_cast<uint32_t>(row1[sx + 1]);
            out_row[x] = static_cast<uint8_t>((sum + 2u) >> 2);
        }
    }
    return true;
}

} // namespace camera
} // namespace suara
