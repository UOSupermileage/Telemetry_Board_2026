/** @file accel_driver.c
 *  @brief MSA311 accelerometer (I2C address 0x62) through an MCP2221A.
 *  @details Register map, to be checked against the MSA311 datasheet:
 *           0x01 PART_ID (expect 0x13), 0x02..0x07 X/Y/Z (LSB then MSB,
 *           14-bit, left-justified), 0x0F RESOLUTION_RANGE, 0x11 POWER_MODE.
 */
#include "accel_driver.h"
#include "mcp2221.h"
#include "sensor_drivers.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define REG_PART_ID    0x01
#define REG_ACC_X_LSB  0x02
#define REG_RES_RANGE  0x0F
#define REG_POWER_MODE 0x11

#define COUNTS_PER_G   4096.0           /* 14-bit, +/-2 g */

int accel_open(accel_t *a, const char *product, uint8_t addr, int verbose)
{
    a->addr = addr;
    a->dev = mcp_open_by_product(product, verbose);
    if (!a->dev)
        return -1;

    uint8_t id;
    if (mcp_i2c_set_speed(a->dev, 100000) ||
        mcp_i2c_read_reg(a->dev, addr, REG_PART_ID, &id, 1)) {
        if (verbose)
            fprintf(stderr, "accel: no answer from I2C address 0x%02X\n", addr);
        goto fail;
    }
    if (id != 0x13)
        fprintf(stderr, "accel: warning, PART_ID is 0x%02X (MSA311 should be 0x13)\n", id);

    if (mcp_i2c_write_reg(a->dev, addr, REG_RES_RANGE, 0x00) ||   /* 14-bit, +/-2 g */
        mcp_i2c_write_reg(a->dev, addr, REG_POWER_MODE, 0x00)) {  /* normal mode */
        if (verbose)
            fprintf(stderr, "accel: configuration write failed\n");
        goto fail;
    }
    return 0;
fail:
    hid_close(a->dev);
    a->dev = NULL;
    return -1;
}

int accel_read(accel_t *a, accel_reading_t *out)
{
    uint8_t b[6];
    if (!a->dev || mcp_i2c_read_reg(a->dev, a->addr, REG_ACC_X_LSB, b, 6))
        return -1;
    for (int i = 0; i < 3; i++) {
        int16_t v = (int16_t)((b[2 * i + 1] << 8) | b[2 * i]);
        out->raw[i] = v >> 2;           /* data is left-justified in 16 bits */
        out->g[i]   = out->raw[i] / COUNTS_PER_G;
    }
    return 0;
}

void accel_close(accel_t *a)
{
    if (a->dev)
        hid_close(a->dev);
    a->dev = NULL;
}

/* ------------------------------------------------------------------
 * Telemetry driver: keeps the chip open and reopens it after repeated
 * read failures or when it was missing at start-up.
 * ------------------------------------------------------------------ */

enum {
    ACCEL_RETRY_MS = 5000,      /* reopen attempt interval */
    ACCEL_MAX_FAILURES = 10     /* consecutive failed reads before reopening */
};

static struct {
    accel_t dev;
    bool open;
    bool ever_reported;
    int failures;
    int64_t next_retry_ms;
} accel;

static int64_t mono_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void accel_driver_read(SensorData *sample)
{
    int64_t now_ms = mono_ms();

    if (!accel.open && now_ms >= accel.next_retry_ms) {
        bool verbose = !accel.ever_reported;
        accel.ever_reported = true;
        if (accel_open(&accel.dev, ACCEL_DEFAULT_PRODUCT, ACCEL_DEFAULT_ADDR, verbose) == 0) {
            accel.open = true;
            accel.failures = 0;
            fprintf(stderr, "accel: sensor connected\n");
        } else {
            if (verbose)
                fprintf(stderr, "accel: sensor unavailable, retrying every %d s\n",
                        ACCEL_RETRY_MS / 1000);
            accel.next_retry_ms = now_ms + ACCEL_RETRY_MS;
        }
    }
    if (!accel.open)
        return;

    accel_reading_t r;
    if (accel_read(&accel.dev, &r) != 0) {
        if (++accel.failures >= ACCEL_MAX_FAILURES) {
            fprintf(stderr, "accel: %d reads failed in a row, reopening\n", accel.failures);
            accel_close(&accel.dev);
            accel.open = false;
            accel.next_retry_ms = now_ms + ACCEL_RETRY_MS;
        }
        return;
    }
    accel.failures = 0;

    sample->acceleration_x_g = (SensorReading){r.g[0], true};
    sample->acceleration_y_g = (SensorReading){r.g[1], true};
    sample->acceleration_z_g = (SensorReading){r.g[2], true};
}

void accel_driver_cleanup(void)
{
    accel_close(&accel.dev);
    memset(&accel, 0, sizeof accel);
}
