/* The CSV series, the measures and their join with the shared judgement. */
#include "test_system_sim.h"
#include <stdio.h>
#include <string.h>
#include "../src/text.h"

enum { BIG_CAP = CP_SYSTEM_SERIES_MAX_BYTES + 2 };

static char g_big[BIG_CAP];
static CpSystemSeries g_series;
static CpSystemValue g_value;
static CpSimReport g_report;

static const CpSystemPort ports[] = {
    {"a", "v5", CP_UNIT_V, CP_DIM_VOLTAGE, "A", {{"", ""}}, 0U},
    {"b", "u.v[2]", CP_UNIT_V, CP_DIM_VOLTAGE, "B", {{"", ""}}, 0U},
    {"i", "i", CP_UNIT_A, CP_DIM_CURRENT, "A", {{"", ""}}, 0U}};

static const CpQuantity ms3 = {3000000, CP_UNIT_MS};

static CpSystemSeriesInput input_of(const char *text, size_t port_count)
{
    CpSystemSeriesInput input = {ports, port_count, 0, text, strlen(text)};
    (void)cp_quantity_canonical(&ms3, &input.stop_steps);
    return input;
}

static void run(const CpSystemMeasure *measure, const char *text)
{
    const CpSystemSeriesInput input = input_of(text, 2U);
    cp_system_measure(measure, false, &input, &g_series, &g_value);
}

static CpSystemMeasure sample_of(CpSystemMeasureKind kind, size_t port)
{
    CpSystemMeasure m;
    memset(&m, 0, sizeof m);
    m.kind = kind;
    m.port = port;
    return m;
}

/* from: port a at 4.5 V. to: port b at 3 V. */
static CpSystemMeasure delay_of(bool has_from, bool from_falls, bool to_falls)
{
    CpSystemMeasure m;
    memset(&m, 0, sizeof m);
    m.kind = CP_SYSTEM_DELAY;
    m.has_from = has_from;
    m.from.port = 0U;
    m.from.falls = from_falls;
    m.from.level.value_micro = 4500000;
    m.from.level.unit = CP_UNIT_V;
    m.to.port = 1U;
    m.to.falls = to_falls;
    m.to.level.value_micro = 3000000;
    m.to.level.unit = CP_UNIT_V;
    return m;
}

#define MS INT64_C(1000000000000)
#define V INT64_C(1000000000000)
#define HEAD "\"time\",\"v5\",\"u.v[2]\"\n"

static const char wave[] = HEAD
    "0,0,0\n"
    "0.001,4,1\n"
    "0.0015,6,-2\n"
    "0.002,5,3.25\n"
    "0.003,5.5,3\n";

static bool is_value(int64_t low, int64_t high)
{
    return (bool)(g_value.outcome == CP_SYSTEM_MEASURED
                  && g_value.reason == CP_SIM_REASON_NONE
                  && g_value.low == low && g_value.high == high);
}

static void test_samples(TestState *state)
{
    CpSystemMeasure m = sample_of(CP_SYSTEM_RANGE, 0U);
    run(&m, wave);
    check_cond(state, is_value(0, 6 * V) && g_value.both_ends_occur
               && g_value.samples == 5U && g_value.dimension == CP_DIM_VOLTAGE,
               "a range has the lowest and the highest sample");
    m.kind = CP_SYSTEM_MAXIMUM;
    run(&m, wave);
    check_cond(state, is_value(6 * V, 6 * V) && !g_value.both_ends_occur,
               "maximum");
    m = sample_of(CP_SYSTEM_MINIMUM, 1U);
    run(&m, wave);
    check_cond(state, is_value(-2 * V, -2 * V), "minimum below zero");
    m = sample_of(CP_SYSTEM_FINAL, 0U);
    run(&m, wave);
    check_cond(state, is_value(5 * V + V / 2, 5 * V + V / 2), "final");
    m.has_before = true;
    m.before.value_micro = 2500000;
    m.before.unit = CP_UNIT_MS;
    run(&m, wave);
    check_cond(state, is_value(5 * V, 5 * V) && g_value.samples == 4U,
               "final is the last sample of the window");
    m.has_after = true;
    m.after.value_micro = 2000000;
    m.after.unit = CP_UNIT_MS;
    run(&m, wave);
    check_cond(state, is_value(5 * V, 5 * V) && g_value.samples == 1U,
               "a sample at the start of the window is in the window");
    m.kind = CP_SYSTEM_RANGE;
    m.before.value_micro = 2000000;
    m.after.value_micro = 1000000;
    run(&m, wave);
    check_cond(state, is_value(4 * V, 6 * V) && g_value.samples == 3U,
               "a sample at the end of the window is in the window");
    m.kind = CP_SYSTEM_FINAL;
    m.after.value_micro = 1600000;
    m.before.value_micro = 1900000;
    run(&m, wave);
    check_cond(state, g_value.outcome == CP_SYSTEM_NO_RESULT
               && g_value.reason == CP_SIM_REASON_INVALID_VALUE
               && strstr(g_value.detail, "window") != NULL,
               "a window without a sample gives no result");
}

