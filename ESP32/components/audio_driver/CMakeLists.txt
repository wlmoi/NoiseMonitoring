idf_component_register(
    SRCS "src/audio_driver.cpp"
    INCLUDE_DIRS "include"
    REQUIRES board_config audio_integrity driver esp_timer
)
