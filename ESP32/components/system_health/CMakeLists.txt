idf_component_register(
    SRCS "src/system_health.cpp"
    INCLUDE_DIRS "include"
    REQUIRES board_config esp_timer
)
