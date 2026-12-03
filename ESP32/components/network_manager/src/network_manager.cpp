#include "network_manager.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>

#ifdef ESP_PLATFORM
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mdns.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "lwip/ip4_addr.h"
static const char* kTag = "network_manager";
#endif

namespace suara {
namespace net {

namespace {
#ifdef ESP_PLATFORM
constexpr const char* kFallbackKeys[] = {"sta_profile2", "sta_profile3"};

struct StoredStaProfile {
    char ssid[33]{};
    char password[64]{};
};

const char* authModeName(wifi_auth_mode_t m) {
    switch (m) {
        case WIFI_AUTH_OPEN:            return "OPEN";
        case WIFI_AUTH_WEP:             return "WEP";
        case WIFI_AUTH_WPA_PSK:         return "WPA";
        case WIFI_AUTH_WPA2_PSK:        return "WPA2";
        case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/WPA2";
        case WIFI_AUTH_WPA3_PSK:        return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2/WPA3";
        default:                        return "OTHER";
    }
}
#endif

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else {
            out.push_back(c);
        }
    }
    return out;
}
} // namespace

NetworkManager::~NetworkManager() {
    stop();
#ifdef ESP_PLATFORM
    if (events_registered_) {
        if (wifi_ev_instance_) {
            esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                  static_cast<esp_event_handler_instance_t>(wifi_ev_instance_));
            wifi_ev_instance_ = nullptr;
        }
        if (ip_ev_instance_) {
            esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                  static_cast<esp_event_handler_instance_t>(ip_ev_instance_));
            ip_ev_instance_ = nullptr;
        }
        events_registered_ = false;
    }
#endif
}

const char* NetworkManager::stateToString(WifiModeState s) {
    switch (s) {
        case WifiModeState::OFFLINE_STANDALONE: return "OFFLINE_STANDALONE";
        case WifiModeState::STA_CONNECTING:     return "STA_CONNECTING";
        case WifiModeState::STA_CONNECTED:      return "STA_CONNECTED";
        case WifiModeState::SOFTAP_ACTIVE:      return "SOFTAP_ACTIVE";
        case WifiModeState::STA_AND_SOFTAP:     return "STA_AND_SOFTAP";
    }
    return "OFFLINE_STANDALONE";
}

const char* NetworkManager::stateString() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return stateToString(status_.state);
}

NetworkStatus NetworkManager::status() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return status_;
}

void NetworkManager::setTimeSynchronized(bool synced) {
    std::lock_guard<std::mutex> lock(mtx_);
    status_.ntp_synced = synced;
}

void NetworkManager::onWifiEvent(int32_t event_id, void* event_data) {
#ifdef ESP_PLATFORM
    if (event_id == WIFI_EVENT_STA_CONNECTED) {
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (started_) dhcp_deadline_us_ = esp_timer_get_time() + 15000000;
        }
        refreshRssi();
    } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
        auto* disc = static_cast<wifi_event_sta_disconnected_t*>(event_data);
        std::lock_guard<std::mutex> lock(mtx_);
        status_.last_disconnect_reason = disc ? disc->reason : 0;
        if (started_ && status_.sta_priority != 0) {
            scheduleRetryLocked(esp_timer_get_time());
        }
    } else if (event_id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGI(kTag, "Client joined SUARA SoftAP (%s)", cfg_.ap_ssid.c_str());
    }
#else
    (void)event_id;
    (void)event_data;
#endif
}