/* A steady state needs two moments for each measure that has a window. */
static void check_steady(TestState *state, const char *text,
                         const CpSystemMeasure *measure, bool good)
{
    static const CpSystemMeasureKind kinds[] = {CP_SYSTEM_MINIMUM,
                                                CP_SYSTEM_MAXIMUM};
    const CpSystemSeriesInput input = input_of(text, 2U);
    CpSystemMeasure m = *measure;
    for (size_t i = 0U; i < sizeof kinds / sizeof kinds[0]; ++i) {
        m.kind = kinds[i];
        cp_system_measure(&m, true, &input, &g_series, &g_value);
        check_cond(state, good ? is_value(5 * V, 5 * V)
                   : (bool)(g_value.outcome == CP_SYSTEM_NO_RESULT
                            && g_value.reason
                                == CP_SIM_REASON_INSUFFICIENT_RESOLUTION),
                   "one moment is no steady state");
    }
}

/* One moment does not show the range of a window. OpenModelica writes two rows
 * for the time of an event, so the number of the samples does not decide. */
static void test_range_times(TestState *state)
{
    static const struct {
        const char *rows;
        size_t samples;
        bool good;
    } cases[] = {
        {"0,5,0\n0.003,5,0\n", 0U, false},
        {"0,5,0\n0.0015,5,0\n0.003,5,0\n", 1U, false},
        {"0,5,0\n0.0015,5,0\n0.0015,5,0\n0.003,5,0\n", 2U, false},
        {"0,5,0\n0.0015,5,0\n0.0015,5,0\n0.0016,5,0\n0.003,5,0\n", 3U, true},
        {"0,5,0\n0.0015,5,0\n0.0016,5,0\n0.0016,5,0\n0.003,5,0\n", 3U, true},
        {"0,5,0\n0.0015,5,0\n0.0016,5,0\n0.003,5,0\n", 2U, true},
        /* The margin is 1.001 ps here. */
        {"0,5,0\n0.0015,5,0\n0.001500000001000,5,0\n0.003,5,0\n", 2U, false},
        {"0,5,0\n0.0015,5,0\n0.001500000001001,5,0\n0.003,5,0\n", 2U, false},
        {"0,5,0\n0.0015,5,0\n0.001500000001002,5,0\n0.003,5,0\n", 2U, true},
        {"0,5,0\n0.0015,5,0\n0.0015000000008,5,0\n0.0015000000016,5,0\n0.003,5,0\n",
         3U, true}};
    CpSystemMeasure m = sample_of(CP_SYSTEM_RANGE, 0U);
    char text[256];
    m.has_after = true;
    m.has_before = true;
    m.after.value_micro = 1000000;
    m.after.unit = CP_UNIT_MS;
    m.before.value_micro = 2000000;
    m.before.unit = CP_UNIT_MS;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpText out;
        cp_text_init(&out, text, sizeof text);
        cp_text_add(&out, HEAD);
        cp_text_add(&out, cases[i].rows);
        m.kind = CP_SYSTEM_RANGE;
        run(&m, text);
        const bool good = cases[i].good ? is_value(5 * V, 5 * V)
            : (bool)(g_value.outcome == CP_SYSTEM_NO_RESULT
                     && g_value.reason == CP_SIM_REASON_INSUFFICIENT_RESOLUTION
                     && strstr(g_value.detail, "two different times") != NULL);
        check_cond(state, good && g_value.samples == cases[i].samples,
                   cases[i].rows);
        m.kind = CP_SYSTEM_MINIMUM;
        run(&m, text);
        check_cond(state, cases[i].samples == 0U
                   ? (bool)(g_value.reason == CP_SIM_REASON_INVALID_VALUE)
                   : is_value(5 * V, 5 * V), "a minimum needs one sample");
        check_steady(state, text, &m, cases[i].good);
    }
}

