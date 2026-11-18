
#include <stdio.h>
#include <stdbool.h>
#include <signal.h>
#include <time.h>

#include "../include/sensors/sensor_manager.h"
#include "../include/comms/mqtt_client.h"

/* Configuration */
#define CAR_ID "car1"

/* Allows the program to stop cleanly with Ctrl+C. */
static volatile sig_atomic_t running = 1;

static void handle_signal(int signal_number)
{
   (void)signal_number;
   running = 0;
}

/* Wait while the application is running. */
static void wait_ms(long milliseconds)
{
   struct timespec delay;

   delay.tv_sec = milliseconds / 1000;
   delay.tv_nsec = (milliseconds % 1000) * 1000000L;

   while (nanosleep(&delay, &delay) == -1 && running) {
      /* Resume waiting if interrupted. */
   }
}

int main(void)
{
   signal(SIGINT, handle_signal);

   printf("Starting Supermileage telemetry system...\n");

   /* 1. Initialize MQTT. */
   if (!mqtt_client_init(CAR_ID)) {
      fprintf(stderr, "Failed to initialize MQTT client.\n");
      return 1;
   }

   /* 2. Initialize all sensors. */
   if (!sensors_init()) {
      fprintf(stderr, "Failed to initialize sensors.\n");
      mqtt_client_cleanup();
      sensors_cleanup();
      return 1;
   }

   /* 3. Start independent sensor tasks. */
   if (!sensors_start()) {
      fprintf(stderr, "Failed to start sensor tasks.\n");
      sensors_cleanup();
      mqtt_client_cleanup();
      return 1;
   }

   printf("Telemetry system running. Press Ctrl+C to stop.\n");

   /* 4. Keep the application alive. */
   while (running) {
      wait_ms(100);
   }

   /* 5. Clean up resources. */
   printf("\nStopping telemetry system...\n");

   sensors_cleanup();
   mqtt_client_cleanup();

   printf("Telemetry system stopped.\n");

   return 0;
}
