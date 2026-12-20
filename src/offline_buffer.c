/*
  Queues outbound messages for later delivery if connectivity fails.
*/
#include "offline_buffer.h"

#include <string.h>

static BufferedFrame *frame_at(OfflineBuffer *buffer, int k)
{
    return &buffer->frames[(buffer->head + k) % OFFLINE_BUFFER_CAPACITY];
}

static const BufferedFrame *frame_at_const(const OfflineBuffer *buffer, int k)
{
    return &buffer->frames[(buffer->head + k) % OFFLINE_BUFFER_CAPACITY];
}

void offline_buffer_init(OfflineBuffer *buffer)
{
    buffer->head = 0;
    buffer->count = 0;
    buffer->dropped = 0;
}

bool offline_buffer_push(OfflineBuffer *buffer, const char *payload)
{
    size_t length = strlen(payload);

    if (length >= OFFLINE_BUFFER_PAYLOAD_MAX)
        return false;

    if (buffer->count == OFFLINE_BUFFER_CAPACITY) {
        /* Full: drop the oldest frame. */
        buffer->head = (buffer->head + 1) % OFFLINE_BUFFER_CAPACITY;
        buffer->count--;
        buffer->dropped++;
    }

    BufferedFrame *frame = frame_at(buffer, buffer->count);
    memcpy(frame->payload, payload, length + 1);
    frame->length = (int)length;
    frame->state = FRAME_QUEUED;
    frame->message_id = 0;
    buffer->count++;

    return true;
}

int offline_buffer_count(const OfflineBuffer *buffer)
{
    return buffer->count;
}

BufferedFrame *offline_buffer_at(OfflineBuffer *buffer, int k)
{
    return frame_at(buffer, k);
}

void offline_buffer_ack(OfflineBuffer *buffer, int message_id)
{
    for (int k = 0; k < buffer->count; k++) {
        BufferedFrame *frame = frame_at(buffer, k);
        if (frame->state == FRAME_SENT && frame->message_id == message_id) {
            frame->state = FRAME_ACKED;
            break;
        }
    }

    while (buffer->count > 0 && frame_at(buffer, 0)->state == FRAME_ACKED) {
        buffer->head = (buffer->head + 1) % OFFLINE_BUFFER_CAPACITY;
        buffer->count--;
    }
}

void offline_buffer_requeue_sent(OfflineBuffer *buffer)
{
    for (int k = 0; k < buffer->count; k++) {
        BufferedFrame *frame = frame_at(buffer, k);
        if (frame->state == FRAME_SENT)
            frame->state = FRAME_QUEUED;
    }
}

int offline_buffer_pending(const OfflineBuffer *buffer)
{
    int pending = 0;

    for (int k = 0; k < buffer->count; k++) {
        if (frame_at_const(buffer, k)->state != FRAME_ACKED)
            pending++;
    }

    return pending;
}
