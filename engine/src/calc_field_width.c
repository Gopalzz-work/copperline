#include "calc_field_width.h"

#include <math.h>
#include <stddef.h>

/* The impedance decreases when the trace gets wider. Each search keeps one width
 * that is good and one that is not, and moves them together. */

enum { STEP_CAP = 32 };

/* Stop when the two widths differ by less than this ratio. */
static const double width_step = 0.005;

/* The part of the result that a search compares with its aim. */
typedef enum { VALUE = 0, LOW = 1, HIGH = 2 } Part;

typedef struct {
    CpFieldTrace trace;
    CpFieldWork *work;
    CpFieldLine line; /* The last solution. */
    CpCalcBounds bounds;
    Part part;
    double aim; /* Ohm. */
} Search;

typedef struct {
    double width;
    double excess; /* The logarithm of the impedance divided by the aim. */
    bool known;    /* False: there is no impedance for this width. */
    bool good;
} Point;

static void solve(Search *search, double width)
{
    CpFieldTrace trace = search->trace;
    const int32_t change = trace.width_upper_nm - trace.width_lower_nm;
    trace.width_lower_nm = (int32_t)width;
    trace.width_upper_nm = trace.width_lower_nm + change;
    (void)cp_field_line(&trace, search->work, &search->line);
}

static Point probe(Search *search, double width)
{
    Point point = {floor(width), 0.0, false, false};
    solve(search, point.width);
    const CpCalcResult *result = &search->line.impedance;
    double value = result->value;
    if (search->part != VALUE) {
        value = search->part == LOW ? result->low : result->high;
    }
    if (result->has_value && value > 0.0) {
        point.known = true;
        point.excess = log(value / search->aim);
        point.good = search->part == VALUE
            ? (bool)(point.excess >= 0.0)
            : (bool)(cp_calc_judge(result, &search->bounds) == CP_CALC_VERDICT_PASS);
    }
    return point;
}

/* The width between two points at which the excess is 0. */
static double between(const Point *a, const Point *b)
{
    double share = 0.5;
    if (a->known && b->known && fabs(a->excess - b->excess) > 0.0) {
        share = fmin(fmax(a->excess / (a->excess - b->excess), 0.0), 1.0);
    }
    return a->width * pow(b->width / a->width, share);
}

static void move_together(Search *search, Point *good, Point *bad)
{
    for (int step = 0; step < (int)STEP_CAP; ++step) {
        const double low = fmin(good->width, bad->width);
        const double high = fmax(good->width, bad->width);
        const double margin = fmax(low * width_step / 2.0, 1.0);
        if (high - low <= 2.0 * margin) {
            return;
        }
        const Point next = probe(search, fmin(fmax(between(good, bad), low + margin),
                                              high - margin));
        if (next.good) {
            *good = next;
        } else {
            *bad = next;
        }
    }
}

/* Find the width for the target. narrow and wide get the ends of the range.
 * Without the frequencies each end has an impedance, unless the trace is not
 * usable. */
static bool find_target(Search *search, const CpFieldGoal *goal, Point *narrow,
                        Point *wide, double *width)
{
    const CpFieldTrace stated = search->trace;
    search->trace.frequency_low_hz = 0.0;
    search->trace.frequency_high_hz = 0.0;
    *narrow = probe(search, (double)goal->width_min_nm);
    if (narrow->known) {
        *wide = probe(search, (double)goal->width_max_nm);
    }
    if (!narrow->known || !wide->known) {
        search->trace = stated;
        return false;
    }
    if (!narrow->good) {
        *width = narrow->width;
    } else if (wide->good) {
        *width = wide->width;
    } else {
        Point good = *narrow;
        Point bad = *wide;
        move_together(search, &good, &bad);
        *width = floor(between(&good, &bad));
    }
    search->trace = stated;
    return true;
}

/* Find the last width that passes on the way from the target to one end of the
 * range. end has the impedance at that end, without the full error range. */
static int32_t find_last(Search *search, Part part, const CpFieldWidth *found,
                         Point end)
{
    const CpCalcResult *result = &found->line.impedance;
    const double limit = part == LOW ? search->bounds.min : search->bounds.max;
    Point good = {(double)found->width_nm, 0.0, true, true};
    good.excess = log((part == LOW ? result->low : result->high) / limit);
    end.excess += log(search->aim / limit);
    end.good = false;
    const bool outside = part == LOW ? (bool)(end.excess < 0.0)
                                     : (bool)(end.excess > 0.0);
    Search other = {.trace = search->trace, .work = search->work,
                    .bounds = search->bounds, .part = part, .aim = limit};
    if (!outside) {
        end = probe(&other, end.width);
    }
    if (end.good) {
        return (int32_t)end.width;
    }
    move_together(&other, &good, &end);
    return (int32_t)good.width;
}

static bool is_usable(const CpFieldTrace *trace, const CpFieldGoal *goal,
                      const CpFieldWork *work)
{
    if (trace == NULL || goal == NULL || work == NULL) {
        return false;
    }
    /* All face widths and their difference stay in the range of a coordinate. */
    const int64_t change = (int64_t)trace->width_upper_nm - trace->width_lower_nm;
    return (bool)(isfinite(goal->impedance) && goal->impedance > 0.0
                  && goal->tolerance > 0.0 && goal->tolerance < 1.0
                  && trace->width_lower_nm >= 0 && trace->width_upper_nm >= 0
                  && goal->width_min_nm > 0
                  && goal->width_min_nm <= goal->width_max_nm
                  && goal->width_min_nm + change > 0
                  && goal->width_max_nm + change <= INT32_MAX);
}

static void refuse(CpFieldWidth *width, const CpCalcResult *result)
{
    width->state = CP_FIELD_WIDTH_NOT_CHECKED;
    width->reason = result->reason;
    width->subject = result->subject;
}

bool cp_field_width(const CpFieldTrace *trace, const CpFieldGoal *goal,
                    CpFieldWork *work, CpFieldWidth *width)
{
    static const CpFieldWidth empty = {.state = CP_FIELD_WIDTH_NOT_CHECKED};
    if (width == NULL) {
        return false;
    }
    *width = empty;
    if (!is_usable(trace, goal, work)) {
        width->reason = CP_CALC_REASON_INVALID_INPUT;
        width->subject = "target of the trace width";
        return false;
    }
    Search search = {.trace = *trace, .work = work, .part = VALUE,
                     .aim = goal->impedance};
    search.bounds.unit = CP_CALC_OHM;
    search.bounds.has_min = true;
    search.bounds.has_max = true;
    search.bounds.min = goal->impedance * (1.0 - goal->tolerance);
    search.bounds.max = goal->impedance * (1.0 + goal->tolerance);
    Point narrow = {0.0, 0.0, false, false};
    Point wide = {0.0, 0.0, false, false};
    double target = 0.0;
    if (!find_target(&search, goal, &narrow, &wide, &target)) {
        width->line = search.line;
        refuse(width, &search.line.impedance);
        return false;
    }
    solve(&search, target);
    width->line = search.line;
    width->width_nm = (int32_t)target;
    refuse(width, &search.line.impedance);
    const CpCalcVerdict verdict = cp_calc_judge(&width->line.impedance,
                                                &search.bounds);
    if (verdict == CP_CALC_VERDICT_FAIL) {
        width->state = CP_FIELD_WIDTH_NONE;
    }
    if (verdict != CP_CALC_VERDICT_PASS) {
        return false;
    }
    width->low_nm = find_last(&search, HIGH, width, narrow);
    width->high_nm = find_last(&search, LOW, width, wide);
    width->state = CP_FIELD_WIDTH_FOUND;
    return true;
}