/* The rows of recorded/run-9.csv around 0.9 ms. An event writes one moment
 * three times, with two different texts. */
static void test_event_times(TestState *state)
{
    static const char rows[] = HEAD
        "0,0,0\n"
        "0.0008,0,4\n"
        "0.0009,0,4.5\n"
        "0.0009000000000018022,0,4.500000000009011\n"
        "0.0009000000000018022,0,4.500000000009011\n"
        "0.001,0,5\n"
        "0.003,0,5\n";
    CpSystemMeasure m = sample_of(CP_SYSTEM_RANGE, 1U);
    m.has_after = true;
    m.has_before = true;
    m.after.value_micro = 850000;
    m.after.unit = CP_UNIT_MS;
    m.before.value_micro = 950000;
    m.before.unit = CP_UNIT_MS;
    run(&m, rows);
    check_cond(state, g_value.outcome == CP_SYSTEM_NO_RESULT
               && g_value.reason == CP_SIM_REASON_INSUFFICIENT_RESOLUTION
               && g_value.samples == 3U, "one moment of an event");
    m.before.value_micro = 1000000;
    run(&m, rows);
    check_cond(state, is_value(4 * V + V / 2, 5 * V) && g_value.samples == 4U,
               "two moments");
}

/* OpenModelica writes a time with 16 or 17 digits, so a sample at the edge of
 * the window can have a time that is not exact. */
static void test_window_edges(TestState *state)
{
    static const struct {
        const char *time;
        bool before;
        bool after;
    } cases[] = {
        {"5", true, true},
        {"5.000000000000001", true, true},
        {"4.999999999999999", true, true},
        {"5.00000000001", false, true},
        {"4.99999999999", true, false}};
    const CpQuantity edge = {5000000, CP_UNIT_S};
    CpSystemMeasure m = sample_of(CP_SYSTEM_RANGE, 0U);
    char text[256];
    m.before = edge;
    m.after = edge;
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpText out;
        cp_text_init(&out, text, sizeof text);
        cp_text_add(&out, HEAD "0,1,1\n1,1,1\n");
        cp_text_add(&out, cases[i].time);
        cp_text_add(&out, ",9,1\n9,1,1\n10,1,1\n");
        const CpSystemSeriesInput input = {ports, 2U,
            10 * INT64_C(1000000000000000), text, out.len};
        m.has_before = true;
        m.has_after = false;
        cp_system_measure(&m, false, &input, &g_series, &g_value);
        check_cond(state, is_value(1 * V, (cases[i].before ? 9 : 1) * V),
                   cases[i].time);
        m.has_before = false;
        m.has_after = true;
        cp_system_measure(&m, false, &input, &g_series, &g_value);
        check_cond(state, is_value(1 * V, (cases[i].after ? 9 : 1) * V),
                   cases[i].time);
    }
}

static bool is_moment(const CpSystemMoment *m, int64_t before, int64_t at)
{
    return (bool)(m->seen && m->before == before && m->at == at);
}

