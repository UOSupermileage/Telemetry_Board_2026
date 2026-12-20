/*
  Connects to Mosquitto and publishes the payload.

  Every frame stays in the offline buffer until the broker acknowledges it
  (PUBACK). After a reconnect, frames that were sent but not acknowledged
  are sent again, so QoS 1 can deliver a frame twice; the server can filter
  on ts.
*/


#include "mqtt_client.h"
#include "offline_buffer.h"

#include <ctype.h>
#include <mosquitto.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define MQTT_KEEPALIVE 30
#define MQTT_QOS 1
#define MQTT_CLOSE_WAIT_MS 3000
#define MQTT_CONNECT_RETRY_MS 5000

static struct mosquitto *client = NULL;
static char topic[128];
static char client_id[128];
static char broker_host[256];
static int broker_port;
static bool loop_started;
static bool reported_unreachable;
static int64_t next_connect_ms;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static OfflineBuffer buffer;
static bool connected;

/* Hands every queued frame to the library, oldest first. Caller holds the lock. */
static void flush_locked(void)
{
    if (!connected)
        return;

    for (int k = 0; k < offline_buffer_count(&buffer); k++) {
        BufferedFrame *frame = offline_buffer_at(&buffer, k);
        if (frame->state != FRAME_QUEUED)
            continue;

        int message_id = 0;
        int rc = mosquitto_publish(client, &message_id, topic, frame->length,
                                   frame->payload, MQTT_QOS,
                                   true /* Retain latest message */);
        if (rc != MOSQ_ERR_SUCCESS)
            break;

        frame->state = FRAME_SENT;
        frame->message_id = message_id;
    }
}

static void on_connect(struct mosquitto *mosq, void *obj, int rc)
{
    (void)mosq;
    (void)obj;

    if (rc != 0) {
        fprintf(stderr, "MQTT broker refused the connection: %s\n",
                mosquitto_connack_string(rc));
        return;
    }

    pthread_mutex_lock(&lock);
    connected = true;
    offline_buffer_requeue_sent(&buffer);
    flush_locked();
    pthread_mutex_unlock(&lock);
}

static void on_disconnect(struct mosquitto *mosq, void *obj, int rc)
{
    (void)mosq;
    (void)obj;
    (void)rc;

    pthread_mutex_lock(&lock);
    connected = false;
    pthread_mutex_unlock(&lock);
}

static void on_publish(struct mosquitto *mosq, void *obj, int message_id)
{
    (void)mosq;
    (void)obj;

    pthread_mutex_lock(&lock);
    offline_buffer_ack(&buffer, message_id);
    pthread_mutex_unlock(&lock);
}

static int64_t monotonic_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000L;
}

/*
 * Makes the first connection, retrying every MQTT_CONNECT_RETRY_MS.
 *
 * libmosquitto's network thread reconnects only after a connection has
 * existed, so a broker that is down at start-up would never be reached.
 * The thread is therefore started once the first connect succeeds; from
 * then on it handles every reconnection by itself.
 * Returns false only for an error that retrying cannot fix.
 */
static bool start_if_due(void)
{
    if (loop_started)
        return true;

    int64_t now = monotonic_ms();
    if (now < next_connect_ms)
        return true;

    int rc = mosquitto_connect_async(client, broker_host, broker_port, MQTT_KEEPALIVE);

    if (rc == MOSQ_ERR_ERRNO || rc == MOSQ_ERR_EAI) {
        if (!reported_unreachable) {
            fprintf(stderr, "MQTT broker %s:%d not reachable yet. Frames are "
                            "buffered and the connection is retried every %d s.\n",
                    broker_host, broker_port, MQTT_CONNECT_RETRY_MS / 1000);
            reported_unreachable = true;
        }
        next_connect_ms = now + MQTT_CONNECT_RETRY_MS;
        return true;
    }

    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "MQTT connection setup failed: %s\n",
                mosquitto_strerror(rc));
        return false;
    }

    /* Start the network loop; it also handles later reconnection. */
    rc = mosquitto_loop_start(client);

    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "MQTT loop failed: %s\n",
                mosquitto_strerror(rc));
        return false;
    }

    loop_started = true;
    return true;
}

