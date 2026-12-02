cmake_minimum_required(VERSION 3.16.0)

# Single sdkconfig for every way of building (PlatformIO, idf.py, IDE buttons)
if(NOT DEFINED SDKCONFIG)
    set(SDKCONFIG "${CMAKE_SOURCE_DIR}/sdkconfig.esp32_board_deploy")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(Overlord)