static void test_delays(TestState *state)
{
    CpSystemMeasure m = delay_of(true, false, false);
    run(&m, wave);
    check_cond(state, is_moment(&g_value.from, MS, MS + MS / 2)
               && is_moment(&g_value.to, MS + MS / 2, 2 * MS)
               && is_value(0, MS) && !g_value.both_ends_occur
               && g_value.dimension == CP_DIM_TIME,
               "a delay is known between two samples of each event");
    m = delay_of(false, false, false);
    run(&m, wave);
    check_cond(state, is_value(MS + MS / 2, 2 * MS),
               "without from, the delay starts at 0");
    /* The compiler writes two rows with one time at an event. */
    m = delay_of(true, false, false);
    run(&m, HEAD "0,0,0\n0.001,0,0\n0.001,5,0\n0.0025,5,0\n0.0025,5,3.3\n"
                 "0.003,5,3.3\n");
    check_cond(state, is_value(MS + MS / 2, MS + MS / 2),
               "two rows with one time give an exact event");
    run(&m, HEAD "0,0,0\n0.001,0,3.3\n0.002,5,3.3\n0.003,5,3.3\n");
    check_cond(state, is_value(-2 * MS, 0), "the wrong order can be negative");
    run(&m, HEAD "0,0,0\n0.001,0,0\n0.001,0,3.3\n0.002,0,3.3\n0.002,5,3.3\n"
                 "0.003,5,3.3\n");
    check_cond(state, is_value(-MS, -MS), "an exact wrong order is negative");
    run(&m, HEAD "0,5,0\n0.001,5,0\n0.002,5,3.3\n0.003,5,3.3\n");
    check_cond(state, g_value.from.at_start && !g_value.to.at_start
               && is_value(MS, 2 * MS),
               "an event that is true at first is at the start");
    run(&m, HEAD "0,0,0\n0,5,0\n0.001,5,3\n0.003,5,3.3\n");
    check_cond(state, !g_value.from.at_start && is_value(0, MS),
               "an event in the second row at time 0 is exact");
    run(&m, HEAD "0,5,4\n0.003,5,4\n");
    check_cond(state, is_value(0, 0) && g_value.to.at_start,
               "both events at the start");
    m = delay_of(true, true, true);
    run(&m, HEAD "0,5,3.3\n0.001,4.5,3.3\n0.002,4,3\n0.003,5,3.3\n");
    check_cond(state, is_moment(&g_value.from, 0, MS)
               && is_moment(&g_value.to, MS, 2 * MS) && is_value(0, 2 * MS),
               "falling events include the level");
    m = delay_of(true, false, false);
    run(&m, HEAD "0,0,0\n0.001,4.5,2.999999999999\n0.002,0,3\n0.003,9,9\n");
    check_cond(state, is_moment(&g_value.from, 0, MS)
               && is_moment(&g_value.to, MS, 2 * MS),
               "only the first time counts, and the level belongs to it");
}

/* The samples of port a at 0, 1, 2 and 3 ms. Its fall to 4.5 V is the event
 * from, with a rise of port b at 3 ms, and then the event to. before is -1 when
 * there is no fall. */
typedef struct {
    const char *label;
    const char *samples[4];
    int64_t before;
    int64_t at;
} FallCase;

static void check_fall(TestState *state, const FallCase *c)
{
    char text[128];
    const CpSystemMeasure from = delay_of(true, true, false);
    CpSystemMeasure to = delay_of(false, false, true);
    (void)snprintf(text, sizeof text,
                   HEAD "0,%s,0\n0.001,%s,0\n0.002,%s,0\n0.003,%s,3\n",
                   c->samples[0], c->samples[1], c->samples[2], c->samples[3]);
    run(&from, text);
    check_cond(state, !g_value.from.at_start && (c->before < 0
               ? (bool)(g_value.outcome == CP_SYSTEM_NO_RESULT
                        && g_value.reason == CP_SIM_REASON_EVENT_MISSING)
               : (bool)(is_moment(&g_value.from, c->before, c->at)
                        && is_value(2 * MS - c->at, 3 * MS - c->before))),
               c->label);
    to.to.port = 0U;
    to.to.level.value_micro = 4500000;
    run(&to, text);
    check_cond(state, !g_value.to.at_start && (c->before < 0
               ? (bool)(g_value.outcome == CP_SYSTEM_EVENT_MISSING
                        && g_value.observed == 3 * MS)
               : (bool)(is_moment(&g_value.to, c->before, c->at)
                        && is_value(c->before, c->at))), c->label);
}

