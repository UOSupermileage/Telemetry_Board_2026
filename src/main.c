#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <signal.h>
#include <time.h>

#include "telemetry.h"
#include "sensors.h"
#include "processing.h"
//#include "csv_logger.h"
#include "mqtt_client.h"

/* Configuration */
#define CAR_ID "car1"
#define SAMPLE_INTERVAL_MS 100
#define PUBLISH_INTERVAL_MS 1000
#define MQTT_RETRY_INTERVAL_MS 5000

/*
 * DESCRIPTION: This is the main function that will be
 * coordinating everything.
 *
 * Notes:
 * This assumes the header files provide the functions shown below.
 *
 * With this configuration, the following metrics have been set:
 *
 * Read hardware sensors 10 times per second.
 * Publish the latest available telemetry once per second.
 * Stop and close resources on Ctrl+C or SIGTERM.
 */

/* Allows the program to stop cleanly with Ctrl+C. */
static volatile sig_atomic_t running = 1;

static void handle_signal(int signal_number)
{
   (void)signal_number;
   running = 0;
}

/* Wait for a specified number of milliseconds. */
static void sleep_ms(long milliseconds)
{
   struct timespec delay;

   delay.tv_sec = milliseconds / 1000;
   delay.tv_nsec = (milliseconds % 1000) * 1000000L;

   // Note: nanosleep() requires the appropriate POSIX environment
   while (nanosleep(&delay, &delay) == -1 && running) {
      /* Resume waiting if interrupted by a signal. */
   }
}

int main(void)
{
   signal(SIGINT, handle_signal);
   signal(SIGTERM, handle_signal);
#ifdef TELEMETRY_WITH_GPS
   /* A gpsd disconnect during the subscription write is a recoverable error. */
   signal(SIGPIPE, SIG_IGN);
#endif

   printf("Starting Supermileage telemetry system...\n");

   /* 1. Initialize the sensors. */
   if (!sensors_init()) {
      fprintf(stderr, "Failed to initialize sensors.\n");
      return 1;
   }

   /* 2. Open the local CSV log. */
   //if (!csv_logger_init("telemetry.csv")) {
     // fprintf(stderr, "Failed to open CSV logger.\n");
    //  sensors_cleanup();
    //  return 1;
   //}

   puts("Telemetry system running. Press Ctrl+C to stop.");
   fflush(stdout);

   bool mqtt_ready = false;
   long elapsed_ms = 0;

   /* 4. Main telemetry loop. */
   while (running) {
      /* Keep the GPS console available while waiting for the local broker. */
      if (!mqtt_ready && elapsed_ms == 0) {
         mqtt_ready = mqtt_client_init(CAR_ID);
         if (!mqtt_ready)
            fprintf(stderr, "MQTT unavailable. Retrying in five seconds.\n");
      }

      /* Read the current sensor values. */
      SensorData raw_data = sensors_read();

      /* Convert raw readings into the V2 telemetry format. */
      TelemetrySnapshot snapshot =
           processing_build_snapshot(&raw_data);

      /* Save every processed sample locally. */
     // csv_logger_write(&snapshot);

      /*
       * Publish once per second.
       * Sensor sampling and network publishing have
       * separate rates.
       */

      if (elapsed_ms % PUBLISH_INTERVAL_MS == 0) {
         char json[1024];

         /* An empty object means no hardware fields were available. */
         if (processing_to_json(&snapshot, json, sizeof(json)) && json[1] != '}') {
            puts(json);
            fflush(stdout); /* Show each sample promptly in the remote console. */

            if (mqtt_ready && !mqtt_client_publish(json)) {
               fprintf(stderr, "Could not publish telemetry.\n");
            }
         }
      }

      sleep_ms(SAMPLE_INTERVAL_MS);
      elapsed_ms = (elapsed_ms + SAMPLE_INTERVAL_MS) % MQTT_RETRY_INTERVAL_MS;
   }

   /* 5. Clean up resources before exiting. */
   printf("\nStopping telemetry system...\n");

   mqtt_client_cleanup();
  // csv_logger_close();
   sensors_cleanup();

   printf("Telemetry system stopped.\n");
   return 0;
}
