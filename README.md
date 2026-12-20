# Telemetry_Board 2026
UOSM Telemetry Board 2.0

## GPS on the Raspberry Pi

The LC29H(DA) connects over UART. gpsd owns the UART and streams fixes to
`TelemetryBoard` and diagnostic clients on localhost port 2947. When configured,
gpsd also sends NTRIP corrections to the receiver over the same UART. The
Hall wheel-speed sensor and the accelerometer are read over USB (see
[Hall and accelerometer sensors](#hall-and-accelerometer-sensors)). MQTT omits
measurements from sensors without hardware drivers.

1. In `sudo raspi-config`, open **Interface Options → Serial Port**, disable
   the serial login shell, and enable the serial hardware. On the Pi Zero 2 W,
   also add `dtoverlay=disable-bt` under `[all]` in
   `/boot/firmware/config.txt` so the full UART (`ttyAMA0`) drives the GPS
   pins instead of the mini UART. Reboot and check that `/dev/serial0` points
   to `ttyAMA0`.
2. Set the HAT to UART, connect both TX/RX directions and a common ground,
   and attach the antenna. Keep NMEA GGA and RMC output enabled. The supplied
   configuration uses 115200 baud. Set `GPS_BAUD` if the receiver uses a
   different rate.
3. For RTK, copy `deploy/gpsd.defaults.example` to
   `deploy/gpsd.defaults.local` and set `NTRIP_URL` with the caster's hostname,
   port, exact mount name and credentials. Leave the URL empty for standalone
   GNSS. The local file is ignored by Git. The installer copies it to
   `/etc/telemv2-gpsd` with mode 0600. The caster connection uses plain TCP.

Run the installer **on the Pi** from the project directory:

```sh
sudo bash deploy/setup-gps.sh
# Specify a different UART and configuration if needed:
sudo bash deploy/setup-gps.sh /dev/ttyAMA0 /path/to/gpsd.defaults.local
```

The installer adds the build dependencies and starts `telemv2-gpsd.service`.
It disables the stock gpsd service/socket and the older
`ntrip-rtk.service` to prevent contention for the UART.
Close any manual UART tools, including `deploy/legacy/pi/home/gpscmd.py`,
before using gpsd.
The RTK helper connects to the caster independently of receiver startup.
It reads GGA from gpsd for casters that need the rover position and forwards
RTCM3 to the UART through the local gpsd control socket. This avoids the
native NTRIP path in gpsd 3.25, which opened the mount but stalled before
forwarding corrections in the replay.

Firmware sources are in `src/`, with hardware drivers under `src/sensors/`.
Shared headers are in `include/`. Hardware debugging tools are in `tools/`.
Use `deploy/` for the active Pi setup.
`deploy/legacy/pi/` preserves the previous Pi filesystem layout for reference.

## Build and run

Build on the Pi or using a Linux remote toolchain. GPS is enabled by default
and requires libgps 3.22 or newer with API major version 11 through 16. The
Hall and accelerometer drivers need hidapi.

```sh
sudo apt install cmake libmosquitto-dev libgps-dev libhidapi-dev mosquitto mosquitto-clients
cmake -S . -B build
cmake --build build
ctest --test-dir build          # payload and buffer tests, no hardware needed
./build/TelemetryBoard          # options: -c car_id  -H mqtt_host  -P mqtt_port
```

| CMake option | Default | Effect |
|---|---|---|
| `TELEMETRY_WITH_GPS` | `ON` | Read GPS from gpsd (needs libgps) |
| `TELEMETRY_WITH_MCP2221` | `ON` | Read the Hall and accelerometer sensors (needs hidapi) |
| `TELEMETRY_BUILD_TOOLS` | `ON` | Build the debugging tools in `tools/` |

A missing sensor never stops the program: when gpsd is unavailable it
retries once per second, and a missing Hall or accelerometer chip is retried
every five seconds. It skips publishing when a sample has no hardware fields.

The MQTT broker does not have to be running at start-up. Frames are kept in a
300-frame buffer (five minutes) until the broker acknowledges them, and are
sent oldest first after the link comes back; when the buffer is full the
oldest frame is dropped. QoS 1 can deliver a frame twice after a reconnect, so
the server should filter on `ts`.

## Hall and accelerometer sensors

Both sensors sit behind MCP2221A USB bridges on the UOSM board. Each chip is
found by its USB product string, which must be unique:

| Sensor | Chip product string | Connection |
|---|---|---|
| Hall wheel speed | `HALL-SENSOR` | 0-5 V pulses on GP3 (ADC3) |
| MSA311 accelerometer | `ACCELEROMETER-SESNSOR` (chip's spelling) | I2C address `0x62` |

Install the udev rule once so the program can open the chips without sudo:

```sh
sudo install -m 644 deploy/udev/99-mcp2221.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger
```

**Hall speed.** 4 pulses per wheel revolution, wheel circumference 188.5 cm
(`HALL_PULSES_PER_REV` and `HALL_WHEEL_CM` in `src/sensors/hall_driver.h`).

    speed (km/h) = pulse frequency / 4 * 1.885 m * 3.6
    dist (m)     = pulses counted / 4 * 1.885 m

The MCP2221A has no pulse counter on GP3, so a thread samples the ADC as fast
as USB allows (about 300-600 samples/s) and timestamps rising edges, with
hysteresis at 30 % and 70 % of full scale. Keep the pulse rate under about a
quarter of the sample rate: at 300 samples/s that is about 100 km/h. Moving
the signal to GP1, which has a hardware pulse counter, would remove this limit.
`spd` is 0 after 2.5 s without a pulse. `dist` counts from program start and
carries over if the chip reconnects.

**Accelerometer.** ±2 g, 14-bit. `ax`, `ay` and `az` are the mean of the
samples taken during each one-second frame. The MSA311 register map was
written from memory of the datasheet; check it against the datasheet on the
real hardware.

### Debugging tools

| Tool | Use |
|---|---|
| `build/hall_test` | Prints Hall readings. `sps` should be well above 4 × `hz`; turning the wheel by hand should add 4 `edges` per revolution. |
| `build/accel_test` | Prints accelerometer readings; lying flat, `z` is about 1 g. |
| `build/gpsview` | Live terminal dashboard of gpsd: fix, RTK-FIXED/FLOAT, satellites. |
| `build/gpscmd` | Sends NMEA/PAIR commands straight to the receiver UART. Stop `telemv2-gpsd` first. |
| `build/can_reader` | MCP2222 + MCP2518FD CAN prototype; its report codes are placeholders. |
| `tools/mcp2221_list_all.py` | Lists every connected MCP2221A and its USB strings. |
| `tools/mcp2221_usb_strings.py` | Reads or writes a chip's USB strings (used to set the product names). |

Stop `TelemetryBoard` before running `hall_test` or `accel_test`: only one
program can hold a chip at a time.

GPS fields use the existing MQTT schema. `ts` is GPS UTC epoch milliseconds,
`lat` and `lon` are degrees, `alt` is metres above mean sea level, and `gs`
is km/h. Coordinates and speed require a 2D or better fix. Altitude requires
a 3D fix. `fix` is 0 for an explicit no-fix report, 1 for standalone GPS,
2 for differential GPS, 4 for RTK fixed, and 5 for RTK float. Unsupported fix
statuses and unavailable measurements are omitted. GPS fields expire after
three seconds without a position report and clear immediately on disconnect.

## Check GPS and RTK

```sh
systemctl status telemv2-gpsd.service
journalctl -u telemv2-gpsd.service -u telemv2-ntrip.service -n 80 --no-pager
cgps -s
timeout 20 gpspipe -w
timeout 20 gpspipe -r
```

With the board application running, check for a fresh MQTT payload using
`mosquitto_sub -h localhost -t uosm/car1/tlm -R -C 1 -W 15` from the
`mosquitto-clients` package.

Look for decoded TPV reports in `gpspipe -w`. In raw NMEA output, GGA quality
4 indicates RTK fixed and 5 indicates RTK float. Caster connectivity alone
does not confirm a corrected fix. Redact any credentials from service logs
before sharing them.

[gpsd client API](https://gpsd.io/libgps.html) · [gpsd report fields](https://gpsd.io/gpsd_json.html)

## Replay the GPS and RTK integration test

On an isolated Linux test host with `gpsd`, `mosquitto`, `mosquitto-clients`,
and Python 3 installed, leave ports 2947 and 1883 free and run the test
against a GPS-enabled build:

```sh
python3 tests/test_gps_integration.py ./build/TelemetryBoard
```

The test checks MQTT telemetry, rover GGA, RTCM delivery to a simulated UART,
and reconnection after the caster closes the stream.

## Created
2026, October 31