static void test_falls(TestState *state)
{
    static const FallCase cases[] = {
        {"start low, rise and fall", {"0", "5", "4", "0"}, MS, 2 * MS},
        {"start low and never rise", {"0", "1", "0", "0"}, -1, -1},
        {"start low and never fall", {"0", "5", "5", "5"}, -1, -1},
        {"start at the level and stay", {"4.5", "4.5", "4.5", "0"}, -1, -1},
        {"start low and rise only to the level", {"0", "4.5", "0", "0"}, -1,
         -1},
        {"start high and fall", {"5", "4.5", "0", "0"}, 0, MS},
        {"start high and never fall", {"5", "5", "6", "5"}, -1, -1},
        {"only the first fall counts", {"5", "0", "5", "0"}, 0, MS}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check_fall(state, &cases[i]);
    }
    const CpSystemMeasure m = delay_of(true, true, false);
    run(&m, HEAD "0,5,0\n0,0,0\n0.001,0,3\n0.003,0,3\n");
    check_cond(state, is_moment(&g_value.from, 0, 0) && is_value(0, MS),
               "a fall in the second row at time 0 is exact");
}

static void test_missing_events(TestState *state)
{
    CpSystemMeasure m = delay_of(true, false, false);
    CpSystemEnds ends;
    run(&m, HEAD "0,0,0\n0.001,5,0\n0.003,5,1\n");
    check_cond(state, g_value.outcome == CP_SYSTEM_EVENT_MISSING
               && g_value.reason == CP_SIM_REASON_EVENT_MISSING
               && g_value.observed == 2 * MS
               && !cp_system_ends(&g_value, &ends),
               "the time after the last possible start was observed");
    m.has_from = false;
    run(&m, HEAD "0,0,0\n0.001,5,0\n0.003,5,1\n");
    check_cond(state, g_value.outcome == CP_SYSTEM_EVENT_MISSING
               && g_value.observed == 3 * MS, "observed from time 0");
    m.has_from = true;
    run(&m, HEAD "0,0,0\n0.001,1,4\n0.003,1,4\n");
    check_cond(state, g_value.outcome == CP_SYSTEM_NO_RESULT
               && g_value.reason == CP_SIM_REASON_EVENT_MISSING
               && strstr(g_value.detail, "from") != NULL,
               "a missing start proves nothing");
}

typedef struct {
    const char *text;
    const char *detail;
} BadSeries;

static void test_bad_series(TestState *state)
{
    static const BadSeries bad[] = {
        {"", "empty"},
        {"\"time\",\"v5\",\"u.v[2]\"", "not complete"},
        {HEAD "0,0,0\n0.003,0,0", "not complete"},
        {HEAD "0,0,0\n0.003,0,", "not complete"},
        {"time,v5,u.v[2]\n0,0,0\n0.003,0,0\n", "names of the columns"},
        {"\"time\",\"v5\n0,0,0\n", "names of the columns"},
        {"\"time\",\"v5\",\"u.v[2]\";\n0,0,0\n", "names of the columns"},
        {"\"time\",\"v5\",\"v5\",\"u.v[2]\"\n0,0,0,0\n", "names of the columns"},
        {"\"time\",\"time\",\"v5\",\"u.v[2]\"\n0,0,0,0\n",
         "names of the columns"},
        {"\"v5\",\"u.v[2]\"\n0,0\n", "no column time"},
        {"\"time\",\"v5\"\n0,0\n0.003,0\n", "no column u.v[2]"},
        {HEAD, "does not end at the stop time"},
        {HEAD "0,0,0\n0.001,nan,0\n0.003,0,0\n", "The column is v5"},
        {HEAD "0,0,0\n0.001,-nan,0\n0.003,0,0\n", "Line 3"},
        {HEAD "0,0,0\n0.001,0,inf\n0.003,0,0\n", "The column is u.v[2]"},
        {HEAD "0,0,0\nnan,0,0\n0.003,0,0\n", "The column is time"},
        {HEAD "0,0,0\n0.001,,0\n0.003,0,0\n", "finite decimal"},
        {HEAD "0,0,0\n0.001, 1,0\n0.003,0,0\n", "finite decimal"},
        {HEAD "0,0,0\n0.001,0x1,0\n0.003,0,0\n", "finite decimal"},
        {HEAD "0,0,0\n0.001,1e8,0\n0.003,0,0\n", "outside the range"},
        {HEAD "0,0,0\n0.001,0\n0.003,0,0\n", "another number of values"},
        {HEAD "0,0,0\n0.001,0,0,0\n0.003,0,0\n", "another number of values"},
        {HEAD "0,0,0\n\n0.003,0,0\n", "finite decimal"},
        {HEAD "0,0,0\n0.001,0,0\r0.003,0,0\n", "end of the row"},
        {HEAD "0,0,0\n0.002,0,0\n0.001,0,0\n0.003,0,0\n", "time goes back"},
        {HEAD "0.001,0,0\n0.003,0,0\n", "first time"},
        {HEAD "-0.001,0,0\n0.003,0,0\n", "first time"},
        {HEAD "0,0,0\n0.002999,0,0\n", "0.002999"},
        {HEAD "0,0,0\n0.003001,0,0\n", "stop time"},
        {"\"time\",\"v5\",\"u.v[2]\",\"x\"\n0,0,0,0\n0.003,0,0,nan\n",
         "not a port"}};
    const CpSystemMeasure m = sample_of(CP_SYSTEM_RANGE, 0U);
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        run(&m, bad[i].text);
        const bool good = (bool)(g_value.outcome == CP_SYSTEM_NO_RESULT
            && g_value.reason == CP_SIM_REASON_INVALID_VALUE
            && strstr(g_value.detail, bad[i].detail) != NULL);
        check_cond(state, good, bad[i].detail);
        if (!good) {
            (void)fprintf(stderr, "  case %zu: %s\n", i, g_value.detail);
        }
    }
}

