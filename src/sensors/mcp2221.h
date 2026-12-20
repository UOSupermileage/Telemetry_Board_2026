/** @file mcp2221.h
 *  @brief MCP2221A USB-to-I2C/ADC bridge access through hidapi.
 *  @details Packet layouts follow the MCP2221A datasheet (DS20005565).
 *           Each chip on the board is told apart by its USB product string,
 *           which must be unique.
 */
#ifndef MCP2221_H
#define MCP2221_H

#include <hidapi/hidapi.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief Opens the one chip whose USB product string matches exactly.
 * @param product Product string, case-sensitive.
 * @param verbose When true, explains a failure on stderr and lists the chips
 *                hidapi can see.
 * @return The open device, or NULL.
 */
hid_device *mcp_open_by_product(const char *product, bool verbose);

/** @brief Sends a command of at most 64 bytes and reads the 64-byte reply. 0 = ok. */
int mcp_xfer(hid_device *d, const uint8_t *cmd, size_t n, uint8_t *resp);

/** @brief Makes GP1..GP3 analog inputs with Vdd as the reference. 0 = ok. */
int mcp_adc_configure(hid_device *d);

/** @brief Reads ADC1..ADC3 (GP1..GP3), 0..1023 each. 0 = ok. */
int mcp_adc_read(hid_device *d, uint16_t adc[3]);

/* I2C master. addr is the 7-bit address. All return 0 on success. */
int mcp_i2c_set_speed(hid_device *d, unsigned hz);
int mcp_i2c_write(hid_device *d, uint8_t addr, const uint8_t *data, int len);
int mcp_i2c_read(hid_device *d, uint8_t addr, uint8_t *data, int len);
int mcp_i2c_read_reg(hid_device *d, uint8_t addr, uint8_t reg,
                     uint8_t *data, int len);
int mcp_i2c_write_reg(hid_device *d, uint8_t addr, uint8_t reg, uint8_t value);

#endif
