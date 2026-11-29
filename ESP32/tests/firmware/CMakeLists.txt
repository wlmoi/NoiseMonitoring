idf_component_register(
    SRCS "test_suara_firmware.cpp"
    INCLUDE_DIRS "."
    REQUIRES unity board_config acoustic_engine audio_driver recorder data_logger telemetry terminal system_health selftest
)
