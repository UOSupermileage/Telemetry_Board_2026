/** @file mcp2221.c
 *  @brief MCP2221A transport: device lookup, ADC and I2C master commands.
 */
#include "mcp2221.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wchar.h>

#define VID 0x04D8
#define PID 0x00DD

int mcp_xfer(hid_device *d, const uint8_t *cmd, size_t n, uint8_t *resp)
{
    uint8_t pkt[65] = {0};              /* pkt[0] = report ID 0 */
    if (n > 64)
        return -1;
    memcpy(pkt + 1, cmd, n);
    if (hid_write(d, pkt, sizeof pkt) < 0)
        return -1;
    return hid_read_timeout(d, resp, 64, 1000) == 64 ? 0 : -1;
}

hid_device *mcp_open_by_product(const char *product, bool verbose)
{
    wchar_t want[64];
    if (mbstowcs(want, product, 63) == (size_t)-1) {
        fprintf(stderr, "bad product name '%s'\n", product);
        return NULL;
    }

    struct hid_device_info *devs = hid_enumerate(VID, PID);
    struct hid_device_info *match = NULL;
    int matches = 0;

    for (struct hid_device_info *p = devs; p; p = p->next) {
        if (p->product_string && wcscmp(p->product_string, want) == 0) {
            if (!match)
                match = p;
            matches++;
        }
    }

    hid_device *d = NULL;

    if (matches == 1) {
        d = hid_open_path(match->path);
        if (!d && verbose) {
            const wchar_t *e = hid_error(NULL);
            fprintf(stderr, "product '%s' is at %s but could not be opened: %ls\n"
                            "(permission? check udev rules, or test with sudo)\n",
                    product, match->path, e ? e : L"unknown error");
        }
    } else if (verbose) {
        if (matches > 1)
            fprintf(stderr, "%d chips report the product name '%s'; it must be "
                            "unique. Chips hidapi can see:\n", matches, product);
        else
            fprintf(stderr, "no MCP2221A reports the product name '%s'. "
                            "Chips hidapi can see:\n", product);
        int n = 0;
        for (struct hid_device_info *p = devs; p; p = p->next, n++)
            fprintf(stderr, "  %s  product=%ls\n", p->path,
                    p->product_string ? p->product_string : L"(none)");
        if (n == 0)
            fprintf(stderr, "  (none)\n");
    }

    hid_free_enumeration(devs);
    return d;
}

/* ---------- ADC ---------- */

int mcp_adc_configure(hid_device *d)
{
    uint8_t cmd[64] = {0}, r[64];
    cmd[0] = 0x60;                      /* Set SRAM Settings */
    cmd[5] = 0x80;                      /* load ADC reference: 0 = Vdd */
    cmd[7] = 0x80;                      /* load GPIO configuration */
    cmd[8]  = 0x00;                     /* GP0: GPIO */
    cmd[9]  = 0x02;                     /* GP1: ADC1 */
    cmd[10] = 0x02;                     /* GP2: ADC2 */
    cmd[11] = 0x02;                     /* GP3: ADC3 */
    if (mcp_xfer(d, cmd, sizeof cmd, r) || r[1] != 0)
        return -1;
    return 0;
}

int mcp_adc_read(hid_device *d, uint16_t adc[3])
{
    uint8_t cmd[64] = {0}, r[64];
    cmd[0] = 0x10;                      /* Status/Set Parameters (no change) */
    if (mcp_xfer(d, cmd, sizeof cmd, r) || r[1] != 0)
        return -1;
    for (int i = 0; i < 3; i++)
        adc[i] = r[50 + 2 * i] | (r[51 + 2 * i] << 8);
    return 0;
}

/* ---------- I2C ---------- */

int mcp_i2c_set_speed(hid_device *d, unsigned hz)
{
    uint8_t cmd[64] = {0}, r[64];
    cmd[0] = 0x10;
    cmd[3] = 0x20;                      /* set I2C speed */
    cmd[4] = 12000000 / hz - 3;         /* 100 kHz -> 117, 400 kHz -> 27 */
    return mcp_xfer(d, cmd, sizeof cmd, r);
}

static int i2c_wait_idle(hid_device *d)
{
    uint8_t cmd[64] = {0}, r[64];
    cmd[0] = 0x10;
    for (int i = 0; i < 50; i++) {
        if (mcp_xfer(d, cmd, sizeof cmd, r) == 0 && r[8] == 0)
            return 0;
        usleep(2000);
    }
    return -1;
}

int mcp_i2c_write(hid_device *d, uint8_t addr, const uint8_t *data, int len)
{
    uint8_t cmd[64] = {0}, r[64];
    if (len > 60)
        return -1;
    cmd[0] = 0x90;                      /* I2C Write Data */
    cmd[1] = len & 0xFF;
    cmd[2] = len >> 8;
    cmd[3] = addr << 1;                 /* 7-bit address, write */
    memcpy(cmd + 4, data, len);
    if (mcp_xfer(d, cmd, sizeof cmd, r) || r[1] != 0)
        return -1;
    return i2c_wait_idle(d);
}

int mcp_i2c_read(hid_device *d, uint8_t addr, uint8_t *data, int len)
{
    uint8_t cmd[64] = {0}, r[64];
    if (len > 60)
        return -1;
    cmd[0] = 0x91;                      /* I2C Read Data */
    cmd[1] = len & 0xFF;
    cmd[2] = len >> 8;
    cmd[3] = (addr << 1) | 1;           /* 7-bit address, read */
    if (mcp_xfer(d, cmd, sizeof cmd, r) || r[1] != 0)
        return -1;

    for (int tries = 0; tries < 50; tries++) {
        uint8_t g[64] = {0};
        g[0] = 0x40;                    /* Get I2C Data */
        if (mcp_xfer(d, g, sizeof g, r) == 0 && r[1] == 0 && r[3] == len) {
            memcpy(data, r + 4, len);
            return 0;
        }
        usleep(2000);
    }
    return -1;
}

int mcp_i2c_read_reg(hid_device *d, uint8_t addr, uint8_t reg,
                     uint8_t *data, int len)
{
    if (mcp_i2c_write(d, addr, &reg, 1))
        return -1;
    return mcp_i2c_read(d, addr, data, len);
}

int mcp_i2c_write_reg(hid_device *d, uint8_t addr, uint8_t reg, uint8_t value)
{
    uint8_t buf[2] = { reg, value };
    return mcp_i2c_write(d, addr, buf, 2);
}
