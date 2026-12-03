#include "suara_app.h"

#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char* kMainTag = "suara_main";

extern "C" void app_main(void) {
    ESP_LOGI(kMainTag, "Booting SUARA ESP32-S3 Precision Acoustic Instrument v%s",
             suara::board::kFirmwareVersion);

    static suara::SuaraApp app;
    suara::board::BoardRuntimeConfig hw{};
    hw.camera_enabled = true;
    hw.sdcard_enabled = false;       // Provisional pins: enable after physical verification
#if CONFIG_SUARA_GPS_ENABLED
    hw.gps_enabled = true;
#endif
    hw.power_monitor_enabled = false;// Optional INA219
    hw.env_sensor_enabled = false;   // Optional BME280

    if (!app.init(hw, "/storage/suara_journal.bin")) {
        ESP_LOGE(kMainTag, "SuaraApp initialization failed!");
        return;
    }

    app.startTasks();

    // Keep app_main task alive as a low-priority watchdog monitor
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
#else
#include <iostream>
int main() {
    suara::SuaraApp app;
    suara::board::BoardRuntimeConfig hw{};
    hw.camera_enabled = false;
    app.init(hw, "", "");
    std::cout << app.terminal().execute("version").text << "\n";
    std::cout << app.terminal().execute("selftest").text << "\n";
    return 0;
}
#endif
