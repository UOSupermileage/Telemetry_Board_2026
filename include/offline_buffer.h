/** @file offline_buffer.h
 *  @brief Keeps outbound MQTT frames until the broker acknowledges them.
 *  @details Telemetry V2 rule 5: if the link drops, frames keep their own
 *           timestamps and are sent on reconnect, oldest first. When the
 *           buffer is full the oldest frame is dropped. Not thread-safe; the
 *           MQTT client serializes access with its own lock.
 */
#ifndef OFFLINE_BUFFER_H
#define OFFLINE_BUFFER_H

#include <stdbool.h>
#include <stddef.h>

#define OFFLINE_BUFFER_CAPACITY 300     /* five minutes at 1 Hz */
#define OFFLINE_BUFFER_PAYLOAD_MAX 1024

typedef enum {
    FRAME_QUEUED,                       /* waiting to be handed to the library */
    FRAME_SENT,                         /* handed over, waiting for PUBACK */
    FRAME_ACKED
} FrameState;

typedef struct {
    char payload[OFFLINE_BUFFER_PAYLOAD_MAX];
    int length;
    FrameState state;
    int message_id;
} BufferedFrame;

typedef struct {
    BufferedFrame frames[OFFLINE_BUFFER_CAPACITY];   /* ring, oldest at head */
    int head;
    int count;
    unsigned long dropped;              /* frames lost to a full buffer */
} OfflineBuffer;

/** @brief Empties the buffer. */
void offline_buffer_init(OfflineBuffer *buffer);

/**
 * @brief Appends a frame, dropping the oldest when full.
 * @return False when the payload is too long to store.
 */
bool offline_buffer_push(OfflineBuffer *buffer, const char *payload);

/** @brief Number of frames held, including acknowledged ones not yet removed. */
int offline_buffer_count(const OfflineBuffer *buffer);

/** @brief Frame k, with 0 the oldest. */
BufferedFrame *offline_buffer_at(OfflineBuffer *buffer, int k);

/** @brief Marks the frame with this message id acknowledged and removes acknowledged frames from the head. */
void offline_buffer_ack(OfflineBuffer *buffer, int message_id);

/** @brief Returns sent but unacknowledged frames to the queue, after a reconnect. */
void offline_buffer_requeue_sent(OfflineBuffer *buffer);

/** @brief Frames not yet acknowledged. */
int offline_buffer_pending(const OfflineBuffer *buffer);

#endif
