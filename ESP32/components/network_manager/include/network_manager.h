#pragma once

#include <array>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace suara {
namespace net {

enum class WifiModeState : uint8_t {
    OFFLINE_STANDALONE = 0,
    STA_CONNECTING = 1,
    STA_CONNECTED = 2,
    SOFTAP_ACTIVE = 3,
    STA_AND_SOFTAP = 4,
};

struct NetworkConfig {
    std::string sta_ssid;
    std::string sta_password;
    std::string ap_ssid = "SUARA-ESP32S3-AP";
    std::string ap_password = "suara-config";
    std::string mdns_hostname = "suara";
    bool enable_sta = true;
    bool enable_softap_fallback = true;
    uint8_t sta_max_retries = 10;
};

struct NetworkStatus {
    WifiModeState state = WifiModeState::OFFLINE_STANDALONE;
    bool sta_connected = false;
    bool softap_active = false;
    bool mdns_active = false;
    bool ntp_synced = false;
    int8_t rssi_dbm = -127;
    std::string sta_ssid;
    std::string sta_ip = "0.0.0.0";
    std::string ap_ip = "192.168.4.1";
    std::string hostname = "suara.local";
    uint32_t reconnect_attempts = 0;
    uint8_t last_disconnect_reason = 0;
    uint8_t sta_priority = 0;
};

struct WifiScanEntry {
    std::string ssid;
    int8_t rssi_dbm = -127;
    uint8_t channel = 0;
    std::string auth_mode = "OPEN";
};

class NetworkManager {
public:
    ~NetworkManager();

    bool init(const NetworkConfig& cfg = NetworkConfig{});
    bool start();
    void stop();

    // Update configuration at runtime (triggers reconnect if STA changed)
    bool updateConfig(const NetworkConfig& cfg);

    // Live Wi-Fi STA connection & scanning (used by CLI `wifi connect` / `wifi scan`)
    bool connectSta(const std::string& ssid, const std::string& password);
    std::vector<WifiScanEntry> scanNetworks(uint16_t max_results = 20);

    // Persist/restore Wi-Fi STA credentials in NVS (`suara_net` namespace)
    bool saveCredentialsToNvs() const;
    bool loadCredentialsFromNvs(std::string& out_ssid, std::string& out_password) const;
    bool clearCredentialsInNvs() const;

    bool saveFallbackProfile(uint8_t priority, const std::string& ssid, const std::string& password);
    std::array<std::string, 3> profileSsids() const;
    void pollSta();
    void refreshRssi();

    void setTimeSynchronized(bool synced);

    const NetworkConfig& config() const { return cfg_; }
    NetworkStatus status() const;
    const char* stateString() const;
    std::string statusJson() const;

private:
    static const char* stateToString(WifiModeState s);
    void onWifiEvent(int32_t event_id, void* event_data);
    void onIpEvent(int32_t event_id, void* event_data);

    mutable std::mutex mtx_;
    struct StaProfile {
        std::string ssid;
        std::string password;
    };
    StaProfile profileLocked(size_t index) const;
    void scheduleRetryLocked(int64_t now_us);

    NetworkConfig cfg_{};
    std::array<StaProfile, 2> fallback_profiles_{};
    size_t profile_index_ = 0;
    int64_t next_attempt_us_ = 0;
    int64_t dhcp_deadline_us_ = 0;
    NetworkStatus status_{};
    bool initialized_ = false;
    bool started_ = false;
    bool events_registered_ = false;
    uint8_t retry_count_ = 0;

#ifdef ESP_PLATFORM
    void* wifi_ev_instance_ = nullptr;
    void* ip_ev_instance_ = nullptr;
    void* sta_netif_ = nullptr;
    void* ap_netif_ = nullptr;
#endif
};

} // namespace net
} // namespace suara
