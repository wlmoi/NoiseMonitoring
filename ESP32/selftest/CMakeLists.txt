idf_component_register(
    SRCS "src/selftest.cpp"
    INCLUDE_DIRS "include"
    REQUIRES board_config audio_integrity recorder data_logger gps_driver soundscape system_health
)
