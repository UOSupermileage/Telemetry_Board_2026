/** @file sensor_manager.c
 *  @brief Combines readings from the telemetry sensor drivers.
 */
#include "sensors.h"
#include "sensor_drivers.h"

#include <stdio.h>

#ifdef TELEMETRY_WITH_MCP2221
#include <hidapi/hidapi.h>
#endif

bool sensors_init(void)
{
#ifdef TELEMETRY_WITH_MCP2221
    if (hid_init() != 0) {
        fprintf(stderr, "Could not initialize hidapi for the MCP2221A sensors.\n");
        return false;
    }
#endif
    return true;
}

SensorData sensors_read(void)
{
    SensorData sample = {0};
#ifdef TELEMETRY_WITH_GPS
    gps_driver_read(&sample);
#endif
#ifdef TELEMETRY_WITH_MCP2221
    hall_driver_read(&sample);
    accel_driver_read(&sample);
#endif
    return sample;
}

void sensors_cleanup(void)
{
#ifdef TELEMETRY_WITH_GPS
    gps_driver_cleanup();
#endif
#ifdef TELEMETRY_WITH_MCP2221
    hall_driver_cleanup();
    accel_driver_cleanup();
    hid_exit();
#endif
}