static void test_good_series(TestState *state)
{
    static const char *const good[] = {
        "\"u.v[2]\",\"x[1,2]\",\"v5\",\"time\"\n1,1e300,2,0\n1,0,2,0.003\n",
        "\"time\",\"v5\",\"u.v[2]\"\r\n0,2,0\r\n0.003,2,0\r\n",
        HEAD "0,2,0\n0.003,2,0\n0.003,2,0\n",
        HEAD "0,2,0\n0.003000000000000001,2e+00,-0\n"};
    const CpSystemMeasure m = sample_of(CP_SYSTEM_RANGE, 0U);
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        run(&m, good[i]);
        check_cond(state, is_value(2 * V, 2 * V), good[i]);
    }
    CpSystemMeasure bad = m;
    bad.port = 2U;
    run(&bad, good[2]);
    check_cond(state, g_value.outcome == CP_SYSTEM_NO_RESULT,
               "a measure of a port that is not in the input");
}

/* Fill the text with rows. Return its length. */
static size_t fill_rows(size_t rows, const char *row)
{
    const size_t size = strlen(row);
    size_t used = strlen(HEAD);
    memcpy(g_big, HEAD, used);
    for (size_t i = 0U; i < rows; ++i) {
        memcpy(&g_big[used], row, size);
        used += size;
    }
    memcpy(&g_big[used], "0.003,1,1\n", 11U);
    return used + 10U;
}

static void test_series_limits(TestState *state)
{
    const CpSystemMeasure m = sample_of(CP_SYSTEM_MAXIMUM, 0U);
    (void)fill_rows((size_t)CP_SYSTEM_SERIES_MAX_ROWS - 1U, "0,0,0\n");
    run(&m, g_big);
    check_cond(state, is_value(V, V)
               && g_value.samples == (size_t)CP_SYSTEM_SERIES_MAX_ROWS,
               "200000 rows");
    (void)fill_rows((size_t)CP_SYSTEM_SERIES_MAX_ROWS, "0,0,0\n");
    run(&m, g_big);
    check_cond(state, g_value.outcome == CP_SYSTEM_NO_RESULT
               && strstr(g_value.detail, "200000 rows") != NULL,
               "one row above the limit");
    memset(g_big, '\n', sizeof g_big - 1U);
    g_big[sizeof g_big - 1U] = '\0';
    run(&m, g_big);
    check_cond(state, g_value.outcome == CP_SYSTEM_NO_RESULT
               && strstr(g_value.detail, "16 MiB") != NULL,
               "one byte above the limit");
    size_t used = 0U;
    for (int i = 0; i <= CP_SYSTEM_SERIES_MAX_COLUMNS; ++i) {
        used += (size_t)snprintf(&g_big[used], 16U, "%s\"c%d\"",
                                 i == 0 ? "" : ",", i);
    }
    (void)snprintf(&g_big[used], 16U, "\n0\n");
    run(&m, g_big);
    check_cond(state, strstr(g_value.detail, "names of the columns") != NULL,
               "one column above the limit");
}

