idf_component_register(
    SRCS "src/network_manager.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_wifi esp_netif esp_event nvs_flash
    PRIV_REQUIRES mdns esp_timer
)
