#include "system_omc_cases.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Steady state: v5 = 5 V + 0.002 * (vIn - 24 V) - 0.05 ohm * load, and
 * v33 = 3.3 V - 0.1 ohm * load. A load step takes 0.05 ohm + 0.1 ohm times the
 * step more from the 5 V rail at once.
 * Start: v5 is a ramp of 1 ms. With a load of 1 A it is at 4.5 V after
 * 1 ms * 4.5 / 4.95 = 0.909091 ms. v33 starts after the delay with a ramp of
 * 0.5 ms and is at 3 V after 0.5 ms * 3 / 3.25 = 0.461538 ms. With the
 * threshold 4.5 V the delay is thus 2 ms + 0.461538 ms for each load. With the
 * threshold 1 V and no delay it is
 * 1 ms * (1 - 4.5) / (5 V - 0.05 ohm * load) + 0.461538 ms, below zero. */
#define GOOD_DELAY 2.461538e-3
#define V(x) {INT64_C(x), CP_UNIT_MV}
#define A(x) {INT64_C(x), CP_UNIT_MA}

const OmcCase omc_cases[] = {
    {"steady nominal", {{"vIn", V(24000000000)}, {"iLoad5", A(1000000000)}},
     2U, 4.95, 4.95, 3.25, GOOD_DELAY},
    {"steady low input, no load", {{"vIn", V(22000000000)}, {"iLoad5", A(0)}},
     2U, 4.996, 4.996, 3.25, GOOD_DELAY},
    {"steady low input, 2 A",
     {{"vIn", V(22000000000)}, {"iLoad5", A(2000000000)}},
     2U, 4.896, 4.896, 3.25, GOOD_DELAY},
    {"steady high input, no load",
     {{"vIn", V(26000000000)}, {"iLoad5", A(0)}},
     2U, 5.004, 5.004, 3.25, GOOD_DELAY},
    {"steady high input, 2 A",
     {{"vIn", V(26000000000)}, {"iLoad5", A(2000000000)}},
     2U, 4.904, 4.904, 3.25, GOOD_DELAY},
    {"load step", {{"iLoad5", A(1000000000)}, {"iStep", A(2000000000)}},
     2U, 4.95, 4.65, 3.25, GOOD_DELAY},
    {"3.3 V nominal", {{"iLoad33", A(500000000)}},
     1U, 4.95, 4.95, 3.25, GOOD_DELAY},
    {"3.3 V no load", {{"iLoad33", A(0)}},
     1U, 4.95, 4.95, 3.3, 2.454545e-3},
    {"3.3 V 1 A", {{"iLoad33", A(1000000000)}},
     1U, 4.95, 4.95, 3.2, 2.468750e-3},
    {"sequence, no load",
     {{"iLoad5", A(0)}, {"vGood", V(4500000000)},
      {"tDelay", {INT64_C(2000000), CP_UNIT_MS}}},
     3U, 5.0, 5.0, 3.25, GOOD_DELAY},
    {"sequence, 2 A",
     {{"iLoad5", A(2000000000)}, {"vGood", V(4500000000)},
      {"tDelay", {INT64_C(2000000), CP_UNIT_MS}}},
     3U, 4.9, 4.9, 3.25, GOOD_DELAY},
    {"early 3.3 V, 1 A",
     {{"iLoad5", A(1000000000)}, {"vGood", V(1000000000)},
      {"tDelay", {INT64_C(0), CP_UNIT_MS}}},
     3U, 4.95, 4.95, 3.25, -0.245532e-3},
    {"early 3.3 V, no load",
     {{"iLoad5", A(0)}, {"vGood", V(1000000000)},
      {"tDelay", {INT64_C(0), CP_UNIT_MS}}},
     3U, 5.0, 5.0, 3.25, -0.238462e-3},
    {"early 3.3 V, 2 A",
     {{"iLoad5", A(2000000000)}, {"vGood", V(1000000000)},
      {"tDelay", {INT64_C(0), CP_UNIT_MS}}},
     3U, 4.9, 4.9, 3.25, -0.252747e-3}
};

const size_t omc_case_count = sizeof omc_cases / sizeof omc_cases[0];

/* The solver settings of the scenarios. */
const CpOmcBuild omc_case_build = {
    "RailSequence", {INT64_C(20000000), CP_UNIT_MS}, 200U, "1e-8",
    {"v5", "v33"}, 2U
};

typedef struct {
    double time;
    double v5;
    double v33;
} Row;

