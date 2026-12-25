#include "measure_work.h"

/* The worst value of several objects, with the errors of all of them.
 *
 * The object with the worst value is not always the one with the worst limit: a second object with a
 * better value and a larger error can be worse. So this keeps the limits of the smallest and of the
 * largest value of all objects, and each rule that compares objects uses it. */

static int64_t smaller(int64_t one, int64_t two)
{
    return one < two ? one : two;
}

static int64_t larger(int64_t one, int64_t two)
{
    return one > two ? one : two;
}

void cp_measure_spread_range(CpMeasureSpread *spread, CpMeasureRange range)
{
    const int64_t low = range.low - range.error;
    const int64_t high = range.high + range.error;
    if (!spread->found) {
        const CpMeasureSpread first = {true, range.low, range.high, {low, high}, {low, high}};
        *spread = first;
        return;
    }
    spread->low = smaller(spread->low, range.low);
    spread->high = larger(spread->high, range.high);
    spread->smallest[0] = smaller(spread->smallest[0], low);
    spread->smallest[1] = smaller(spread->smallest[1], high);
    spread->largest[0] = larger(spread->largest[0], low);
    spread->largest[1] = larger(spread->largest[1], high);
}

void cp_measure_spread_add(CpMeasureSpread *spread, int64_t value, int64_t error)
{
    const CpMeasureRange range = {value, value, error};
    cp_measure_spread_range(spread, range);
}

/* The value with the larger distance to its two limits. */
static CpMeasureRange around(int64_t value, const int64_t limits[2])
{
    const CpMeasureRange range = {value, value, larger(value - limits[0], limits[1] - value)};
    return range;
}

CpMeasureRange cp_measure_spread_smallest(const CpMeasureSpread *spread)
{
    return around(spread->low, spread->smallest);
}

CpMeasureRange cp_measure_spread_largest(const CpMeasureSpread *spread)
{
    return around(spread->high, spread->largest);
}

CpMeasureRange cp_measure_spread_both(const CpMeasureSpread *spread)
{
    const CpMeasureRange range = {spread->low, spread->high,
                                  larger(around(spread->low, spread->smallest).error,
                                         around(spread->high, spread->largest).error)};
    return range;
}
