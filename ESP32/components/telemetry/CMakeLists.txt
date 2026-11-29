idf_component_register(
    SRCS "src/telemetry.cpp"
    INCLUDE_DIRS "include"
    REQUIRES acoustic_engine gps_driver power_monitor audio_integrity system_health audio_classifier vision_classifier object_tracker sensor_fusion
)
