/** @file sensor_drivers.h
 *  @brief Internal sensor driver interface used by the sensor manager.
 *  @details Every driver fills only its own fields and leaves them invalid
 *           when its hardware is unavailable, so a missing sensor never stops
 *           the others. Drivers reconnect by themselves.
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

#ifdef TELEMETRY_WITH_MCP2221
/**
 * @brief Copies the current Hall wheel speed and distance into a sample.
 * @details Opens the "HALL-SENSOR" chip on first use and retries every five
 *          seconds while it is missing. Sampling runs in its own thread.
 */
void hall_driver_read(SensorData *sample);

/** @brief Stops the Hall sampling thread and closes the chip. */
void hall_driver_cleanup(void);

/**
 * @brief Reads one accelerometer sample into a sample.
 * @details Opens the "ACCELEROMETER-SESNSOR" chip on first use and retries
 *          every five seconds while it is missing.
 */
void accel_driver_read(SensorData *sample);

/** @brief Closes the accelerometer chip. */
void accel_driver_cleanup(void);
#endif

#endif
