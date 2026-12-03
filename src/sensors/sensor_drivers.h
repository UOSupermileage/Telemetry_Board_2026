/** @file sensor_drivers.h
 *  @brief Internal sensor driver interface used by the sensor manager.
 */
#ifndef SENSOR_DRIVERS_H
#define SENSOR_DRIVERS_H

#include "telemetry.h"

#ifdef TELEMETRY_WITH_GPS
/**
 * @brief Polls local gpsd and copies the latest fresh GPS fields into a sample.
 * @param[in,out] sample Destination whose GPS fields are replaced.
 * @details Connects lazily, retries at one-second intervals, and polls only
 *          immediately available reports. Call from the sensor sampling thread.
 */
void gps_driver_read(SensorData *sample);

/** @brief Closes the GPS session and clears cached readings and retry state. */
void gps_driver_cleanup(void);
#endif

#endif
