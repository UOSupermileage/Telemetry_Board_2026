/** @file hall_driver.h
 *  @brief Wheel speed from the Hall-effect pulse train.
 *  @details The Hall signal (0-5 V pulses) is on GP3 / ADC3 of the
 *           "HALL-SENSOR" MCP2221A. The chip has no pulse counter on GP3, so a
 *           background thread reads the ADC as fast as USB allows (about
 *           300-600 samples/s) and timestamps each rising edge.
 *
 *           rev/s = pulse frequency / pulses per revolution (4)
 *           speed = rev/s * wheel circumference (1.885 m), in km/h
 *           dist  = pulses counted / pulses per revolution * circumference
 *
 *           This header is the low-level API, used by the telemetry driver in
 *           hall_driver.c and by tools/hall_test.c.
 */
#ifndef HALL_DRIVER_H
#define HALL_DRIVER_H

#include <hidapi/hidapi.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#define HALL_DEFAULT_PRODUCT "HALL-SENSOR"
#define HALL_DEFAULT_VREF    5.0        /* ADC reference = Vdd (USB, about 5 V) */
#define HALL_PULSES_PER_REV  4
#define HALL_WHEEL_CM        188.5      /* wheel circumference */

#define HALL_EDGE_RING 128              /* edge timestamps kept */

typedef struct {
    hid_device *dev;
    double   vref;
    double   circ_m;                    /* wheel circumference, m */
    int      ppr;                       /* pulses per revolution */
    uint16_t lo, hi;                    /* Schmitt thresholds, ADC counts */

    int      inited, running;
    volatile int stop;
    pthread_t thread;
    pthread_mutex_t lock;

    /* Written by the sampling thread, read under lock. */
    uint16_t counts;
    int      seen, high;
    int64_t  start_ns, last_ok_ns;
    unsigned long long samples, edges;
    int64_t  ring[HALL_EDGE_RING];
    int      ring_head, ring_n;
} hall_t;

typedef struct {
    uint16_t counts;                    /* latest ADC sample, 0..1023 */
    double   volts;
    double   hz;                        /* pulse frequency */
    double   kmh;                       /* wheel speed */
    double   dist_m;                    /* distance since hall_start */
    unsigned long long edges;           /* pulses counted since hall_start */
    double   sps;                       /* ADC samples per second achieved */
} hall_reading_t;

/** @brief Opens the chip and configures the ADC. Does not start sampling. 0 = ok. */
int  hall_open(hall_t *h, const char *product, double vref, int verbose);

/** @brief Sets wheel circumference (cm) and pulses per revolution. Call before hall_start. */
void hall_set_wheel(hall_t *h, double circumference_cm, int pulses_per_rev);

/** @brief Starts the sampling thread. 0 = ok. */
int  hall_start(hall_t *h);

/**
 * @brief Takes a snapshot of the speed right now.
 * @return 0 = ok; -1 = no recent ADC data (not started, or the chip stopped
 *         answering for more than 1 s).
 */
int  hall_read(hall_t *h, hall_reading_t *out);

/** @brief Stops the thread and closes the chip. Safe on a zeroed hall_t. */
void hall_close(hall_t *h);

#endif