void NetworkManager::onIpEvent(int32_t event_id, void* event_data) {
#ifdef ESP_PLATFORM
    if (event_id == IP_EVENT_STA_GOT_IP && event_data) {
        auto* ev = static_cast<ip_event_got_ip_t*>(event_data);
        char ip_buf[32];
        std::snprintf(ip_buf, sizeof(ip_buf), IPSTR, IP2STR(&ev->ip_info.ip));
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (!started_ || status_.sta_priority == 0 || next_attempt_us_ != 0) return;
            retry_count_ = 0;
            dhcp_deadline_us_ = 0;
            status_.sta_connected = true;
            status_.sta_ip = ip_buf;
            status_.state = status_.softap_active ? WifiModeState::STA_AND_SOFTAP
                                                  : WifiModeState::STA_CONNECTED;
        }
        refreshRssi();
        ESP_LOGI(kTag, "====================================================");
        const auto connected = status();
        ESP_LOGI(kTag, "Wi-Fi STA CONNECTED priority=%u SSID='%s'",
                 static_cast<unsigned>(connected.sta_priority), connected.sta_ssid.c_str());
        ESP_LOGI(kTag, "SUARA Web UI ready at: http://%s/", ip_buf);
        ESP_LOGI(kTag, "SUARA mDNS URL:        http://%s.local/", cfg_.mdns_hostname.c_str());
        ESP_LOGI(kTag, "====================================================");
    }
#else
    (void)event_id;
    (void)event_data;
#endif
}

bool NetworkManager::init(const NetworkConfig& cfg) {
    {
        std::lock_guard<std::mutex> lock(mtx_);
        cfg_ = cfg;
        status_ = NetworkStatus{};
        status_.hostname = cfg_.mdns_hostname + ".local";
        status_.sta_ssid = cfg_.sta_ssid;
    }

#ifdef ESP_PLATFORM
    nvs_handle_t handle{};
    if (nvs_open("suara_net", NVS_READONLY, &handle) == ESP_OK) {
        for (size_t i = 0; i < fallback_profiles_.size(); ++i) {
            StoredStaProfile stored{};
            size_t length = sizeof(stored);
            if (nvs_get_blob(handle, kFallbackKeys[i], &stored, &length) == ESP_OK &&
                length == sizeof(stored) && stored.ssid[sizeof(stored.ssid) - 1] == '\0' &&
                stored.password[sizeof(stored.password) - 1] == '\0') {
                fallback_profiles_[i] = {stored.ssid, stored.password};
            }
        }
        nvs_close(handle);
    }

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(kTag, "esp_netif_init: %s", esp_err_to_name(err));
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(kTag, "esp_event_loop_create_default: %s", esp_err_to_name(err));
    }

    if (!sta_netif_) sta_netif_ = esp_netif_create_default_wifi_sta();
    if (!ap_netif_)  ap_netif_  = esp_netif_create_default_wifi_ap();

    wifi_init_config_t wcfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&wcfg);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(kTag, "esp_wifi_init failed (%s); staying in standalone offline mode",
                 esp_err_to_name(err));
        std::lock_guard<std::mutex> lock(mtx_);
        status_.state = WifiModeState::OFFLINE_STANDALONE;
        return false;
    }

    if (!events_registered_) {
        esp_event_handler_instance_t wifi_inst = nullptr;
        esp_event_handler_instance_t ip_inst = nullptr;
        esp_event_handler_instance_register(
            WIFI_EVENT, ESP_EVENT_ANY_ID,
            [](void* arg, esp_event_base_t, int32_t id, void* data) {
                static_cast<NetworkManager*>(arg)->onWifiEvent(id, data);
            },
            this, &wifi_inst);
        esp_event_handler_instance_register(
            IP_EVENT, IP_EVENT_STA_GOT_IP,
            [](void* arg, esp_event_base_t, int32_t id, void* data) {
                static_cast<NetworkManager*>(arg)->onIpEvent(id, data);
            },
            this, &ip_inst);
        wifi_ev_instance_ = wifi_inst;
        ip_ev_instance_ = ip_inst;
        events_registered_ = true;
    }
#endif
    initialized_ = true;
    return true;
}

