//
// Created by crdup on 2026-11-14.
//

#ifndef TELEMETRYBOARD_SENSOR_ACCELEROMETER_H
#define TELEMETRYBOARD_SENSOR_ACCELEROMETER_H

#include <stdbool.h>

bool Accelerometer_Init(void);

void *Accelerometer_Task(void *arg);

void Accelerometer_Close(void);

#endif //TELEMETRYBOARD_SENSOR_ACCELEROMETER_H