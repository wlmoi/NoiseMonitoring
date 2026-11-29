idf_component_register(
    SRCS "src/web_server.cpp"
    INCLUDE_DIRS "include" "../../web/generated"
    REQUIRES board_config telemetry mqtt_service network_manager recorder data_logger camera_driver soundscape system_health terminal selftest acoustic_engine esp_http_server
)