bool NetworkManager::start() {
    if (!initialized_) return false;

#ifdef ESP_PLATFORM
    const auto ssids = profileSsids();
    const bool has_sta = cfg_.enable_sta && std::any_of(ssids.begin(), ssids.end(),
        [](const std::string& ssid) { return !ssid.empty(); });
    const bool has_ap  = cfg_.enable_softap_fallback;

    // Always enable STA capability in APSTA mode when SoftAP is on so live `wifi scan`/`wifi connect` works!
    wifi_mode_t mode = WIFI_MODE_NULL;
    if (has_ap) mode = WIFI_MODE_APSTA;
    else if (has_sta) mode = WIFI_MODE_STA;

    if (mode == WIFI_MODE_NULL) {
        std::lock_guard<std::mutex> lock(mtx_);
        status_.state = WifiModeState::OFFLINE_STANDALONE;
        return true;
    }

    esp_wifi_set_mode(mode);

    // The driver receives whichever profile is being tried. NVS is managed here.
    esp_wifi_set_storage(WIFI_STORAGE_RAM);

    if (has_ap) {
        wifi_config_t ap_cfg{};
        std::strncpy(reinterpret_cast<char*>(ap_cfg.ap.ssid),
                     cfg_.ap_ssid.c_str(), sizeof(ap_cfg.ap.ssid) - 1);
        ap_cfg.ap.ssid_len = static_cast<uint8_t>(cfg_.ap_ssid.size());
        std::strncpy(reinterpret_cast<char*>(ap_cfg.ap.password),
                     cfg_.ap_password.c_str(), sizeof(ap_cfg.ap.password) - 1);
        ap_cfg.ap.channel = 1;
        ap_cfg.ap.max_connection = 4;
        ap_cfg.ap.authmode = cfg_.ap_password.size() >= 8 ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
        esp_wifi_set_config(WIFI_IF_AP, &ap_cfg);
        std::lock_guard<std::mutex> lock(mtx_);
        status_.softap_active = true;
    }

    if (esp_wifi_start() != ESP_OK) {
        ESP_LOGW(kTag, "esp_wifi_start failed; continuing standalone");
        std::lock_guard<std::mutex> lock(mtx_);
        status_.state = WifiModeState::OFFLINE_STANDALONE;
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mtx_);
        started_ = true;
        profile_index_ = 0;
        retry_count_ = 0;
        next_attempt_us_ = has_sta ? esp_timer_get_time() : 0;
        status_.sta_ssid.clear();
        if (has_sta) {
            status_.state = has_ap ? WifiModeState::STA_AND_SOFTAP : WifiModeState::STA_CONNECTING;
        } else {
            status_.state = WifiModeState::SOFTAP_ACTIVE;
        }
    }

    if (has_ap) {
        ESP_LOGI(kTag, "SoftAP '%s' active at http://192.168.4.1/", cfg_.ap_ssid.c_str());
    }

    if (mdns_init() == ESP_OK) {
        mdns_hostname_set(cfg_.mdns_hostname.c_str());
        mdns_instance_name_set("SUARA ESP32-S3 Acoustic Instrument");
        mdns_service_add("SUARA Web UI", "_http", "_tcp", 80, nullptr, 0);
        std::lock_guard<std::mutex> lock(mtx_);
        status_.mdns_active = true;
    }
    return true;
#else
    std::lock_guard<std::mutex> lock(mtx_);
    status_.sta_ssid = cfg_.sta_ssid;
    status_.state = cfg_.enable_softap_fallback
                        ? WifiModeState::SOFTAP_ACTIVE
                        : WifiModeState::OFFLINE_STANDALONE;
    status_.softap_active = cfg_.enable_softap_fallback;
    started_ = true;
    return true;
#endif
}

void NetworkManager::stop() {
#ifdef ESP_PLATFORM
    bool was_started = false;
    {
        std::lock_guard<std::mutex> lock(mtx_);
        was_started = started_;
        started_ = false;
        next_attempt_us_ = 0;
        dhcp_deadline_us_ = 0;
    }
    if (initialized_ && was_started) {
        esp_wifi_disconnect();
        esp_wifi_stop();
    }
#endif
    std::lock_guard<std::mutex> lock(mtx_);
    started_ = false;
    status_.sta_priority = 0;
    status_.sta_connected = false;
    status_.softap_active = false;
    status_.sta_ip = "0.0.0.0";
    status_.rssi_dbm = -127;
    status_.state = WifiModeState::OFFLINE_STANDALONE;
}

