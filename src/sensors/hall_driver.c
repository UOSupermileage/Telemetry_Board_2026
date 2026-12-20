/** @file hall_driver.c
 *  @brief Hall-effect wheel speed on GP3 (ADC3) of the "HALL-SENSOR" MCP2221A.
 *  @details Each ADC read is a USB round trip (about 2-3 ms), so a dedicated
 *           thread samples continuously and timestamps every rising edge.
 *           Edges use hysteresis (low below 30 %, high above 70 % of full
 *           scale) so noise on a slow edge is not counted twice.
 *
 *           Frequency is measured between the first and last edge seen in the
 *           last second, which stays accurate at low speed. When pulses are
 *           overdue the value decays, and it is 0 after 2.5 s with no pulse.
 *
 *           Limit: keep the pulse rate under about samples-per-second / 4.
 *           With 300 samples/s that is 75 Hz, about 100 km/h.
 */
#define _GNU_SOURCE
#include "hall_driver.h"
#include "mcp2221.h"
#include "sensor_drivers.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define WINDOW_NS     1000000000LL      /* frequency window: last 1 s */
#define STOP_NS       2500000000LL      /* no pulse for 2.5 s = stopped */
#define STALE_NS      1000000000LL      /* no ADC data for 1 s = failure */

static int64_t mono_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000000LL + t.tv_nsec;
}

static void ring_push(hall_t *h, int64_t t)
{
    if (h->ring_n < HALL_EDGE_RING) {
        h->ring[(h->ring_head + h->ring_n) % HALL_EDGE_RING] = t;
        h->ring_n++;
    } else {                            /* full: overwrite the oldest */
        h->ring[h->ring_head] = t;
        h->ring_head = (h->ring_head + 1) % HALL_EDGE_RING;
    }
}

static int64_t ring_at(const hall_t *h, int i)      /* 0 = oldest */
{
    return h->ring[(h->ring_head + i) % HALL_EDGE_RING];
}

static void *sampler(void *arg)
{
    hall_t *h = arg;
    unsigned long fails = 0;

    while (!h->stop) {
        uint16_t adc[3];
        if (mcp_adc_read(h->dev, adc)) {
            if (++fails % 100 == 1)
                fprintf(stderr, "hall: ADC read failed (%lu so far)\n", fails);
            usleep(10000);
            continue;
        }
        int64_t now = mono_ns();
        uint16_t c = adc[2];                    /* GP3 */

        pthread_mutex_lock(&h->lock);
        h->counts = c;
        h->last_ok_ns = now;
        h->samples++;
        if (!h->seen) {                         /* first sample: learn the level */
            h->seen = 1;
            h->high = c >= h->hi;
        } else if (!h->high && c >= h->hi) {    /* rising edge = one pulse */
            h->high = 1;
            h->edges++;
            ring_push(h, now);
        } else if (h->high && c <= h->lo) {
            h->high = 0;
        }
        pthread_mutex_unlock(&h->lock);
    }
    return NULL;
}

int hall_open(hall_t *h, const char *product, double vref, int verbose)
{
    memset(h, 0, sizeof *h);
    h->vref = vref;
    h->ppr = HALL_PULSES_PER_REV;
    h->circ_m = HALL_WHEEL_CM / 100.0;
    h->lo = (uint16_t)(1024 * 0.30);
    h->hi = (uint16_t)(1024 * 0.70);

    h->dev = mcp_open_by_product(product, verbose);
    if (!h->dev)
        return -1;
    if (mcp_adc_configure(h->dev)) {
        if (verbose)
            fprintf(stderr, "hall: ADC configure failed\n");
        hid_close(h->dev);
        h->dev = NULL;
        return -1;
    }
    pthread_mutex_init(&h->lock, NULL);
    h->inited = 1;
    return 0;
}

void hall_set_wheel(hall_t *h, double circumference_cm, int pulses_per_rev)
{
    if (circumference_cm > 0)
        h->circ_m = circumference_cm / 100.0;
    if (pulses_per_rev > 0)
        h->ppr = pulses_per_rev;
}

int hall_start(hall_t *h)
{
    if (!h->inited || h->running)
        return -1;
    h->stop = 0;
    h->start_ns = mono_ns();
    if (pthread_create(&h->thread, NULL, sampler, h)) {
        fprintf(stderr, "hall: could not start the sampling thread\n");
        return -1;
    }
    h->running = 1;
    return 0;
}

