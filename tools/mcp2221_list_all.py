#!/usr/bin/env python3
"""
List every connected MCP2221A and show its USB descriptor strings.

READ-ONLY: this script never writes to the chip's flash.

Setup (same virtual environment as mcp2221_usb_strings.py):
    source ~/mcp-env/bin/activate
    pip install hidapi

Usage:
    python mcp2221_list_all.py
    python mcp2221_list_all.py --vid 0x1234 --pid 0x5678   # if you reprogrammed the VID/PID
    python mcp2221_list_all.py --json

Each device is opened by its own HID path, so several chips plugged in at
the same time are all reported. Use the "HID path" (e.g. /dev/hidraw3)
and the USB bus/port information to tell identical chips apart.
"""
import argparse
import json
import sys

import hid

VID = 0x04D8
PID = 0x00DD

CMD_READ_FLASH = 0xB0

SUB_CHIP_SETTINGS = 0x00
SUB_MANUFACTURER = 0x02
SUB_PRODUCT = 0x03
SUB_SERIAL = 0x04
SUB_FACTORY_SERIAL = 0x05  # read-only

SERIAL_ENUM_BIT = 0x80  # bit 7 of the chip configuration byte


def transact(dev, payload):
    """Send a 64-byte command and return the 64-byte response (or None)."""
    pkt = [0x00] + payload + [0x00] * (64 - len(payload))  # leading 0x00 = report ID
    dev.write(pkt)
    resp = dev.read(64, timeout_ms=1000)
    return resp or None


def read_string(dev, sub):
    resp = transact(dev, [CMD_READ_FLASH, sub])
    if not resp or resp[0] != CMD_READ_FLASH or resp[1] != 0:
        return None
    length = resp[2]  # total descriptor length, including 2-byte header
    if length < 2:
        return ""
    raw = bytes(resp[4:4 + length - 2])
    return raw.decode("utf-16-le", errors="replace")


def read_factory_serial(dev):
    """The factory serial is plain ASCII (not UTF-16 like the other strings),
    and its length byte is the number of characters."""
    resp = transact(dev, [CMD_READ_FLASH, SUB_FACTORY_SERIAL])
    if not resp or resp[0] != CMD_READ_FLASH or resp[1] != 0:
        return None
    raw = bytes(resp[4:4 + min(resp[2], 60)]).rstrip(b"\x00")
    return raw.decode("ascii", errors="replace")


def read_chip_settings(dev):
    """Return the chip-settings bytes: [0] config, [1] clock, [2] DAC,
    [3] interrupt/ADC, [4:6] VID lo/hi, [6:8] PID lo/hi, [8] power
    attributes, [9] current request."""
    resp = transact(dev, [CMD_READ_FLASH, SUB_CHIP_SETTINGS])
    if not resp or resp[0] != CMD_READ_FLASH or resp[1] != 0:
        return None
    return list(resp[4:15])


def decode_path(path):
    return path.decode(errors="replace") if isinstance(path, bytes) else str(path)


def query_device(info):
    """Open one device by path and collect everything we can read."""
    result = {
        "hid_path": decode_path(info["path"]),
        "usb_vid_pid": f"{info['vendor_id']:04x}:{info['product_id']:04x}",
        "usb_reported": {
            "manufacturer": info.get("manufacturer_string"),
            "product": info.get("product_string"),
            "serial": info.get("serial_number"),
        },
        "flash": None,
        "error": None,
    }

    dev = hid.device()
    try:
        dev.open_path(info["path"])
    except OSError as e:
        result["error"] = f"could not open: {e}"
        return result

    try:
        flash = {
            "manufacturer": read_string(dev, SUB_MANUFACTURER),
            "product": read_string(dev, SUB_PRODUCT),
            "serial_user": read_string(dev, SUB_SERIAL),
            "serial_factory": read_factory_serial(dev),
            "serial_enumeration": None,
            "flash_vid_pid": None,
        }
        s = read_chip_settings(dev)
        if s:
            flash["serial_enumeration"] = bool(s[0] & SERIAL_ENUM_BIT)
            flash["flash_vid_pid"] = f"{s[4] | s[5] << 8:04x}:{s[6] | s[7] << 8:04x}"
        else:
            result["error"] = "could not read chip settings (flash password protected?)"
        result["flash"] = flash
    finally:
        dev.close()

    return result


def print_device(n, r):
    print(f"Device {n}")
    print(f"  HID path            : {r['hid_path']}")
    print(f"  USB VID:PID         : {r['usb_vid_pid']}")
    u = r["usb_reported"]
    print("  Reported by USB right now (what the host sees):")
    print(f"    Manufacturer      : {u['manufacturer']!r}")
    print(f"    Product           : {u['product']!r}")
    print(f"    Serial            : {u['serial']!r}")
    f = r["flash"]
    if f:
        print("  Stored in chip flash (applies after replug):")
        print(f"    Manufacturer      : {f['manufacturer']!r}")
        print(f"    Product           : {f['product']!r}")
        print(f"    Serial (user)     : {f['serial_user']!r}")
        print(f"    Serial (factory)  : {f['serial_factory']!r}")
        if f["serial_enumeration"] is not None:
            print(f"    Serial enumeration: {'ENABLED' if f['serial_enumeration'] else 'disabled'}")
            print(f"    Flash VID:PID     : {f['flash_vid_pid']}")
    if r["error"]:
        print(f"  ! {r['error']}")
    print()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--vid", type=lambda x: int(x, 0), default=VID, help="VID to look for (default 0x04D8)")
    ap.add_argument("--pid", type=lambda x: int(x, 0), default=PID, help="PID to look for (default 0x00DD)")
    ap.add_argument("--json", action="store_true", help="output JSON instead of text")
    args = ap.parse_args()

    devices = hid.enumerate(args.vid, args.pid)
    # Sort for a stable order between runs.
    devices.sort(key=lambda d: decode_path(d["path"]))

    if not devices:
        msg = (f"No devices with {args.vid:04x}:{args.pid:04x} found.\n"
               "Check the cable, udev permissions, and that the VID/PID is right "
               "(lsusb | grep 04d8).")
        if args.json:
            print("[]")
        else:
            print(msg)
        sys.exit(1)

    results = [query_device(d) for d in devices]

    if args.json:
        print(json.dumps(results, indent=2))
        return

    print(f"Found {len(results)} device(s) with {args.vid:04x}:{args.pid:04x}\n")
    for n, r in enumerate(results, 1):
        print_device(n, r)


if __name__ == "__main__":
    main()