bool NetworkManager::updateConfig(const NetworkConfig& cfg) {
    {
        std::lock_guard<std::mutex> lock(mtx_);
        cfg_ = cfg;
        status_.hostname = cfg_.mdns_hostname + ".local";
        status_.sta_ssid = cfg_.sta_ssid;
        retry_count_ = 0;
    }
    if (!initialized_) return true;
    stop();
    return start();
}

bool NetworkManager::connectSta(const std::string& ssid, const std::string& password) {
    if (ssid.empty()) return false;
    NetworkConfig next = cfg_;
    next.sta_ssid = ssid;
    next.sta_password = password;
    next.enable_sta = true;
    return updateConfig(next);
}

std::vector<WifiScanEntry> NetworkManager::scanNetworks(uint16_t max_results) {
    std::vector<WifiScanEntry> out;
#ifdef ESP_PLATFORM
    if (!initialized_ || !started_) return out;
    wifi_scan_config_t scfg{};
    scfg.show_hidden = false;
    if (esp_wifi_scan_start(&scfg, true) != ESP_OK) {
        return out;
    }
    uint16_t ap_count = 0;
    if (esp_wifi_scan_get_ap_num(&ap_count) != ESP_OK || ap_count == 0) {
        return out;
    }
    if (ap_count > max_results) ap_count = max_results;
    std::vector<wifi_ap_record_t> recs(ap_count);
    if (esp_wifi_scan_get_ap_records(&ap_count, recs.data()) != ESP_OK) {
        return out;
    }
    out.reserve(ap_count);
    for (uint16_t i = 0; i < ap_count; ++i) {
        WifiScanEntry e{};
        e.ssid = std::string(reinterpret_cast<const char*>(recs[i].ssid),
                             strnlen(reinterpret_cast<const char*>(recs[i].ssid), sizeof(recs[i].ssid)));
        e.rssi_dbm = recs[i].rssi;
        e.channel = recs[i].primary;
        e.auth_mode = authModeName(recs[i].authmode);
        out.push_back(std::move(e));
    }
#else
    (void)max_results;
#endif
    return out;
}

