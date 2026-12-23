#include "system_sim.h"
#include "text.h"

/* The measures of one run. One pass reads the series, so the storage does not
 * depend on the number of rows. */
typedef struct {
    const CpSystemMeasure *measure;
    int64_t after;
    int64_t before;
    int64_t from_level;
    int64_t to_level;
    int64_t last_time;
    int64_t first_in_window;
    bool steady; /* One moment does not show the result. */
    bool two_times; /* The window has samples of two different times. */
    bool from_above; /* An earlier sample was above the level of from. */
    bool to_above;
    bool any; /* The meter has read a row. */
} Meter;

static void stop(CpSystemValue *value, CpSimReason reason, const char *detail)
{
    value->outcome = CP_SYSTEM_NO_RESULT;
    value->reason = reason;
    value->low = 0;
    value->high = 0;
    if (!cp_copy(value->detail, sizeof value->detail, detail)) {
        value->detail[0] = '\0';
    }
}

/* The quantities are in the range of their unit, because the loader of the
 * scenario checks them. */
static bool open_meter(Meter *meter, const CpSystemMeasure *m,
                       const CpSystemSeriesInput *input)
{
    cp_zero_bytes(meter, sizeof *meter);
    meter->measure = m;
    meter->before = INT64_MAX;
    if (m->kind == CP_SYSTEM_DELAY) {
        return (bool)(m->to.port < input->port_count
                      && cp_quantity_canonical(&m->to.level, &meter->to_level)
                      && (!m->has_from
                          || (m->from.port < input->port_count
                              && cp_quantity_canonical(&m->from.level,
                                                       &meter->from_level))));
    }
    return (bool)((int)m->kind >= 0 && m->kind < CP_SYSTEM_DELAY
                  && m->port < input->port_count
                  && (!m->has_after
                      || cp_quantity_canonical(&m->after, &meter->after))
                  && (!m->has_before
                      || cp_quantity_canonical(&m->before, &meter->before)));
}

/* Rows */

/* The ends of the window are exact, and the time of a row is rounded. No time is
 * negative, so the differences fit. */
static void take_sample(Meter *meter, const CpSystemRow *row,
                        CpSystemValue *value)
{
    const int64_t sample = row->values[meter->measure->port];
    const int64_t margin = cp_system_time_margin(row->time);
    if (row->time < meter->after - margin
        || row->time - margin > meter->before) {
        return;
    }
    if (value->samples == 0U) {
        meter->first_in_window = row->time;
    }
    /* The time of a row is not before the row above it. An event has rows with
     * times that differ only by the error of the solver. */
    meter->two_times = (bool)(row->time - meter->first_in_window > margin);
    const bool only = (bool)(value->samples == 0U
                             || meter->measure->kind == CP_SYSTEM_FINAL);
    if (only || sample < value->low) {
        value->low = sample;
    }
    if (only || sample > value->high) {
        value->high = sample;
    }
    value->samples++;
}

/* A fall needs an earlier sample above the level. A port that starts at or
 * below the level did not fall. */
static void take_event(const Meter *meter, const CpSystemEvent *event,
                       int64_t level, bool *above, const CpSystemRow *row,
                       CpSystemMoment *moment)
{
    const int64_t sample = row->values[event->port];
    const bool now = event->falls ? (bool)(*above && sample <= level)
                                  : (bool)(sample >= level);
    *above = (bool)(*above || sample > level);
    if (moment->seen || !now) {
        return;
    }
    moment->seen = true;
    moment->at_start = (bool)!meter->any;
    moment->at = row->time;
    moment->before = meter->any ? meter->last_time : row->time;
}

static void take_row(Meter *meter, const CpSystemRow *row, CpSystemValue *value)
{
    const CpSystemMeasure *m = meter->measure;
    if (m->kind != CP_SYSTEM_DELAY) {
        take_sample(meter, row, value);
    } else {
        value->samples++;
        take_event(meter, &m->to, meter->to_level, &meter->to_above, row,
                   &value->to);
        if (m->has_from) {
            take_event(meter, &m->from, meter->from_level, &meter->from_above,
                       row, &value->from);
        }
    }
    meter->last_time = row->time;
    meter->any = true;
}

/* Results */

static void finish_sample(const Meter *meter, CpSystemValue *value)
{
    if ((meter->measure->kind == CP_SYSTEM_RANGE || meter->steady)
        && !meter->two_times) {
        stop(value, CP_SIM_REASON_INSUFFICIENT_RESOLUTION,
             "A range or a steady state needs samples of two different times in the window. Use a smaller output step or a longer window.");
        return;
    }
    if (value->samples == 0U) {
        stop(value, CP_SIM_REASON_INVALID_VALUE,
             "The series has no sample in the window of the measure.");
        return;
    }
    value->outcome = CP_SYSTEM_MEASURED;
    if (meter->measure->kind == CP_SYSTEM_MAXIMUM) {
        value->low = value->high;
    } else if (meter->measure->kind == CP_SYSTEM_MINIMUM) {
        value->high = value->low;
    } else {
        value->both_ends_occur = (bool)(meter->measure->kind
                                        == CP_SYSTEM_RANGE);
    }
}

/* The times are from 0 to the stop time, so a difference fits. */
static void finish_delay(const Meter *meter, CpSystemValue *value)
{
    if (meter->measure->has_from && !value->from.seen) {
        stop(value, CP_SIM_REASON_EVENT_MISSING,
             "The event from did not occur in the simulated time.");
        return;
    }
    if (!value->to.seen) {
        value->outcome = CP_SYSTEM_EVENT_MISSING;
        value->reason = CP_SIM_REASON_EVENT_MISSING;
        value->observed = meter->last_time - value->from.at;
        return;
    }
    value->outcome = CP_SYSTEM_MEASURED;
    value->low = value->to.before - value->from.at;
    value->high = value->to.at - value->from.before;
}

void cp_system_measure(const CpSystemMeasure *measure, bool steady,
                       const CpSystemSeriesInput *input,
                       CpSystemSeries *series, CpSystemValue *value)
{
    Meter meter;
    CpSystemRow row;
    if (value == NULL) {
        return;
    }
    cp_zero_bytes(value, sizeof *value);
    if (measure == NULL || input == NULL || series == NULL
        || !open_meter(&meter, measure, input)) {
        stop(value, CP_SIM_REASON_INVALID_VALUE, "The measure is not valid.");
        return;
    }
    if (!cp_system_series_open(series, input)) {
        stop(value, CP_SIM_REASON_INVALID_VALUE, series->detail);
        return;
    }
    meter.steady = steady;
    value->dimension = measure->kind == CP_SYSTEM_DELAY
        ? CP_DIM_TIME : input->ports[measure->port].dimension;
    cp_zero_bytes(&row, sizeof row);
    CpSystemStep step = cp_system_series_next(series, &row);
    while (step == CP_SYSTEM_ITEM) {
        take_row(&meter, &row, value);
        step = cp_system_series_next(series, &row);
    }
    if (step == CP_SYSTEM_INVALID) {
        stop(value, CP_SIM_REASON_INVALID_VALUE, series->detail);
    } else if (measure->kind == CP_SYSTEM_DELAY) {
        finish_delay(&meter, value);
    } else {
        finish_sample(&meter, value);
    }
}

bool cp_system_ends(const CpSystemValue *value, CpSystemEnds *ends)
{
    return (bool)(value != NULL && ends != NULL
                  && value->outcome == CP_SYSTEM_MEASURED
                  && cp_sim_steps_to_si(value->low, value->dimension,
                                        &ends->low)
                  && cp_sim_steps_to_si(value->high, value->dimension,
                                        &ends->high));
}
