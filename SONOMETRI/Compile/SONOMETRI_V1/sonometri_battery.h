#pragma once

#include <stdint.h>
#include <math.h>

#ifdef ESP_PLATFORM
#include <Preferences.h>
#endif

// ============================================================================
// SONOMETRI V1 — Option 1: Zero-Hardware Mode-Aware Software Battery Estimator
// ============================================================================
// Estimates remaining battery % and runtime for an external 5 V USB powerbank
// with ZERO additional hardware and 0 mW parasitic power draw.
//
// Physics note:
//   Standard 5 V USB powerbanks regulate output flat at ~5.0 V until cutoff,
//   so voltage sensing cannot determine SoC. Instead, this module integrates
//   mode-aware power draw (Wh) over time and persists state in NVS so reboots
//   preserve the counter. Press "Reset Baterai 100%" when attaching a freshly
//   charged powerbank, or push an exact host % via POST /api/battery/host.
// ============================================================================

namespace sonometri_battery {

static constexpr float    kDefaultUsableWh     = 29.0f; // Typical usable 5 V Wh of 10,000 mAh (37 Wh * ~78%)
static constexpr float    kPowerBaseAudioW     = 0.55f; // ESP32-S3 240 MHz + INMP441 + PSRAM
static constexpr float    kPowerWifiW          = 0.35f; // Wi-Fi SoftAP / STA active
static constexpr float    kPowerCameraW        = 0.30f; // OV5640 camera active
static constexpr float    kPowerOledW          = 0.05f; // 1.3" SH1106 OLED active
static constexpr float    kPowerSdW            = 0.05f; // MicroSD SDMMC active
static constexpr uint32_t kNvsSaveIntervalMs   = 60000u; // Persist used_wh every 60 s

struct BatterySnapshot {
    float       pct_est;         // 0.0 .. 100.0 %
    float       hours_left;      // Estimated remaining hours at current draw
    float       used_wh;         // Cumulative Wh consumed since last full reset
    float       usable_wh;       // Configured usable output Wh of powerbank
    float       current_power_w; // Current estimated mode power (W)
    const char* source;          // "model_est" or "host_reported"
};

class BatteryEstimator {
public:
    void begin() {
        usable_wh_ = kDefaultUsableWh;
        used_wh_   = 0.0f;
        host_mode_ = false;
        host_pct_  = 100.0f;
#ifdef ESP_PLATFORM
        Preferences prefs;
        if (prefs.begin("snm_bat", true)) {
            usable_wh_ = prefs.getFloat("usable_wh", kDefaultUsableWh);
            used_wh_   = prefs.getFloat("used_wh", 0.0f);
            prefs.end();
        }
#endif
        if (usable_wh_ < 1.0f || usable_wh_ > 500.0f || isnan(usable_wh_)) {
            usable_wh_ = kDefaultUsableWh;
        }
        if (used_wh_ < 0.0f || isnan(used_wh_)) {
            used_wh_ = 0.0f;
        }
        last_update_ms_ = 0u;
        last_save_ms_   = 0u;
        current_power_w_ = kPowerBaseAudioW;
    }

    void resetFull(float new_usable_wh = -1.0f) {
        if (new_usable_wh >= 1.0f && new_usable_wh <= 500.0f) {
            usable_wh_ = new_usable_wh;
        }
        used_wh_   = 0.0f;
        host_mode_ = false;
        saveToNvs();
    }

    void setHostReportedPct(float pct) {
        if (pct < 0.0f) pct = 0.0f;
        if (pct > 100.0f) pct = 100.0f;
        host_pct_  = pct;
        host_mode_ = true;
        used_wh_   = usable_wh_ * (1.0f - pct / 100.0f);
    }

    void update(uint32_t now_ms, bool wifi_on, bool cam_on, bool oled_on, bool sd_on) {
        float p_w = kPowerBaseAudioW;
        if (wifi_on) p_w += kPowerWifiW;
        if (cam_on)  p_w += kPowerCameraW;
        if (oled_on) p_w += kPowerOledW;
        if (sd_on)   p_w += kPowerSdW;
        current_power_w_ = p_w;

        if (last_update_ms_ == 0u) {
            last_update_ms_ = now_ms;
            last_save_ms_   = now_ms;
            return;
        }
        const uint32_t dt_ms = now_ms - last_update_ms_;
        if (dt_ms == 0u) return;
        last_update_ms_ = now_ms;

        if (!host_mode_) {
            const float delta_wh = p_w * (static_cast<float>(dt_ms) / 3600000.0f);
            used_wh_ += delta_wh;
            if (used_wh_ > usable_wh_) used_wh_ = usable_wh_;
        }

        if ((now_ms - last_save_ms_) >= kNvsSaveIntervalMs) {
            last_save_ms_ = now_ms;
            saveToNvs();
        }
    }

    void saveToNvs() {
#ifdef ESP_PLATFORM
        Preferences prefs;
        if (prefs.begin("snm_bat", false)) {
            prefs.putFloat("usable_wh", usable_wh_);
            prefs.putFloat("used_wh", used_wh_);
            prefs.end();
        }
#endif
    }

    BatterySnapshot snapshot() const {
        BatterySnapshot s{};
        s.usable_wh       = usable_wh_;
        s.used_wh         = used_wh_;
        s.current_power_w = current_power_w_;
        if (host_mode_) {
            s.pct_est = host_pct_;
            s.source  = "host_reported";
        } else {
            float pct = 100.0f * (1.0f - (used_wh_ / usable_wh_));
            if (pct < 0.0f) pct = 0.0f;
            if (pct > 100.0f) pct = 100.0f;
            s.pct_est = pct;
            s.source  = "model_est";
        }
        const float rem_wh = usable_wh_ * (s.pct_est / 100.0f);
        s.hours_left = (current_power_w_ > 0.01f) ? (rem_wh / current_power_w_) : 0.0f;
        return s;
    }

private:
    float    usable_wh_       = kDefaultUsableWh;
    float    used_wh_         = 0.0f;
    float    current_power_w_ = kPowerBaseAudioW;
    bool     host_mode_       = false;
    float    host_pct_        = 100.0f;
    uint32_t last_update_ms_  = 0u;
    uint32_t last_save_ms_    = 0u;
};

} // namespace sonometri_battery
