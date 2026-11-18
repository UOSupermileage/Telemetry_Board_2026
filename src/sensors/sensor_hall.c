//
// Created by crdup on 2026-11-17.
//


#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include "sensors/sensor_Hall.h"
#include "drivers/MCP2221_ADC.h"
#include "communication/mqtt_client.h"

// Configuration
#define HALL_PRODUCT_NAME "HALL-SENSOR"
#define HALL_ADC_CHANNEL  2       // GP3 = ADC array index 0
#define HALL_THRESHOLD    512     // Example threshold
#define HALL_SAMPLE_RATE  100.0   // Placeholder: measure actual rate
#define HALL_BUFFER_SIZE  100

// Hall sensor data
typedef struct {
    int pulse_count;
    double frequency_hz;
} HallData;

// Previous state is retained between processing windows
static bool previous_state = false;

// Device handle
static MCP2221_ADC_Device *hall_device = NULL;


// ----------------------------------------
// Initialize Hall sensor
// ----------------------------------------
bool Hall_Init(void)
{
    printf("Initializing Hall sensor...\n");

    // Find and open the MCP2221A named HALL-SENSOR
    hall_device = MCP2221_ADC_Open(HALL_PRODUCT_NAME);

    if (hall_device == NULL) {
        fprintf(stderr, "Failed to open Hall ADC device\n");
        return false;
    }

    // Configure GP1, GP2 and GP3 as ADC inputs
    if (!MCP2221_ADC_Configure(hall_device)) {
        fprintf(stderr, "Failed to configure Hall ADC\n");
        MCP2221_ADC_Close(hall_device);
        hall_device = NULL;
        return false;
    }

    printf("Hall sensor initialized successfully\n");
    return true;
}


// ----------------------------------------
// Read Hall ADC samples
// ----------------------------------------
static size_t Hall_Read(uint16_t *samples, size_t buffer_size)
{
    uint16_t adc[3];
    size_t count = 0;

    for (size_t i = 0; i < buffer_size; i++) {

        if (!MCP2221_ADC_Read(hall_device, adc)) {
            fprintf(stderr, "Hall ADC read failed\n");
            break;
        }

        // GP1 is ADC array index 0
        samples[count++] = adc[HALL_ADC_CHANNEL];
    }

    return count;
}


// ----------------------------------------
// Process Hall samples
// ----------------------------------------
static HallData Hall_Process(
    const uint16_t *samples,
    size_t sample_count,
    double sample_rate_hz
) {
    HallData result = {0};

    for (size_t i = 0; i < sample_count; i++) {

        // Convert ADC reading to HIGH/LOW
        bool current_state = samples[i] >= HALL_THRESHOLD;

        // Detect rising edge
        if (!previous_state && current_state) {
            result.pulse_count++;
        }

        previous_state = current_state;
    }

    // Calculate measurement window
    double window_seconds = sample_count / sample_rate_hz;

    if (window_seconds > 0) {
        result.frequency_hz =
            result.pulse_count / window_seconds;
    }

    return result;
}


// ----------------------------------------
// Create and publish telemetry
// ----------------------------------------
static void Hall_CreateSnapshot(HallData *data)
{
    char json[256];

    snprintf(json, sizeof(json),
        "{"
            "\"sensor\":\"hall\","
            "\"pulse_count\":%d,"
            "\"frequency_hz\":%.2f"
        "}",
        data->pulse_count,
        data->frequency_hz
    );

    mqtt_client_publish("telemetry/hall", json);
}


// ----------------------------------------
// Hall sensor task
// ----------------------------------------
void *Hall_Task(void *arg)
{
    (void)arg;

    uint16_t samples[HALL_BUFFER_SIZE];

    while (running) {

        // 1. Acquire ADC samples
        size_t count = Hall_Read(samples, HALL_BUFFER_SIZE);

        if (count == 0)
            continue;

        // 2. Process samples
        HallData data = Hall_Process(
            samples,
            count,
            HALL_SAMPLE_RATE
        );

        // 3. Create and publish telemetry
        Hall_CreateSnapshot(&data);
    }

    return NULL;
}


// ----------------------------------------
// Close Hall sensor
// ----------------------------------------
void Hall_Close(void)
{
    if (hall_device != NULL) {
        MCP2221_ADC_Close(hall_device);
        hall_device = NULL;
    }

    printf("Hall sensor closed\n");
}
