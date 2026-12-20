/*
 * Connect to the Mosquitto broker and publish JSON.
 *
 * Topic uosm/<car_id>/tlm (lowercase), QoS 1, retained, client id
 * "<car_id>-telemetry". The connection runs in libmosquitto's own thread and
 * reconnects by itself; frames wait in the offline buffer until the broker
 * acknowledges them, so a broker that is down or a dropped link loses
 * nothing (up to OFFLINE_BUFFER_CAPACITY frames).
 */


#ifndef MQTT_CLIENT_H
#define MQTT_CLIENT_H

#include <stdbool.h>

/* Starts connecting in the background. False only for bad settings or a library error. */
bool mqtt_client_init(const char *host, int port, const char *car_id);

/* Queues one frame and sends whatever the connection allows. */
bool mqtt_client_publish(const char *json);

bool mqtt_client_connected(void);

/* Frames the broker has not acknowledged yet. */
int mqtt_client_pending(void);

/* Waits up to three seconds for pending frames, then disconnects. */
void mqtt_client_cleanup(void);

#endif