/* The join with the shared judgement. The limits are 1 ms and 2 ms. */
static void judge(const char *text)
{
    const CpSystemMeasure m = delay_of(true, false, false);
    CpSystemEnds ends = {0.0, 0.0};
    double observed = 0.0;
    cp_sim_report_reset(&g_report, "test", "test");
    g_report.test_count = 1U;
    g_report.run_count = 1U;
    g_report.tests[0].run_count = 1U;
    g_report.tests[0].measurement = CP_MEASUREMENT_TIME;
    g_report.tests[0].limits.has_min = true;
    g_report.tests[0].limits.min.value_micro = 1000000;
    g_report.tests[0].limits.min.unit = CP_UNIT_MS;
    g_report.tests[0].limits.has_max = true;
    g_report.tests[0].limits.max.value_micro = 2000000;
    g_report.tests[0].limits.max.unit = CP_UNIT_MS;
    run(&m, text);
    if (g_value.outcome == CP_SYSTEM_EVENT_MISSING) {
        (void)cp_sim_steps_to_si(g_value.observed, CP_DIM_TIME, &observed);
        cp_sim_event_missing(&g_report, 0U, observed);
    } else if (cp_system_ends(&g_value, &ends)) {
        cp_sim_judge_range(&g_report, 0U, ends.low, ends.high);
    } else {
        cp_sim_stop(&g_report, 0U, g_value.reason, g_value.detail);
    }
}

static void check_judged(TestState *state, CpEvidenceState expected,
                         CpSimReason reason, const char *label)
{
    const CpSimRun *r = &g_report.runs[0];
    check_cond(state, (bool)(r->state == expected && r->reason == reason),
               label);
}

static void test_judgement(TestState *state)
{
    judge(HEAD "0,0,0\n0,5,0\n0.001,5,0\n0.002,5,3.3\n0.003,5,3.3\n");
    check_judged(state, CP_EVIDENCE_PASS, CP_SIM_REASON_NONE,
                 "both ends are on the limits");
    judge(HEAD "0,0,0\n0,5,0\n0.0021,5,0\n0.0022,5,3.3\n0.003,5,3.3\n");
    check_judged(state, CP_EVIDENCE_FAIL, CP_SIM_REASON_ABOVE_MAX,
                 "both ends are above the maximum");
    judge(HEAD "0,0,0\n0,5,0\n0.0019,5,0\n0.0021,5,3.3\n0.003,5,3.3\n");
    check_judged(state, CP_EVIDENCE_NOT_CHECKED,
                 CP_SIM_REASON_INSUFFICIENT_RESOLUTION,
                 "a limit is between the ends");
    judge(HEAD "0,0,0\n0.001,0,3.3\n0.002,5,3.3\n0.003,5,3.3\n");
    check_judged(state, CP_EVIDENCE_FAIL, CP_SIM_REASON_BELOW_MIN,
                 "the wrong order is below the minimum");
    judge(HEAD "0,0,0\n0,5,0\n0.003,5,0\n");
    check_judged(state, CP_EVIDENCE_FAIL, CP_SIM_REASON_EVENT_MISSING,
                 "the event is missing for longer than the maximum");
    judge(HEAD "0,0,0\n0.0015,5,0\n0.003,5,0\n");
    check_judged(state, CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_EVENT_MISSING,
                 "the event can still come before the maximum");
    judge(HEAD "0,0,0\n0.003,0,0\n");
    check_judged(state, CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_EVENT_MISSING,
                 "a missing start is not a failure");
    judge(HEAD "0,0,0\n0.003,nan,0\n");
    check_judged(state, CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_INVALID_VALUE,
                 "an invalid series is not a result");
}

void test_system_series(TestState *state)
{
    test_samples(state);
    test_range_times(state);
    test_event_times(state);
    test_window_edges(state);
    test_delays(state);
    test_falls(state);
    test_missing_events(state);
    test_bad_series(state);
    test_good_series(state);
    test_series_limits(state);
    test_judgement(state);
}