bool NetworkManager::saveCredentialsToNvs() const {
#ifdef ESP_PLATFORM
    nvs_handle_t h{};
    if (nvs_open("suara_net", NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t e1 = nvs_set_str(h, "sta_ssid", cfg_.sta_ssid.c_str());
    esp_err_t e2 = nvs_set_str(h, "sta_pass", cfg_.sta_password.c_str());
    esp_err_t e3 = (e1 == ESP_OK && e2 == ESP_OK) ? nvs_commit(h) : ESP_FAIL;
    nvs_close(h);
    return e3 == ESP_OK;
#else
    return !cfg_.sta_ssid.empty();
#endif
}

bool NetworkManager::loadCredentialsFromNvs(std::string& out_ssid, std::string& out_password) const {
#ifdef ESP_PLATFORM
    nvs_handle_t h{};
    if (nvs_open("suara_net", NVS_READONLY, &h) != ESP_OK) return false;
    size_t ssid_len = 0;
    if (nvs_get_str(h, "sta_ssid", nullptr, &ssid_len) != ESP_OK || ssid_len <= 1 || ssid_len > 64) {
        nvs_close(h);
        return false;
    }
    std::string ssid(ssid_len - 1, '\0');
    if (nvs_get_str(h, "sta_ssid", ssid.data(), &ssid_len) != ESP_OK) {
        nvs_close(h);
        return false;
    }
    std::string pass;
    size_t pass_len = 0;
    if (nvs_get_str(h, "sta_pass", nullptr, &pass_len) == ESP_OK && pass_len > 1 && pass_len <= 128) {
        pass.resize(pass_len - 1);
        nvs_get_str(h, "sta_pass", pass.data(), &pass_len);
    }
    nvs_close(h);
    out_ssid = std::move(ssid);
    out_password = std::move(pass);
    return true;
#else
    (void)out_ssid;
    (void)out_password;
    return false;
#endif
}

bool NetworkManager::clearCredentialsInNvs() const {
#ifdef ESP_PLATFORM
    nvs_handle_t h{};
    if (nvs_open("suara_net", NVS_READWRITE, &h) != ESP_OK) return false;
    nvs_erase_key(h, "sta_ssid");
    nvs_erase_key(h, "sta_pass");
    esp_err_t err = nvs_commit(h);
    nvs_close(h);
    return err == ESP_OK;
#else
    return true;
#endif
}

NetworkManager::StaProfile NetworkManager::profileLocked(size_t index) const {
    return index == 0 ? StaProfile{cfg_.sta_ssid, cfg_.sta_password} : fallback_profiles_[index - 1];
}

std::array<std::string, 3> NetworkManager::profileSsids() const {
    std::lock_guard<std::mutex> lock(mtx_);
    return {cfg_.sta_ssid, fallback_profiles_[0].ssid, fallback_profiles_[1].ssid};
}

bool NetworkManager::saveFallbackProfile(uint8_t priority, const std::string& ssid,
                                         const std::string& password) {
    if (priority < 2 || priority > 3 || ssid.empty() || ssid.size() > 32 ||
        password.size() < 8 || password.size() > 63 ||
        ssid.find('\0') != std::string::npos || password.find('\0') != std::string::npos) return false;

    std::lock_guard<std::mutex> lock(mtx_);
    const size_t index = priority - 2;
#ifdef ESP_PLATFORM
    nvs_handle_t handle{};
    if (nvs_open("suara_net", NVS_READWRITE, &handle) != ESP_OK) return false;
    StoredStaProfile stored{};
    std::memcpy(stored.ssid, ssid.data(), ssid.size());
    std::memcpy(stored.password, password.data(), password.size());
    esp_err_t result = nvs_set_blob(handle, kFallbackKeys[index], &stored, sizeof(stored));
    if (result == ESP_OK) result = nvs_commit(handle);
    nvs_close(handle);
    if (result != ESP_OK) return false;
#endif
    fallback_profiles_[index] = {ssid, password};
    return true;
}

void NetworkManager::scheduleRetryLocked(int64_t now_us) {
    const bool lost_connection = status_.sta_connected;
    status_.sta_connected = false;
    status_.sta_ip = "0.0.0.0";
    status_.rssi_dbm = -127;
    status_.ntp_synced = false;
    status_.sta_priority = 0;
    status_.state = status_.softap_active ? WifiModeState::STA_AND_SOFTAP
                                         : WifiModeState::STA_CONNECTING;
    dhcp_deadline_us_ = 0;
    ++status_.reconnect_attempts;
    next_attempt_us_ = now_us + 1000000;
    if (lost_connection) {
        profile_index_ = 0;
        retry_count_ = 0;
        return;
    }

    const bool has_fallback = !fallback_profiles_[0].ssid.empty() || !fallback_profiles_[1].ssid.empty();
    const uint8_t attempts = has_fallback ? 3 : std::max<uint8_t>(1, cfg_.sta_max_retries);
    if (++retry_count_ < attempts) return;

    retry_count_ = 0;
    const std::array<bool, 3> configured = {
        !cfg_.sta_ssid.empty(), !fallback_profiles_[0].ssid.empty(), !fallback_profiles_[1].ssid.empty()
    };
    do {
        profile_index_ = (profile_index_ + 1) % configured.size();
        if (profile_index_ == 0) next_attempt_us_ = now_us + 15000000;
    } while (!configured[profile_index_] &&
             std::any_of(configured.begin(), configured.end(), [](bool set) { return set; }));
}

void NetworkManager::pollSta() {
#ifdef ESP_PLATFORM
    const int64_t now_us = esp_timer_get_time();
    bool dhcp_timed_out = false;
    StaProfile profile;
    uint8_t priority = 0;
    {
        std::lock_guard<std::mutex> lock(mtx_);
        if (!started_ || !cfg_.enable_sta || status_.sta_connected) return;
        if (dhcp_deadline_us_ != 0 && now_us >= dhcp_deadline_us_) {
            dhcp_deadline_us_ = 0;
            dhcp_timed_out = true;
        } else if (next_attempt_us_ != 0 && now_us >= next_attempt_us_) {
            const std::array<bool, 3> configured = {
                !cfg_.sta_ssid.empty(), !fallback_profiles_[0].ssid.empty(), !fallback_profiles_[1].ssid.empty()
            };
            for (size_t i = 0; i < configured.size() && !configured[profile_index_]; ++i) {
                profile_index_ = (profile_index_ + 1) % configured.size();
            }
            next_attempt_us_ = 0;
            if (!configured[profile_index_]) return;
            profile = profileLocked(profile_index_);
            priority = static_cast<uint8_t>(profile_index_ + 1);
            status_.sta_priority = priority;
            status_.sta_ssid = profile.ssid;
        }
    }
    if (dhcp_timed_out) {
        ESP_LOGW(kTag, "No DHCP address after 15 seconds, retrying Wi-Fi");
        if (esp_wifi_disconnect() != ESP_OK) {
            std::lock_guard<std::mutex> lock(mtx_);
            if (status_.sta_priority != 0 && !status_.sta_connected) scheduleRetryLocked(now_us);
        }
        return;
    }
    if (priority == 0) return;

    wifi_config_t config{};
    std::memcpy(config.sta.ssid, profile.ssid.data(), std::min(profile.ssid.size(), sizeof(config.sta.ssid)));
    std::memcpy(config.sta.password, profile.password.data(),
                std::min(profile.password.size(), sizeof(config.sta.password)));
    config.sta.threshold.authmode = profile.password.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    config.sta.pmf_cfg.capable = true;
    ESP_LOGI(kTag, "Wi-Fi STA trying priority=%u SSID='%s'", static_cast<unsigned>(priority), profile.ssid.c_str());
    esp_err_t result = esp_wifi_set_config(WIFI_IF_STA, &config);
    if (result == ESP_OK) result = esp_wifi_connect();
    if (result != ESP_OK) {
        ESP_LOGW(kTag, "Could not start Wi-Fi attempt: %s", esp_err_to_name(result));
        std::lock_guard<std::mutex> lock(mtx_);
        if (status_.sta_priority == priority) scheduleRetryLocked(now_us);
    }
#endif
}

void NetworkManager::refreshRssi() {
#ifdef ESP_PLATFORM
    wifi_ap_record_t info{};
    if (esp_wifi_sta_get_ap_info(&info) == ESP_OK) {
        std::lock_guard<std::mutex> lock(mtx_);
        status_.rssi_dbm = info.rssi;
    }
#endif
}

std::string NetworkManager::statusJson() const {
    const NetworkStatus st = status();
    std::ostringstream oss;
    oss << "{\"state\":\"" << stateToString(st.state) << "\","
        << "\"sta_connected\":" << (st.sta_connected ? "true" : "false") << ","
        << "\"sta_priority\":" << static_cast<unsigned>(st.sta_priority) << ","
        << "\"sta_ssid\":\"" << jsonEscape(st.sta_ssid) << "\","
        << "\"softap_active\":" << (st.softap_active ? "true" : "false") << ","
        << "\"mdns_active\":" << (st.mdns_active ? "true" : "false") << ","
        << "\"ntp_synced\":" << (st.ntp_synced ? "true" : "false") << ","
        << "\"rssi_dbm\":" << static_cast<int>(st.rssi_dbm) << ","
        << "\"sta_ip\":\"" << st.sta_ip << "\","
        << "\"ap_ip\":\"" << st.ap_ip << "\","
        << "\"hostname\":\"" << st.hostname << "\","
        << "\"reconnect_attempts\":" << st.reconnect_attempts << "}";
    return oss.str();
}

} // namespace net
} // namespace suara
