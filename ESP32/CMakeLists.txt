cmake_minimum_required(VERSION 3.16)

set(PROJECT_VER "2.0.0")

# Include all SUARA modular firmware components
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/components"
    "${CMAKE_CURRENT_LIST_DIR}/selftest"
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

project(suara_esp32s3)
