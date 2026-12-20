/*
 * hall_test - print the Hall wheel-speed readings without MQTT.
 *
 *   ./build/hall_test [-p product] [-v vref] [-w wheel_cm] [-m pulses_per_rev]
 *                     [-i seconds] [-n count]
 *
 * Prints e.g. {"counts":0,"volts":0.000,"hz":20.00,"kmh":33.92,"dist":46.7,"edges":99,"sps":613}
 * Check that "sps" (ADC samples per second) is well above 4 x "hz". Turn the
 * wheel by hand: "edges" should rise by 4 per revolution.
 */
#include "hall_driver.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    const char *product = HALL_DEFAULT_PRODUCT;
    double vref = HALL_DEFAULT_VREF, wheel_cm = HALL_WHEEL_CM, interval = 0.5;
    int ppr = HALL_PULSES_PER_REV, count = 0, opt;      /* 0 = run forever */

    while ((opt = getopt(argc, argv, "p:v:w:m:i:n:h")) != -1) {
        switch (opt) {
        case 'p': product = optarg; break;
        case 'v': vref = atof(optarg); break;
        case 'w': wheel_cm = atof(optarg); break;
        case 'm': ppr = atoi(optarg); break;
        case 'i': interval = atof(optarg); break;
        case 'n': count = atoi(optarg); break;
        default:
            fprintf(stderr, "usage: %s [-p product] [-v vref] [-w wheel_cm] "
                            "[-m pulses_per_rev] [-i sec] [-n count]\n", argv[0]);
            return 2;
        }
    }

    if (hid_init())
        return 1;
    hall_t h;
    if (hall_open(&h, product, vref, 1)) {
        hid_exit();
        return 1;
    }
    hall_set_wheel(&h, wheel_cm, ppr);
    if (hall_start(&h)) {
        hall_close(&h);
        hid_exit();
        return 1;
    }

    for (int i = 0; count == 0 || i < count; i++) {
        usleep((useconds_t)(interval * 1e6));
        hall_reading_t r;
        if (hall_read(&h, &r) == 0) {
            printf("{\"counts\":%u,\"volts\":%.3f,\"hz\":%.2f,\"kmh\":%.2f,"
                   "\"dist\":%.1f,\"edges\":%llu,\"sps\":%.0f}\n",
                   r.counts, r.volts, r.hz, r.kmh, r.dist_m, r.edges, r.sps);
            if (r.hz > r.sps / 4.0)
                fprintf(stderr, "hall: pulse rate %.0f Hz is too high for %.0f samples/s, "
                                "speed will read low\n", r.hz, r.sps);
        } else {
            fprintf(stderr, "hall: no ADC data\n");
        }
        fflush(stdout);
    }

    hall_close(&h);
    hid_exit();
    return 0;
}
