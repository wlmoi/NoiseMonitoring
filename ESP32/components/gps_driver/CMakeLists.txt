idf_component_register(
    SRCS "src/gps_driver.cpp"
    INCLUDE_DIRS "include"
    REQUIRES board_config driver esp_timer
)
