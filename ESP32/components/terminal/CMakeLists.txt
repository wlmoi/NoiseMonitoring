idf_component_register(
    SRCS "src/terminal.cpp"
    INCLUDE_DIRS "include"
    REQUIRES board_config audio_integrity audio_driver recorder data_logger camera_driver gps_driver power_monitor environmental_sensor soundscape telemetry mqtt_service network_manager system_health acoustic_engine audio_classifier vision_classifier object_tracker sensor_fusion driver
)