int hall_read(hall_t *h, hall_reading_t *out)
{
    if (!h->running)
        return -1;
    int64_t now = mono_ns();

    pthread_mutex_lock(&h->lock);
    if (!h->seen || now - h->last_ok_ns > STALE_NS) {
        pthread_mutex_unlock(&h->lock);
        return -1;
    }

    out->counts = h->counts;
    out->volts  = h->counts * h->vref / 1024.0;
    out->edges  = h->edges;
    out->dist_m = (double)h->edges / h->ppr * h->circ_m;
    double elapsed = (now - h->start_ns) / 1e9;
    out->sps = elapsed > 0 ? h->samples / elapsed : 0;

    double hz = 0;
    if (h->ring_n >= 1) {
        int64_t last = ring_at(h, h->ring_n - 1);
        int64_t since = now - last;

        int n_in = 0;
        int64_t first = 0;
        for (int i = 0; i < h->ring_n; i++) {
            int64_t t = ring_at(h, i);
            if (now - t <= WINDOW_NS) {
                if (n_in == 0)
                    first = t;
                n_in++;
            }
        }

        if (n_in >= 2 && last > first) {
            hz = (n_in - 1) / ((last - first) / 1e9);
        } else if (h->ring_n >= 2) {            /* too slow for 2 edges in the window */
            int64_t period = last - ring_at(h, h->ring_n - 2);
            if (period > 0)
                hz = 1e9 / period;
        }
        if (hz > 0 && since * hz > 1.5e9)       /* pulses are overdue: decay */
            hz = 1e9 / since;
        if (since > STOP_NS)
            hz = 0;
    }
    pthread_mutex_unlock(&h->lock);

    out->hz  = hz;
    out->kmh = hz / h->ppr * h->circ_m * 3.6;
    return 0;
}

void hall_close(hall_t *h)
{
    if (h->running) {
        h->stop = 1;
        pthread_join(h->thread, NULL);
        h->running = 0;
    }
    if (h->dev)
        hid_close(h->dev);
    h->dev = NULL;
    if (h->inited) {
        pthread_mutex_destroy(&h->lock);
        h->inited = 0;
    }
}

/* ------------------------------------------------------------------
 * Telemetry driver: keeps one hall_t open, reopens it if the chip is
 * missing or stops answering, and carries the distance across reopens.
 * ------------------------------------------------------------------ */

enum {
    HALL_RETRY_MS = 5000,       /* reopen attempt interval */
    HALL_GIVE_UP_MS = 5000      /* stale this long: close and reopen */
};

static struct {
    hall_t dev;
    bool open;
    bool ever_reported;         /* first failure is explained in full */
    bool warned_fast;
    int64_t next_retry_ms;
    int64_t stale_since_ms;
    double dist_offset_m;       /* distance from earlier sessions */
    double last_dist_m;
    uint64_t pulse_offset;
    uint64_t last_pulses;
} hall;

static void hall_session_close(int64_t now_ms)
{
    hall_close(&hall.dev);
    hall.open = false;
    hall.dist_offset_m += hall.last_dist_m;
    hall.pulse_offset += hall.last_pulses;
    hall.last_dist_m = 0;
    hall.last_pulses = 0;
    hall.stale_since_ms = 0;
    hall.next_retry_ms = now_ms + HALL_RETRY_MS;
}

static void hall_session_open_if_due(int64_t now_ms)
{
    if (hall.open || now_ms < hall.next_retry_ms)
        return;

    bool verbose = !hall.ever_reported;
    hall.ever_reported = true;
    if (hall_open(&hall.dev, HALL_DEFAULT_PRODUCT, HALL_DEFAULT_VREF, verbose) == 0) {
        hall_set_wheel(&hall.dev, HALL_WHEEL_CM, HALL_PULSES_PER_REV);
        if (hall_start(&hall.dev) == 0) {
            hall.open = true;
            fprintf(stderr, "hall: sensor connected\n");
            return;
        }
        hall_close(&hall.dev);
    }
    if (verbose)
        fprintf(stderr, "hall: sensor unavailable, retrying every %d s\n",
                HALL_RETRY_MS / 1000);
    hall.next_retry_ms = now_ms + HALL_RETRY_MS;
}

void hall_driver_read(SensorData *sample)
{
    int64_t now_ms = mono_ns() / 1000000;
    hall_session_open_if_due(now_ms);
    if (!hall.open)
        return;

    hall_reading_t r;
    if (hall_read(&hall.dev, &r) != 0) {
        if (hall.stale_since_ms == 0) {
            hall.stale_since_ms = now_ms;
            fprintf(stderr, "hall: no ADC data, spd and dist left out\n");
        } else if (now_ms - hall.stale_since_ms >= HALL_GIVE_UP_MS) {
            fprintf(stderr, "hall: sensor lost, reopening\n");
            hall_session_close(now_ms);
        }
        return;
    }
    if (hall.stale_since_ms != 0) {
        fprintf(stderr, "hall: ADC data is back\n");
        hall.stale_since_ms = 0;
    }
    if (r.hz > r.sps / 4.0 && !hall.warned_fast) {
        fprintf(stderr, "hall: pulse rate %.0f Hz is too high for %.0f ADC "
                        "samples/s, speed will read low\n", r.hz, r.sps);
        hall.warned_fast = true;
    }

    hall.last_dist_m = r.dist_m;
    hall.last_pulses = r.edges;

    sample->hall_speed_kmh = (SensorReading){r.kmh, true};
    sample->hall_distance_m = (SensorReading){hall.dist_offset_m + r.dist_m, true};
    sample->hall_pulse_count = hall.pulse_offset + r.edges;
    sample->hall_pulse_count_valid = true;
}

void hall_driver_cleanup(void)
{
    if (hall.open)
        hall_close(&hall.dev);
    memset(&hall, 0, sizeof hall);
}
