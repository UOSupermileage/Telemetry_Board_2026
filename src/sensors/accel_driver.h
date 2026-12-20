/** @file accel_driver.h
 *  @brief MSA311 accelerometer on I2C through the "ACCELEROMETER-SESNSOR" MCP2221A.
 *  @details Low-level API, used by the telemetry driver in accel_driver.c and
 *           by tools/accel_test.c. The product name keeps the chip's spelling.
 */
#ifndef ACCEL_DRIVER_H
#define ACCEL_DRIVER_H

#include <hidapi/hidapi.h>
#include <stdint.h>

#define ACCEL_DEFAULT_PRODUCT "ACCELEROMETER-SESNSOR"   /* spelling as on the chip */
#define ACCEL_DEFAULT_ADDR    0x62                      /* MSA311 */

typedef struct {
    hid_device *dev;
    uint8_t addr;
} accel_t;

typedef struct {
    int16_t raw[3];                     /* 14-bit signed, right-aligned */
    double  g[3];                       /* x, y, z in g (range +/-2 g) */
} accel_reading_t;

/** @brief Opens the chip, checks the part ID and configures +/-2 g, 14-bit. 0 = ok. */
int  accel_open(accel_t *a, const char *product, uint8_t addr, int verbose);

/** @brief Reads one X/Y/Z sample. 0 = ok. */
int  accel_read(accel_t *a, accel_reading_t *out);

/** @brief Closes the chip. Safe on a zeroed accel_t. */
void accel_close(accel_t *a);

#endif
