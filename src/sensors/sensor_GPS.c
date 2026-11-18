
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>
#include <time.h>

#include <gps.h>

#include "sensors/sensor_GPS.h"
#include "communication/mqtt_client.h"


// GPSD connection
#define GPSD_HOST "localhost"
#define GPSD_PORT "2947"

// GPS task state
static struct gps_data_t gps_data;
static atomic_bool gps_running = false;
static bool gps_initialized = false;


// Processed GPS data
typedef struct {
    double latitude;
    double longitude;
    double altitude_m;
    double speed_kmh;

    int fix_mode;

    int64_t timestamp_ms;

    bool position_valid;
    bool altitude_valid;
    bool speed_valid;
    bool timestamp_valid;
    bool gps_fix;
} GPSData;


// ----------------------------------------
// Initialize GPS
// ----------------------------------------
bool GPS_Init(void)
{
    printf("Initializing GPS...\n");

    // Connect to GPSD
    if (gps_open(GPSD_HOST, GPSD_PORT, &gps_data) != 0) {
        fprintf(stderr, "Could not connect to GPSD\n");
        return false;
    }

    // Enable GPSD data streaming
    if (gps_stream(&gps_data, WATCH_ENABLE | WATCH_JSON, NULL) != 0) {
        fprintf(stderr, "Could not enable GPSD streaming\n");
        gps_close(&gps_data);
        return false;
    }

    gps_initialized = true;
    atomic_store(&gps_running, true);

    printf("GPS initialized successfully\n");

    return true;
}


// ----------------------------------------
// Read GPSD data
// ----------------------------------------
static bool GPS_Read(void)
{
    // Wait up to 500 ms for GPS data
    if (!gps_waiting(&gps_data, 500000))
        return false;

    if (gps_read(&gps_data, NULL, 0) < 0) {
        fprintf(stderr, "GPSD read failed\n");
        return false;
    }

    return true;
}


// ----------------------------------------
// Process GPS data
// ----------------------------------------
static GPSData GPS_Process(void)
{
    GPSData result = {0};

    // Determine whether a valid GPS fix exists
    result.fix_mode = gps_data.fix.mode;

    result.gps_fix =
        gps_data.fix.mode >= MODE_2D;

    // Position
    if (gps_data.set & LATLON_SET) {
        result.latitude = gps_data.fix.latitude;
        result.longitude = gps_data.fix.longitude;

        result.position_valid = result.gps_fix;
    }

    // Altitude
    if ((gps_data.set & ALTITUDE_SET) && result.gps_fix) {
        result.altitude_m = gps_data.fix.altitude;
        result.altitude_valid = true;
    }

    // Speed
    if ((gps_data.set & SPEED_SET) && result.gps_fix) {
        // GPSD reports speed in metres per second
        result.speed_kmh = gps_data.fix.speed * 3.6;
        result.speed_valid = true;
    }

    // GPS timestamp
    if (gps_data.set & TIME_SET) {
        result.timestamp_ms =
            ((int64_t)gps_data.fix.time.tv_sec * 1000) +
            (gps_data.fix.time.tv_nsec / 1000000);

        result.timestamp_valid = true;
    }

    return result;
}


// ----------------------------------------
// Create and publish GPS snapshot
// ----------------------------------------
static void GPS_CreateSnapshot(GPSData *data)
{
    char json[512];

    snprintf(json, sizeof(json),
        "{"
            "\"sensor\":\"gps\","
            "\"latitude\":%.8f,"
            "\"longitude\":%.8f,"
            "\"altitude_m\":%.2f,"
            "\"speed_kmh\":%.2f,"
            "\"fix_mode\":%d,"
            "\"gps_fix\":%s,"
            "\"position_valid\":%s,"
            "\"altitude_valid\":%s,"
            "\"speed_valid\":%s,"
            "\"timestamp_valid\":%s,"
            "\"timestamp_ms\":%lld"
        "}",
        data->latitude,
        data->longitude,
        data->altitude_m,
        data->speed_kmh,
        data->fix_mode,
        data->gps_fix ? "true" : "false",
        data->position_valid ? "true" : "false",
        data->altitude_valid ? "true" : "false",
        data->speed_valid ? "true" : "false",
        data->timestamp_valid ? "true" : "false",
        (long long)data->timestamp_ms
    );

    mqtt_client_publish("telemetry/gps", json);
}


// ----------------------------------------
// GPS task
// ----------------------------------------
void *GPS_Task(void *arg)
{
    (void)arg;

    while (atomic_load(&gps_running)) {

        // 1. Read GPSD update
        if (!GPS_Read())
            continue;

        // 2. Process GPS measurements
        GPSData data = GPS_Process();

        // 3. Create and publish snapshot
        GPS_CreateSnapshot(&data);
    }

    return NULL;
}


// ----------------------------------------
// Stop GPS task
// ----------------------------------------
void GPS_Stop(void)
{
    atomic_store(&gps_running, false);
}


// ----------------------------------------
// Close GPS
// ----------------------------------------
void GPS_Close(void)
{
    GPS_Stop();

    if (gps_initialized) {
        gps_stream(&gps_data, WATCH_DISABLE, NULL);
        gps_close(&gps_data);

        gps_initialized = false;
    }

    printf("GPS closed\n");
}
