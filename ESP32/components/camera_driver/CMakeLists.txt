idf_component_register(
    SRCS "src/camera_driver.cpp"
    INCLUDE_DIRS "include"
    REQUIRES board_config esp_timer
    PRIV_REQUIRES esp32-camera
)