bool mqtt_client_init(const char *host, int port, const char *car_id)
{
    if (host == NULL || host[0] == '\0' || car_id == NULL || car_id[0] == '\0')
        return false;

    if (strlen(car_id) > 100)
        return false;

    /* The topic is lowercase; keep the car id to characters safe in a topic. */
    char id[101];
    size_t n = 0;
    for (; car_id[n] != '\0'; n++) {
        unsigned char c = (unsigned char)car_id[n];
        if (!isalnum(c) && c != '-' && c != '_') {
            fprintf(stderr, "Bad car id '%s' (letters, digits, - and _ only).\n", car_id);
            return false;
        }
        id[n] = (char)tolower(c);
    }
    id[n] = '\0';

    snprintf(topic, sizeof(topic), "uosm/%s/tlm", id);
    snprintf(client_id, sizeof(client_id), "%s-telemetry", id);

    pthread_mutex_lock(&lock);
    offline_buffer_init(&buffer);
    connected = false;
    pthread_mutex_unlock(&lock);

    /* Initialize the Mosquitto library. */
    int rc = mosquitto_lib_init();

    if (rc != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "Mosquitto init failed: %s\n",
                mosquitto_strerror(rc));
        return false;
    }

    /* Create the MQTT client. */
    client = mosquitto_new(client_id, true, NULL);

    if (client == NULL) {
        fprintf(stderr, "Failed to create MQTT client.\n");
        mosquitto_lib_cleanup();
        return false;
    }

    mosquitto_connect_callback_set(client, on_connect);
    mosquitto_disconnect_callback_set(client, on_disconnect);
    mosquitto_publish_callback_set(client, on_publish);
    mosquitto_reconnect_delay_set(client, 1, 10, false);

    snprintf(broker_host, sizeof(broker_host), "%s", host);
    broker_port = port;
    loop_started = false;
    next_connect_ms = 0;

    printf("MQTT broker %s:%d, topic %s\n", host, port, topic);

    if (!start_if_due()) {
        mqtt_client_cleanup();
        return false;
    }

    return true;
}

bool mqtt_client_publish(const char *json)
{
    if (client == NULL || json == NULL)
        return false;

    /* Before the network thread runs, no callback can take the lock. */
    if (!start_if_due())
        fprintf(stderr, "MQTT connection cannot be started; frames stay buffered.\n");

    pthread_mutex_lock(&lock);
    unsigned long dropped_before = buffer.dropped;
    bool stored = offline_buffer_push(&buffer, json);
    unsigned long dropped = buffer.dropped;
    if (stored)
        flush_locked();
    pthread_mutex_unlock(&lock);

    if (!stored) {
        fprintf(stderr, "MQTT frame is too long to buffer.\n");
        return false;
    }

    if (dropped != dropped_before && dropped % 60 == 1) {
        fprintf(stderr, "MQTT buffer full (%d frames); dropping the oldest "
                        "(%lu dropped so far).\n",
                OFFLINE_BUFFER_CAPACITY, dropped);
    }

    return true;
}

bool mqtt_client_connected(void)
{
    pthread_mutex_lock(&lock);
    bool result = connected;
    pthread_mutex_unlock(&lock);
    return result;
}

int mqtt_client_pending(void)
{
    pthread_mutex_lock(&lock);
    int pending = offline_buffer_pending(&buffer);
    pthread_mutex_unlock(&lock);
    return pending;
}

void mqtt_client_cleanup(void)
{
    if (client == NULL)
        return;

    /* Give the broker a moment to acknowledge what is in flight. */
    struct timespec step = {0, 50 * 1000000L};
    for (int waited = 0;
         waited < MQTT_CLOSE_WAIT_MS && mqtt_client_connected() && mqtt_client_pending() > 0;
         waited += 50) {
        nanosleep(&step, NULL);
    }

    int left = mqtt_client_pending();
    if (left > 0)
        fprintf(stderr, "MQTT: %d frame(s) could not be delivered.\n", left);

    mosquitto_disconnect(client);

    /* Stop the background network loop. */
    if (loop_started)
        mosquitto_loop_stop(client, true);
    loop_started = false;
    reported_unreachable = false;

    mosquitto_destroy(client);
    client = NULL;

    mosquitto_lib_cleanup();
}
