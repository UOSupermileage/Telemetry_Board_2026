//
// Created by crdup on 2026-11-14.
//

#include "sensors/sensor_manager.h"

#include "sensors/sensor_GPS.h"
#include "sensors/sensor_Hall.h"
#include "sensors/sensor_Accelerometer.h"

#include <pthread.h>

static pthread_t gps_thread;
static pthread_t hall_thread;
static pthread_t accel_thread;

bool sensors_init(void) {

    if (!GPS_Init()) return false;
    if (!Hall_Init()) return false;
    if (!Accelerometer_Init()) return false;

    return true;
}

bool sensors_start(void) {

    pthread_create(&gps_thread, NULL, GPS_Task, NULL);
    pthread_create(&hall_thread, NULL, Hall_Task, NULL);
    pthread_create(&accel_thread, NULL, Accelerometer_Task, NULL);

    return true;
}

void sensors_cleanup(void) {

    // Signal tasks to stop and join threads

    GPS_Close();
    Hall_Close();
    Accelerometer_Close();
}