# Telemetry_Board 2026
UOSM Telemetry Board 2.0

## GPS on the Raspberry Pi

The LC29H(DA) connects over UART. gpsd owns the UART and streams fixes to
`TelemetryBoard` and diagnostic clients on localhost port 2947. When configured,
gpsd also sends NTRIP corrections to the receiver over the same UART. GPS is
the only hardware sensor currently integrated. MQTT omits measurements from
sensors without hardware drivers.

1. In `sudo raspi-config`, open **Interface Options → Serial Port**, disable
   the serial login shell, and enable the serial hardware. Reboot and check
   that `/dev/serial0` points to the UART connected to the receiver.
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
Shared headers are in `include/`. Use `deploy/` for the active Pi setup.
`deploy/legacy/pi/` preserves the previous Pi filesystem layout for reference.

## Build and run

Build on the Pi or using a Linux remote toolchain. GPS is enabled by default
and requires libgps 3.22 or newer with API major version 11 through 16.
Start the local MQTT broker before running the application.

```sh
cmake -S . -B build
cmake --build build
./build/TelemetryBoard
```

Use `-DTELEMETRY_WITH_GPS=OFF` at CMake configuration time to build without
libgps. When gpsd is unavailable, the application retries once per second.
It skips publishing when a sample has no hardware fields.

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


