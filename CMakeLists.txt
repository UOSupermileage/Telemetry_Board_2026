cmake_minimum_required(VERSION 3.16)

project(TelemetryBoard LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(MOSQUITTO REQUIRED IMPORTED_TARGET libmosquitto)

option(TELEMETRY_WITH_GPS "Read the GNSS receiver through gpsd" ON)
option(TELEMETRY_WITH_MCP2221 "Read the Hall and accelerometer sensors through MCP2221A USB bridges" ON)
option(TELEMETRY_BUILD_TOOLS "Build the hardware debugging tools in tools/" ON)

add_executable(TelemetryBoard
        src/main.c
        src/sensors/sensor_manager.c
        src/mqtt_client.c
        src/offline_buffer.c
        src/processing.c
        src/sensors/sensor_drivers.h
)

if(TELEMETRY_WITH_GPS)
    pkg_check_modules(GPSD REQUIRED IMPORTED_TARGET libgps>=3.22)
    target_sources(TelemetryBoard PRIVATE src/sensors/gps_driver.c)
    target_compile_definitions(TelemetryBoard PRIVATE TELEMETRY_WITH_GPS)
    target_link_libraries(TelemetryBoard PRIVATE PkgConfig::GPSD)
endif()

if(TELEMETRY_WITH_MCP2221)
    pkg_check_modules(HIDAPI REQUIRED IMPORTED_TARGET hidapi-libusb)

    # The MCP2221A transport and sensor drivers, shared with the tools.
    add_library(mcp2221_sensors STATIC
            src/sensors/mcp2221.c
            src/sensors/hall_driver.c
            src/sensors/accel_driver.c
    )
    target_include_directories(mcp2221_sensors PUBLIC
            ${PROJECT_SOURCE_DIR}/include
            ${PROJECT_SOURCE_DIR}/src/sensors
    )
    target_link_libraries(mcp2221_sensors PUBLIC PkgConfig::HIDAPI Threads::Threads)

    target_compile_definitions(TelemetryBoard PRIVATE TELEMETRY_WITH_MCP2221)
    target_link_libraries(TelemetryBoard PRIVATE mcp2221_sensors)
endif()

target_include_directories(TelemetryBoard PRIVATE
        ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(TelemetryBoard PRIVATE
        PkgConfig::MOSQUITTO
        Threads::Threads
        m
)

# Unit tests: no hardware or broker needed. Run with `ctest --test-dir build`.
enable_testing()

add_executable(test_mqtt_payload tests/test_mqtt_payload.c src/processing.c)
target_include_directories(test_mqtt_payload PRIVATE ${PROJECT_SOURCE_DIR}/include)
add_test(NAME mqtt_payload COMMAND test_mqtt_payload)

add_executable(test_processing tests/test_processing.c src/processing.c src/offline_buffer.c)
target_include_directories(test_processing PRIVATE ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(test_processing PRIVATE m)
add_test(NAME processing COMMAND test_processing)

# Hardware debugging tools.
if(TELEMETRY_BUILD_TOOLS)
    add_executable(gpsview tools/gpsview.c tools/util.c)
    target_link_libraries(gpsview PRIVATE m)

    add_executable(gpscmd tools/gpscmd.c tools/serial.c tools/util.c)

    add_executable(can_reader tools/can_reader.c)

    if(TELEMETRY_WITH_MCP2221)
        add_executable(hall_test tools/hall_test.c)
        target_link_libraries(hall_test PRIVATE mcp2221_sensors)

        add_executable(accel_test tools/accel_test.c)
        target_link_libraries(accel_test PRIVATE mcp2221_sensors)
    endif()
endif()
