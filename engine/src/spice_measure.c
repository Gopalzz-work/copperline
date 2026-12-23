#include "spice_raw.h"
#include <math.h>

/* The relative error that a time or a frequency at the end of the analysis can
 * have. ngspice adds steps, so the last one is not exact. */
static const double tolerance = 1e-6;

typedef struct {
    double x;
    double y;
} Point;

/* The last crossing, and the index of the first point after it. */
typedef struct {
    Point at;
    size_t next;
} Cursor;

static bool is_ac(CpBenchFunction function)
{
    return (bool)(function == CP_BENCH_AMPLITUDE_AT
                  || function == CP_BENCH_CROSSING_FREQUENCY);
}

static Point point_at(const CpSpiceWave *w, size_t index)
{
    const Point p = {w->x[index], w->y[index]};
    return p;
}

/* Interpolation */

/* An amplitude is a straight line between two points on scales with
 * logarithms, for example -20 dB for each decade. */
static bool use_logarithms(const Point *a, const Point *b, bool ac)
{
    return (bool)(ac && a->x > 0.0 && b->x > a->x && a->y > 0.0 && b->y > 0.0);
}

static double interpolate(const Point *a, const Point *b, double x, bool ac)
{
    if (b->x <= a->x || x >= b->x) {
        return b->y;
    }
    if (x <= a->x) {
        return a->y;
    }
    if (use_logarithms(a, b, ac)) {
        return a->y * pow(b->y / a->y, log(x / a->x) / log(b->x / a->x));
    }
    return a->y + (b->y - a->y) * ((x - a->x) / (b->x - a->x));
}

/* The x between two points at which y is the level. */
static double solve(const Point *a, const Point *b, double level, bool ac)
{
    if (b->x <= a->x || a->y == level) {
        return a->x;
    }
    if (use_logarithms(a, b, ac) && level > 0.0) {
        return a->x * pow(b->x / a->x, log(level / a->y) / log(b->y / a->y));
    }
    return a->x + (b->x - a->x) * ((level - a->y) / (b->y - a->y));
}

/* The value at x, and the index of the first point after x. */
static Cursor locate(const CpSpiceWave *w, double x, bool ac)
{
    Cursor c = {{x, w->y[0]}, 0U};
    while (c.next < w->count && w->x[c.next] <= x) {
        c.next++;
    }
    if (c.next == 0U) {
        return c;
    }
    const Point before = point_at(w, c.next - 1U);
    c.at.y = before.y;
    if (c.next < w->count) {
        const Point after = point_at(w, c.next);
        c.at.y = interpolate(&before, &after, x, ac);
    }
    return c;
}

/* Events */

static bool crosses(double from, double to, double level, bool rising) // NOLINT(bugprone-easily-swappable-parameters)
{
    return rising ? (bool)((from < level && to >= level)
                           || (from == level && to > level))
                  : (bool)((from > level && to <= level)
                           || (from == level && to < level));
}

/* Move the cursor to the next crossing before stop. */
static bool find_crossing(const CpSpiceWave *w, const CpSpiceMeasure *m,
                          double level, Cursor *c)
{
    const bool ac = is_ac(m->function);
    while (c->next < w->count && c->at.x <= m->stop) {
        const Point next = point_at(w, c->next);
        if (crosses(c->at.y, next.y, level, m->rising)) {
            c->at.x = solve(&c->at, &next, level, ac);
            c->at.y = level;
            return (bool)(c->at.x <= m->stop * (1.0 + tolerance));
        }
        c->at = next;
        c->next++;
    }
    return false;
}

static CpMeasureStatus measure_time(const CpSpiceWave *w,
                                    const CpSpiceMeasure *m, double *value)
{
    Cursor c = locate(w, m->start, false);
    if (!find_crossing(w, m, m->level, &c)) {
        /* The time between two events did not start without the first one. */
        *value = m->function == CP_BENCH_TIME_TO ? m->stop - m->start : 0.0;
        return CP_MEASURE_NO_EVENT;
    }
    if (m->function == CP_BENCH_TIME_TO) {
        *value = c.at.x - m->start;
        return CP_MEASURE_OK;
    }
    const double first = c.at.x;
    if (!find_crossing(w, m, m->to_level, &c)) {
        *value = m->stop - first;
        return CP_MEASURE_NO_EVENT;
    }
    *value = c.at.x - first;
    return CP_MEASURE_OK;
}

