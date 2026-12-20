/*
 * Checks the interval mean and the MQTT offline buffer.
 * No hardware or broker needed:  ctest --test-dir build
 */
#include "offline_buffer.h"
#include "processing.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void check(bool ok, const char *name)
{
    printf("%s  %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok)
        failures++;
}

static OfflineBuffer buffer;    /* large: keep it off the stack */

int main(void)
{
    /* Interval mean */
    IntervalMean mean = {0};
    interval_mean_add(&mean, (SensorReading){1.0, true});
    interval_mean_add(&mean, (SensorReading){99.0, false});
    interval_mean_add(&mean, (SensorReading){2.0, true});
    SensorReading m = interval_mean_take(&mean);
    check(m.valid && fabs(m.value - 1.5) < 1e-12, "mean ignores invalid readings");
    check(!interval_mean_take(&mean).valid, "mean is invalid after reset with no readings");

    /* Offline buffer: order, acknowledgement, requeue */
    char payload[32];
    offline_buffer_init(&buffer);
    check(offline_buffer_push(&buffer, "a") && offline_buffer_push(&buffer, "b"),
          "frames are stored");
    offline_buffer_at(&buffer, 0)->state = FRAME_SENT;
    offline_buffer_at(&buffer, 0)->message_id = 7;
    offline_buffer_at(&buffer, 1)->state = FRAME_SENT;
    offline_buffer_at(&buffer, 1)->message_id = 8;

    offline_buffer_ack(&buffer, 8);
    check(offline_buffer_count(&buffer) == 2 && offline_buffer_pending(&buffer) == 1,
          "an out-of-order ack waits for the older frame");

    offline_buffer_requeue_sent(&buffer);
    check(offline_buffer_at(&buffer, 0)->state == FRAME_QUEUED,
          "unacknowledged frames are requeued after a reconnect");

    offline_buffer_at(&buffer, 0)->state = FRAME_SENT;
    offline_buffer_ack(&buffer, 7);
    check(offline_buffer_count(&buffer) == 0, "acknowledged frames leave the buffer");

    /* Offline buffer: overflow drops the oldest */
    offline_buffer_init(&buffer);
    for (int k = 0; k < OFFLINE_BUFFER_CAPACITY + 5; k++) {
        snprintf(payload, sizeof payload, "{\"ts\":%d}", k);
        offline_buffer_push(&buffer, payload);
    }
    check(offline_buffer_count(&buffer) == OFFLINE_BUFFER_CAPACITY && buffer.dropped == 5,
          "a full buffer keeps its capacity and counts drops");
    check(strcmp(offline_buffer_at(&buffer, 0)->payload, "{\"ts\":5}") == 0,
          "a full buffer drops the oldest frame");

    /* Offline buffer: oversize payload */
    static char big[OFFLINE_BUFFER_PAYLOAD_MAX + 1];
    memset(big, 'x', OFFLINE_BUFFER_PAYLOAD_MAX);
    big[OFFLINE_BUFFER_PAYLOAD_MAX] = '\0';
    check(!offline_buffer_push(&buffer, big), "an oversize payload is rejected");

    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
