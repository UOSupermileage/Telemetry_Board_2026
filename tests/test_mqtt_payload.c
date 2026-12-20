/*
 * Checks the MQTT JSON payload against the Telemetry V2 specification.
 * No hardware or broker needed:  ctest --test-dir build
 */
#include "processing.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void expect_json(const char *name, const TelemetrySnapshot *s, const char *want)
{
    char buf[1024];
    bool ok = processing_to_json(s, buf, sizeof buf) && strcmp(buf, want) == 0;
    printf("%s  %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) {
        printf("  got : %s\n  want: %s\n", buf, want);
        failures++;
    }
}

static OptionalDouble d(double value)
{
    return (OptionalDouble){value, true};
}

static SensorReading r(double value)
{
    return (SensorReading){value, true};
}

int main(void)
{
    /* The example message from section 0.4 of the specification. */
    TelemetrySnapshot s = {0};
    s.ts = 1761170325123LL;
    s.ts_present = true;
    s.lat = d(45.42153);  s.lon = d(-75.697193); s.alt = d(70.2); s.gs = d(24.1);
    s.fix = (OptionalInt){4, true};
    s.ax = d(0.02);  s.ay = d(-0.01);  s.az = d(1);
    s.spd = d(24.5); s.dist = d(1830);
    s.v = d(47.02);  s.i = d(3.15);    s.e = d(148);
    s.thr = d(62);
    strcpy(s.lts, "11000");
    s.lts_present = true;
    s.ap = d(101.3); s.l1 = d(35.2);   s.l2 = d(34.8);
    expect_json("spec example (0.4)", &s,
                "{\"ts\":1761170325123,\"lat\":45.42153,\"lon\":-75.697193,\"alt\":70.2,"
                "\"gs\":24.1,\"fix\":4,\"ax\":0.02,\"ay\":-0.01,\"az\":1,\"spd\":24.5,"
                "\"dist\":1830,\"v\":47.02,\"i\":3.15,\"e\":148,\"thr\":62,\"lts\":\"11000\","
                "\"ap\":101.3,\"l1\":35.2,\"l2\":34.8}");

    TelemetrySnapshot empty = {0};
    expect_json("nothing present gives an empty object", &empty, "{}");

    TelemetrySnapshot bad_lights = {0};
    strcpy(bad_lights.lts, "1102");
    bad_lights.lts_present = true;
    char buf[64];
    bool rejected = !processing_to_json(&bad_lights, buf, sizeof buf);
    printf("%s  invalid lts is rejected\n", rejected ? "PASS" : "FAIL");
    if (!rejected)
        failures++;

    /* Sensor fields map to the right keys, and invalid readings are omitted. */
    SensorData data = {0};
    data.gps_fix = r(0);
    data.acceleration_x_g = r(0.5);
    data.acceleration_z_g = (SensorReading){1.0, false};
    data.hall_speed_kmh = r(0);
    data.hall_distance_m = r(12.5);
    TelemetrySnapshot built = processing_build_snapshot(&data);
    expect_json("fix 0 and speed 0 are values, invalid fields are omitted", &built,
                "{\"fix\":0,\"ax\":0.5,\"spd\":0,\"dist\":12.5}");

    SensorData bad_fix = {0};
    bad_fix.gps_fix = r(3);
    built = processing_build_snapshot(&bad_fix);
    expect_json("fix outside 0/1/2/4/5 is omitted", &built, "{}");

    char small[16];
    rejected = !processing_to_json(&s, small, sizeof small);
    printf("%s  a payload that does not fit is rejected\n", rejected ? "PASS" : "FAIL");
    if (!rejected)
        failures++;

    printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
