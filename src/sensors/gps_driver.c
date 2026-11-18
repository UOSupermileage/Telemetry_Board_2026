/** @file gps_driver.c
 *  @brief Maps gpsd position reports into the board's telemetry fields.
 *  @details gpsd owns the UART, receiver configuration and correction stream.
 *           The board subscribes to the single local receiver via libgps.
 */
#include "sensor_drivers.h"

#include <errno.h>
#include <fcntl.h>
#include <gps.h>
#include <math.h>
#include <time.h>

#if GPSD_API_MAJOR_VERSION < 11 || GPSD_API_MAJOR_VERSION > 16
#error "Review libgps API compatibility before using this version"
#endif

enum {
    GPS_RETRY_MS = 1000,
    GPS_FRESHNESS_MS = 3000,
    GPS_MAX_READS_PER_SAMPLE = 32
};

/** @brief Latest GPS values and the monotonic time they arrived. */
static struct {
    SensorReading latitude;
    SensorReading longitude;
    SensorReading altitude;
    SensorReading speed;
    SensorReading fix_quality;
    int64_t timestamp_ms;
    bool timestamp_valid;
    int64_t received_ms;
    bool has_report;
} latest;

static struct gps_data_t session;
static bool connected;
static int64_t next_retry_ms;

/** @brief Closes a failed session and schedules a retry after a short delay. */
static void disconnect(int64_t now_ms)
{
    if (connected)
        gps_close(&session);
    connected = false;
    latest.has_report = false;
    next_retry_ms = now_ms + GPS_RETRY_MS;
}

/** @brief Subscribes to reports over the Pi's loopback interface. */
static void connect_if_due(int64_t now_ms)
{
    if (connected || now_ms < next_retry_ms)
        return;

    session = (struct gps_data_t){0};
    if (gps_open("127.0.0.1", DEFAULT_GPSD_PORT, &session) != 0) {
        next_retry_ms = now_ms + GPS_RETRY_MS;
        return;
    }

    connected = true;
    /* libgps may try another recv when it has buffered a partial JSON line. */
    int flags = fcntl(session.gps_fd, F_GETFL);
    if (flags == -1 || fcntl(session.gps_fd, F_SETFL, flags | O_NONBLOCK) == -1 ||
        gps_stream(&session, WATCH_ENABLE | WATCH_JSON, NULL) != 0)
        disconnect(now_ms);
}

/** @brief Translates gpsd status to the fix quality used by Telemetry V2. */
static SensorReading fix_quality(const struct gps_fix_t *fix)
{
    if (fix->mode == MODE_NO_FIX)
        return (SensorReading){0, true};
    if (fix->mode < MODE_2D)
        return (SensorReading){0};

    switch (fix->status) {
    case STATUS_RTK_FIX:
        return (SensorReading){4, true};
    case STATUS_RTK_FLT:
        return (SensorReading){5, true};
#ifdef STATUS_DGPS
    case STATUS_DGPS:
#else
    case STATUS_DGPS_FIX:
#endif
        return (SensorReading){2, true};
#ifdef STATUS_GPS
    case STATUS_UNK:
    case STATUS_GPS:
#else
    case STATUS_NO_FIX:
    case STATUS_FIX:
#endif
    case STATUS_PPS_FIX:
        /* A valid position can arrive with no status from the receiver. */
        return (SensorReading){1, true};
    default:
        return (SensorReading){0};
    }
}

/** @brief Replaces the cached fields from a gpsd time-position-velocity report. */
static void cache_report(int64_t now_ms)
{
    const struct gps_fix_t *fix = &session.fix;
    bool has_position = fix->mode >= MODE_2D;
    bool coordinates_valid = has_position && (session.set & LATLON_SET) &&
                             isfinite(fix->latitude) && fabs(fix->latitude) <= 90.0 &&
                             isfinite(fix->longitude) && fabs(fix->longitude) <= 180.0;
    bool altitude_valid = fix->mode >= MODE_3D && (session.set & ALTITUDE_SET) &&
                          isfinite(fix->altMSL);
    double speed_kmh = fix->speed * 3.6;
    bool speed_valid = has_position && (session.set & SPEED_SET) &&
                       isfinite(speed_kmh) && speed_kmh >= 0.0;

    latest.latitude = (SensorReading){coordinates_valid ? fix->latitude : 0, coordinates_valid};
    latest.longitude = (SensorReading){coordinates_valid ? fix->longitude : 0, coordinates_valid};
    latest.altitude = (SensorReading){altitude_valid ? fix->altMSL : 0, altitude_valid};
    latest.speed = (SensorReading){speed_valid ? speed_kmh : 0, speed_valid};
    latest.fix_quality = fix_quality(fix);

    int64_t seconds = fix->time.tv_sec;
    long nanoseconds = fix->time.tv_nsec;
    latest.timestamp_valid = has_position && (session.set & TIME_SET) &&
                             seconds > 0 && seconds <= (INT64_MAX - 999) / 1000 &&
                             nanoseconds >= 0 && nanoseconds < 1000000000L;
    latest.timestamp_ms = latest.timestamp_valid ? seconds * 1000 + nanoseconds / 1000000L : 0;
    latest.received_ms = now_ms;
    latest.has_report = true;
}

/** @brief Reads a bounded batch so GPS traffic cannot monopolize sampling. */
static void poll_reports(int64_t now_ms)
{
    connect_if_due(now_ms);
    for (int i = 0; connected && i < GPS_MAX_READS_PER_SAMPLE; ++i) {
        errno = 0;
        if (!gps_waiting(&session, 0)) {
            if (errno != 0 && errno != EINTR)
                disconnect(now_ms);
            break;
        }

        /* Update flags belong to the current read, including for non-TPV reports. */
        session.set = 0;
        errno = 0;
        int bytes = gps_read(&session, NULL, 0);
        if (bytes < 0) {
            if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)
                disconnect(now_ms);
            break;
        }
        if (bytes == 0)
            break;
        if (session.set & MODE_SET)
            cache_report(now_ms);
    }
}

void gps_driver_read(SensorData *sample)
{
    struct timespec now;
    bool fresh = false;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == 0) {
        int64_t now_ms = (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000L;
        poll_reports(now_ms);
        fresh = latest.has_report && now_ms - latest.received_ms < GPS_FRESHNESS_MS;
    }

    sample->latitude_deg = fresh ? latest.latitude : (SensorReading){0};
    sample->longitude_deg = fresh ? latest.longitude : (SensorReading){0};
    sample->altitude_m = fresh ? latest.altitude : (SensorReading){0};
    sample->ground_speed_kmh = fresh ? latest.speed : (SensorReading){0};
    sample->gps_fix = fresh ? latest.fix_quality : (SensorReading){0};
    sample->gps_timestamp_ms = fresh ? latest.timestamp_ms : 0;
    sample->gps_timestamp_valid = fresh && latest.timestamp_valid;
}

void gps_driver_cleanup(void)
{
    disconnect(0);
    next_retry_ms = 0;
}
