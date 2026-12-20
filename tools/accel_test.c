/*
 * accel_test - print MSA311 accelerometer readings without MQTT.
 *
 *   ./build/accel_test [-p product] [-a 0x62] [-i seconds] [-n count]
 *
 * Prints e.g. {"x":0.0120,"y":-0.0034,"z":0.9980,"unit":"g"}
 * Lying flat, z should read about 1 g.
 */
#include "accel_driver.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    const char *product = ACCEL_DEFAULT_PRODUCT;
    uint8_t addr = ACCEL_DEFAULT_ADDR;
    double interval = 0.5;
    int count = 0, opt;

    while ((opt = getopt(argc, argv, "p:a:i:n:h")) != -1) {
        switch (opt) {
        case 'p': product = optarg; break;
        case 'a': addr = (uint8_t)strtoul(optarg, NULL, 0); break;
        case 'i': interval = atof(optarg); break;
        case 'n': count = atoi(optarg); break;
        default:
            fprintf(stderr, "usage: %s [-p product] [-a addr] [-i sec] [-n count]\n",
                    argv[0]);
            return 2;
        }
    }

    if (hid_init())
        return 1;
    accel_t a = {0};
    if (accel_open(&a, product, addr, 1)) {
        hid_exit();
        return 1;
    }

    for (int i = 0; count == 0 || i < count; i++) {
        accel_reading_t r;
        if (accel_read(&a, &r) == 0)
            printf("{\"x\":%.4f,\"y\":%.4f,\"z\":%.4f,\"unit\":\"g\"}\n",
                   r.g[0], r.g[1], r.g[2]);
        else
            fprintf(stderr, "accel: read failed\n");
        fflush(stdout);
        usleep((useconds_t)(interval * 1e6));
    }

    accel_close(&a);
    hid_exit();
    return 0;
}
