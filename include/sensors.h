/** @file sensors.h
 *  @brief Lifecycle and sampling API for the telemetry sensors.
 */
#ifndef SENSORS_H
#define SENSORS_H

#include <stdbool.h>
#include "telemetry.h"

/**
 * @brief Initializes sensor acquisition.
 * @return True when sampling can start. GPS connects during sampling.
 */
bool sensors_init(void);

/**
 * @brief Collects one telemetry sample.
 * @return Sensor readings with validity flags for each available measurement.
 */
SensorData sensors_read(void);

/** @brief Releases sensor resources after sampling stops. */
void sensors_cleanup(void);

#endif
