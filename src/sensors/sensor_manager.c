/** @file sensor_manager.c
 *  @brief Combines readings from the telemetry sensor drivers.
 */
#include "sensors.h"
#include "sensor_drivers.h"

bool sensors_init(void)
{
    return true;
}

SensorData sensors_read(void)
{
    SensorData sample = {0};
#ifdef TELEMETRY_WITH_GPS
    gps_driver_read(&sample);
#endif
    return sample;
}

void sensors_cleanup(void)
{
#ifdef TELEMETRY_WITH_GPS
    gps_driver_cleanup();
#endif
}
