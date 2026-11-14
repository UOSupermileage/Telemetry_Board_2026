//
// Created by crdup on 2026-11-14.
//

#ifndef TELEMETRYBOARD_SENSOR_GPS_H
#define TELEMETRYBOARD_SENSOR_GPS_H

#include <stdbool.h>

bool GPS_Init(void);

void *GPS_Task(void *arg);

void GPS_Close(void);

#endif //TELEMETRYBOARD_SENSOR_GPS_H