/* The program can write the columns in each order. */
static bool read_order(const char *series, bool *v5_first)
{
    *v5_first = (bool)(strncmp(series, "\"time\",\"v5\",\"v33\"\n", 18U) == 0);
    return (bool)(*v5_first
                  || strncmp(series, "\"time\",\"v33\",\"v5\"\n", 18U) == 0);
}

static bool read_row(const char *line, bool v5_first, Row *row)
{
    char *end = NULL;
    double values[3] = {0.0, 0.0, 0.0};
    const char *at = line;
    for (size_t i = 0U; i < 3U; ++i) {
        values[i] = strtod(at, &end);
        if (end == at || *end != (i < 2U ? ',' : '\n')) {
            return false;
        }
        at = end + 1;
    }
    row->time = values[0];
    row->v5 = values[v5_first ? 1U : 2U];
    row->v33 = values[v5_first ? 2U : 1U];
    return true;
}

static bool within(double value, double wanted, double tolerance)
{
    return (bool)(value >= wanted - tolerance && value <= wanted + tolerance);
}

/* The time before and after a first event. */
typedef struct {
    double before;
    double at;
    bool found;
} Event;

static void find_event(Event *event, double time, double value, double level)
{
    if (event->found) {
        return;
    }
    if (value >= level) {
        event->at = time;
        event->found = true;
    } else {
        event->before = time;
    }
}

typedef struct {
    double lowest;
    double last_time;
    double last33;
    bool steady;
    Event good;
    Event start;
} Findings;

static bool scan(const OmcCase *item, const char *series, Findings *out)
{
    bool v5_first = false;
    if (!read_order(series, &v5_first)) {
        return false;
    }
    const char *line = strchr(series, '\n') + 1;
    while (*line != '\0') {
        Row row = {0.0, 0.0, 0.0};
        if (!read_row(line, v5_first, &row) || row.time < out->last_time) {
            return false;
        }
        if (row.time >= 0.005 && row.time <= 0.014
            && !within(row.v5, item->steady5, 1e-6)) {
            out->steady = false;
        }
        if (row.time >= 0.014 && row.v5 < out->lowest) {
            out->lowest = row.v5;
        }
        find_event(&out->good, row.time, row.v5, 4.5);
        find_event(&out->start, row.time, row.v33, 3.0);
        out->last_time = row.time;
        out->last33 = row.v33;
        line = strchr(line, '\n') + 1;
    }
    return true;
}

const char *omc_case_compare(const OmcCase *item, const char *series)
{
    Findings found = {10.0, 0.0, 0.0, true, {0.0, 0.0, false},
                      {0.0, 0.0, false}};
    if (!scan(item, series, &found)) {
        return "the format of the series";
    }
    if (!within(found.last_time, 0.02, 1e-12)) {
        return "the last time";
    }
    if (!found.steady) {
        return "the steady 5 V rail";
    }
    if (!within(found.lowest, item->lowest5, 1e-6)) {
        return "the lowest 5 V";
    }
    if (!within(found.last33, item->steady33, 1e-6)) {
        return "the steady 3.3 V rail";
    }
    /* The delay by hand is between the ends that the samples give. */
    const double low = found.start.before - found.good.at;
    const double high = found.start.at - found.good.before;
    if (!found.good.found || !found.start.found || item->delay < low - 1e-9
        || item->delay > high + 1e-9 || high - low > 2.1e-4) {
        return "the delay";
    }
    return NULL;
}

bool omc_case_same_series(const char *left, const char *right)
{
    const char *a = left;
    const char *b = right;
    while (*a != '\0' && *b != '\0') {
        char *end_a = NULL;
        char *end_b = NULL;
        const double value_a = strtod(a, &end_a);
        const double value_b = strtod(b, &end_b);
        if ((end_a == a) != (end_b == b)
            || !within(value_a, value_b, 1e-6)) {
            return false;
        }
        a = end_a == a ? a : end_a;
        b = end_b == b ? b : end_b;
        if (*a != *b) {
            return false;
        }
        a += *a == '\0' ? 0 : 1;
        b += *b == '\0' ? 0 : 1;
    }
    return (bool)(*a == *b);
}

bool omc_case_read(const char *path, char *out, size_t cap, size_t *length)
{
    FILE *file = fopen(path, "rb");
    *length = 0U;
    if (file == NULL) {
        return false;
    }
    *length = fread(out, 1U, cap - 1U, file);
    out[*length] = '\0';
    const bool good = (bool)(ferror(file) == 0 && feof(file) != 0);
    return (bool)(fclose(file) == 0 && good);
}

bool omc_case_write(const char *path, const char *text, size_t length)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    const bool good = (bool)(fwrite(text, 1U, length, file) == length);
    return (bool)(fclose(file) == 0 && good);
}
