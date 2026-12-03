idf_component_register(
    SRCS "src/mqtt_service.cpp"
    INCLUDE_DIRS "include"
    REQUIRES telemetry mqtt mbedtls
)
