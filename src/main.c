#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

#include "telemetry.h"
#include "sensors.h"
#include "processing.h"
//#include "csv_logger.h"
#include "mqtt_client.h"
#include "offline_buffer.h"

/* Defaults, overridable on the command line. */
#define DEFAULT_CAR_ID "car1"
#define DEFAULT_MQTT_HOST "localhost"
#define DEFAULT_MQTT_PORT 1883

#define SAMPLE_INTERVAL_MS 100
#define PUBLISH_INTERVAL_MS 1000

/*
 * DESCRIPTION: This is the main function that will be
 * coordinating everything.
 *
 * Read hardware sensors 10 times per second.
 * Publish the latest available telemetry once per second, with the
 * accelerometer averaged over that second.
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

static void usage(const char *program)
{
   fprintf(stderr,
           "usage: %s [-c car_id] [-H mqtt_host] [-P mqtt_port]\n"
           "  defaults: -c %s -H %s -P %d\n",
           program, DEFAULT_CAR_ID, DEFAULT_MQTT_HOST, DEFAULT_MQTT_PORT);
}

int main(int argc, char **argv)
{
   const char *car_id = DEFAULT_CAR_ID;
   const char *mqtt_host = DEFAULT_MQTT_HOST;
   int mqtt_port = DEFAULT_MQTT_PORT;
   int opt;

   while ((opt = getopt(argc, argv, "c:H:P:h")) != -1) {
      switch (opt) {
      case 'c': car_id = optarg; break;
      case 'H': mqtt_host = optarg; break;
      case 'P': mqtt_port = atoi(optarg); break;
      default:
         usage(argv[0]);
         return opt == 'h' ? 0 : 2;
      }
   }
   if (mqtt_port <= 0 || mqtt_port > 65535) {
      fprintf(stderr, "-P must be a TCP port number.\n");
      return 2;
   }

   signal(SIGINT, handle_signal);
   signal(SIGTERM, handle_signal);
   /* A gpsd or broker disconnect during a write is a recoverable error. */
   signal(SIGPIPE, SIG_IGN);

   printf("Starting Supermileage telemetry system...\n");

   /* 1. Initialize the sensors. Missing hardware is retried while running. */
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

   /* 3. Start the MQTT connection. It connects and reconnects in the background. */
   if (!mqtt_client_init(mqtt_host, mqtt_port, car_id)) {
      fprintf(stderr, "Failed to start the MQTT client.\n");
      sensors_cleanup();
      return 1;
   }

   puts("Telemetry system running. Press Ctrl+C to stop.");
   fflush(stdout);

   bool link_up = false;
   long elapsed_ms = 0;
   IntervalMean ax = {0}, ay = {0}, az = {0};

   /* 4. Main telemetry loop. */
   while (running) {
      /* Read the current sensor values. */
      SensorData raw_data = sensors_read();

      interval_mean_add(&ax, raw_data.acceleration_x_g);
      interval_mean_add(&ay, raw_data.acceleration_y_g);
      interval_mean_add(&az, raw_data.acceleration_z_g);

      /*
       * Publish once per second.
       * Sensor sampling and network publishing have
       * separate rates.
       */
      elapsed_ms += SAMPLE_INTERVAL_MS;
      if (elapsed_ms >= PUBLISH_INTERVAL_MS) {
         elapsed_ms = 0;

         /* Telemetry V2: ax, ay, az are means over the output interval. */
         raw_data.acceleration_x_g = interval_mean_take(&ax);
         raw_data.acceleration_y_g = interval_mean_take(&ay);
         raw_data.acceleration_z_g = interval_mean_take(&az);

         /* Convert raw readings into the V2 telemetry format. */
         TelemetrySnapshot snapshot =
              processing_build_snapshot(&raw_data);

         /* Save every processed sample locally. */
        // csv_logger_write(&snapshot);

         char json[OFFLINE_BUFFER_PAYLOAD_MAX];

         /* An empty object means no hardware fields were available. */
         if (processing_to_json(&snapshot, json, sizeof(json)) && json[1] != '}') {
            puts(json);
            fflush(stdout); /* Show each sample promptly in the remote console. */

            if (!mqtt_client_publish(json))
               fprintf(stderr, "Could not queue telemetry.\n");
         }

         bool up = mqtt_client_connected();
         if (up && !link_up)
            fprintf(stderr, "MQTT link up; buffered frames are sent oldest first.\n");
         else if (!up && link_up)
            fprintf(stderr, "MQTT link down, buffering up to %d frames.\n",
                    OFFLINE_BUFFER_CAPACITY);
         link_up = up;
      }

      sleep_ms(SAMPLE_INTERVAL_MS);
   }

   /* 5. Clean up resources before exiting. */
   printf("\nStopping telemetry system...\n");

   mqtt_client_cleanup();
  // csv_logger_close();
   sensors_cleanup();

   printf("Telemetry system stopped.\n");
   return 0;
}
