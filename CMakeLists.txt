cmake_minimum_required(VERSION 3.16)

project(TelemetryBoard LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(MOSQUITTO REQUIRED IMPORTED_TARGET libmosquitto)

option(TELEMETRY_WITH_GPS "Read the GNSS receiver through gpsd" ON)

add_executable(TelemetryBoard
        src/main.c
        src/sensors/sensor_manager.c
        src/mqtt_client.c
        src/processing.c
        src/sensors/sensor_drivers.h
)

if(TELEMETRY_WITH_GPS)
    pkg_check_modules(GPSD REQUIRED IMPORTED_TARGET libgps>=3.22)
    target_sources(TelemetryBoard PRIVATE src/sensors/gps_driver.c)
    target_compile_definitions(TelemetryBoard PRIVATE TELEMETRY_WITH_GPS)
    target_link_libraries(TelemetryBoard PRIVATE PkgConfig::GPSD)
endif()

target_include_directories(TelemetryBoard PRIVATE
        ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(TelemetryBoard PRIVATE
        PkgConfig::MOSQUITTO
        m
)
