//
// Created by crdup on 2026-10-25.
//


#ifndef PROCESSING_H
#define PROCESSING_H

#include <stdbool.h>
#include <stddef.h>
#include "telemetry.h"

/* Mean of the valid readings taken during one output interval. */
typedef struct {
    double sum;
    int count;
} IntervalMean;

/* Adds a reading; invalid readings are ignored. */
void interval_mean_add(IntervalMean *mean, SensorReading reading);

/* Returns the mean (invalid when nothing was added) and starts a new interval. */
SensorReading interval_mean_take(IntervalMean *mean);

TelemetrySnapshot processing_build_snapshot(
    const SensorData *data
);

bool processing_to_json(
    const TelemetrySnapshot *snapshot,
    char *buffer,
    size_t buffer_size
);

#endif
