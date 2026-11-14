//
// Created by crdup on 2026-11-14.
//

#ifndef TELEMETRYBOARD_SENSOR_HALL_H
#define TELEMETRYBOARD_SENSOR_HALL_H

#include <stdbool.h>

bool Hall_Init(void);

void *Hall_Task(void *arg);

void Hall_Close(void);

#endif //TELEMETRYBOARD_SENSOR_HALL_H