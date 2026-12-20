#!/usr/bin/env python3
"""
Read or write the USB string descriptors (manufacturer, product, serial)
stored in the flash of an MCP2221A.

Setup:
    python3 -m venv ~/mcp-env
    source ~/mcp-env/bin/activate
    pip install hidapi

Usage:
    python mcp2221_usb_strings.py --show
    python mcp2221_usb_strings.py --manufacturer "My Company" --product "My Device" --serial "SN0001"

Unplug and replug the chip afterwards, then check with:
    lsusb -v -d 04d8:00dd | grep -E "iManufacturer|iProduct|iSerial"

NOTE: the packet layout follows the MCP2221A datasheet (DS20005565),
"Read Flash Data" (0xB0) and "Write Flash Data" (0xB1). Verify against
your copy of the datasheet if anything misbehaves.
"""
import argparse
import sys

import hid

VID = 0x04D8
PID = 0x00DD

CMD_READ_FLASH = 0xB0
CMD_WRITE_FLASH = 0xB1

SUB_MANUFACTURER = 0x02
SUB_PRODUCT = 0x03
SUB_SERIAL = 0x04
SUB_FACTORY_SERIAL = 0x05  # read-only

MAX_CHARS = 30  # descriptor is limited to 62 bytes of UTF-16 text


def transact(dev, payload):
    """Send a 64-byte command and return the 64-byte response."""
    pkt = [0x00] + payload + [0x00] * (64 - len(payload))  # leading 0x00 = report ID
    dev.write(pkt)
    resp = dev.read(64, timeout_ms=1000)
    if not resp:
        sys.exit("No response from device.")
    return resp


def read_string(dev, sub):
    resp = transact(dev, [CMD_READ_FLASH, sub])
    if resp[0] != CMD_READ_FLASH or resp[1] != 0:
        return None
    length = resp[2]  # total descriptor length, including 2-byte header
    if length < 2:
        return ""
    raw = bytes(resp[4:4 + length - 2])
    return raw.decode("utf-16-le", errors="replace")


def write_string(dev, sub, text):
    if len(text) > MAX_CHARS:
        sys.exit(f"'{text}' is too long ({len(text)} chars, max {MAX_CHARS}).")
    raw = text.encode("utf-16-le")
    resp = transact(dev, [CMD_WRITE_FLASH, sub, len(raw) + 2, 0x03] + list(raw))
    return resp[0] == CMD_WRITE_FLASH and resp[1] == 0


def show(dev):
    print(f"Manufacturer : {read_string(dev, SUB_MANUFACTURER)!r}")
    print(f"Product      : {read_string(dev, SUB_PRODUCT)!r}")
    print(f"Serial (user): {read_string(dev, SUB_SERIAL)!r}")
    print(f"Serial (fact): {read_string(dev, SUB_FACTORY_SERIAL)!r}")
    s = read_chip_settings(dev)
    print(f"Serial enumeration: {'ENABLED' if s[0] & SERIAL_ENUM_BIT else 'disabled'}")
    print(f"Flash VID:PID: {s[5] | s[6] << 8:04x}:{s[7] | s[8] << 8:04x}")


SUB_CHIP_SETTINGS = 0x00
SERIAL_ENUM_BIT = 0x80  # bit 7 of the chip configuration byte


def read_chip_settings(dev):
    """Return the 11 chip-settings bytes: config, clk, dac, int, adc,
    VID lo/hi, PID lo/hi, power attributes, current request."""
    resp = transact(dev, [CMD_READ_FLASH, SUB_CHIP_SETTINGS])
    if resp[0] != CMD_READ_FLASH or resp[1] != 0:
        sys.exit("Could not read chip settings (is the flash password protected?).")
    return list(resp[4:15])


def set_serial_enumeration(dev, enable=True):
    """Read-modify-write so the other chip settings are left untouched."""
    s = read_chip_settings(dev)
    if enable:
        s[0] |= SERIAL_ENUM_BIT
    else:
        s[0] &= ~SERIAL_ENUM_BIT & 0xFF
    resp = transact(dev, [CMD_WRITE_FLASH, SUB_CHIP_SETTINGS] + s)
    ok = resp[0] == CMD_WRITE_FLASH and resp[1] == 0
    now = bool(read_chip_settings(dev)[0] & SERIAL_ENUM_BIT)
    return ok and now == enable


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--show", action="store_true", help="print current descriptors and exit")
    ap.add_argument("--manufacturer", help="new manufacturer string")
    ap.add_argument("--product", help="new product string")
    ap.add_argument("--serial", help="new serial number string")
    ap.add_argument("--vid", type=lambda x: int(x, 0), default=VID, help="current VID (default 0x04D8)")
    ap.add_argument("--pid", type=lambda x: int(x, 0), default=PID, help="current PID (default 0x00DD)")
    ap.add_argument("--enable-serial", action="store_true",
                    help="enable serial number enumeration so iSerial is reported on USB")
    args = ap.parse_args()

    dev = hid.device()
    try:
        dev.open(args.vid, args.pid)
    except OSError as e:
        sys.exit(f"Could not open {args.vid:04x}:{args.pid:04x}: {e}\n"
                 "Check udev permissions, or that hid_mcp2221 isn't loaded "
                 "(sudo modprobe -r hid_mcp2221).")

    try:
        changes = [
            (SUB_MANUFACTURER, "Manufacturer", args.manufacturer),
            (SUB_PRODUCT, "Product", args.product),
            (SUB_SERIAL, "Serial", args.serial),
        ]
        wanted = [c for c in changes if c[2] is not None]

        if args.show or not (wanted or args.enable_serial):
            show(dev)
            return

        for sub, label, value in wanted:
            ok = write_string(dev, sub, value)
            back = read_string(dev, sub)
            status = "OK" if ok and back == value else "FAILED"
            print(f"{label:<13}: wrote {value!r}, read back {back!r} -> {status}")

        if args.enable_serial:
            ok = set_serial_enumeration(dev)
            print(f"{'Serial enumeration':<13}: {'enabled -> OK' if ok else 'FAILED'}")

        print("\nUnplug and replug the device for the new descriptors to take effect.")
    finally:
        dev.close()


if __name__ == "__main__":
    main()