static CpMeasureStatus measure_frequency(const CpSpiceWave *w,
                                         const CpSpiceMeasure *m,
                                         double *value)
{
    if (m->function == CP_BENCH_AMPLITUDE_AT) {
        if (m->at < w->x[0] * (1.0 - tolerance)
            || m->at > w->x[w->count - 1U] * (1.0 + tolerance)) {
            return CP_MEASURE_INVALID;
        }
        *value = locate(w, m->at, true).at.y;
        return CP_MEASURE_OK;
    }
    Cursor c = locate(w, w->x[0], true);
    *value = 0.0;
    if (!find_crossing(w, m, m->level, &c)) {
        return CP_MEASURE_NO_EVENT;
    }
    *value = c.at.x;
    return CP_MEASURE_OK;
}

/* Windows */

typedef struct {
    double min;
    double max;
    double area;
    Point last;
} Window;

static void extend(Window *window, Point next)
{
    window->min = fmin(window->min, next.y);
    window->max = fmax(window->max, next.y);
    window->area += (next.x - window->last.x)
        * (window->last.y * 0.5 + next.y * 0.5);
    window->last = next;
}

static CpMeasureStatus measure_window(const CpSpiceWave *w,
                                      const CpSpiceMeasure *m, double *value)
{
    const Cursor first = locate(w, m->start, false);
    const Cursor last = locate(w, m->stop, false);
    Window window = {first.at.y, first.at.y, 0.0, first.at};
    for (size_t i = first.next; i < last.next; ++i) {
        extend(&window, point_at(w, i));
    }
    extend(&window, last.at);
    switch (m->function) {
    case CP_BENCH_FINAL:
        *value = last.at.y;
        return CP_MEASURE_OK;
    case CP_BENCH_MIN:
        *value = window.min;
        return CP_MEASURE_OK;
    case CP_BENCH_MAX:
        *value = window.max;
        return CP_MEASURE_OK;
    case CP_BENCH_PEAK_TO_PEAK:
        *value = window.max - window.min;
        return CP_MEASURE_OK;
    case CP_BENCH_AVERAGE:
        *value = window.area / (m->stop - m->start);
        return m->stop > m->start ? CP_MEASURE_OK : CP_MEASURE_INVALID;
    default:
        return CP_MEASURE_INVALID;
    }
}

static bool is_usable(const CpSpiceWave *w, const CpSpiceMeasure *m)
{
    return (bool)(w->count > 0U && w->count <= (size_t)CP_RAW_MAX_POINTS
                  && isfinite(m->level) && isfinite(m->to_level)
                  && isfinite(m->at) && isfinite(m->start)
                  && isfinite(m->stop));
}

static CpMeasureStatus measure(const CpSpiceWave *w, const CpSpiceMeasure *m,
                               double *value)
{
    if (m->function == CP_BENCH_VALUE) {
        *value = w->y[0];
        return w->count == 1U ? CP_MEASURE_OK : CP_MEASURE_INVALID;
    }
    if (m->stop <= 0.0) {
        return CP_MEASURE_INVALID;
    }
    if (w->x[w->count - 1U] < m->stop * (1.0 - tolerance)) {
        return CP_MEASURE_SHORT;
    }
    if (is_ac(m->function)) {
        return measure_frequency(w, m, value);
    }
    if (m->start < w->x[0] || m->start > m->stop) {
        return CP_MEASURE_INVALID;
    }
    return m->function == CP_BENCH_TIME_TO
            || m->function == CP_BENCH_TIME_BETWEEN
        ? measure_time(w, m, value) : measure_window(w, m, value);
}

CpMeasureStatus cp_spice_measure(const CpSpiceWave *wave,
                                 const CpSpiceMeasure *m, double *value)
{
    if (wave == NULL || m == NULL || value == NULL) {
        return CP_MEASURE_INVALID;
    }
    *value = 0.0;
    if (!is_usable(wave, m)) {
        return CP_MEASURE_INVALID;
    }
    const CpMeasureStatus status = measure(wave, m, value);
    if (!isfinite(*value)) {
        *value = 0.0;
        return CP_MEASURE_INVALID;
    }
    return status;
}
