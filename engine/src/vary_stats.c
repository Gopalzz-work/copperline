#include "vary.h"
#include <math.h>
#include "text.h"

/* Summary */

static void sort(double *values, size_t count)
{
    for (size_t i = 1U; i < count; ++i) {
        const double value = values[i];
        size_t at = i;
        while (at > 0U && values[at - 1U] > value) {
            values[at] = values[at - 1U];
            at--;
        }
        values[at] = value;
    }
}

/* The mean and the deviation of the distances from the minimum. */
static void find_spread(const double *values, CpVarySummary *out)
{
    double mean = 0.0;
    double squares = 0.0;
    for (size_t i = 0U; i < out->count; ++i) {
        const double distance = values[i] - out->min;
        const double step = distance - mean;
        mean += step / (double)(i + 1U);
        squares += step * (distance - mean);
    }
    out->mean = fmin(out->min + mean, out->max);
    out->deviation = out->count > 1U
        ? sqrt(squares / (double)(out->count - 1U)) : 0.0;
}

static void find_percentiles(const double *values, CpVarySummary *out)
{
    static const size_t percents[CP_VARY_PERCENTILES] = {1U, 5U, 50U, 95U, 99U};
    for (size_t i = 0U; i < (size_t)CP_VARY_PERCENTILES; ++i) {
        const size_t position = percents[i] * (out->count - 1U);
        const size_t rank = position / 100U;
        const double part = (double)(position % 100U) / 100.0;
        const double low = values[rank];
        const double high = part > 0.0 ? values[rank + 1U] : low;
        out->percentiles[i] = fmin(low + part * (high - low), high);
    }
}

static void find_bins(const double *values, CpVarySummary *out)
{
    const double width = out->max - out->min;
    const size_t last = (size_t)CP_VARY_BINS - 1U;
    for (size_t i = 0U; i < out->count; ++i) {
        size_t bin = 0U;
        if (width > 0.0) {
            bin = (size_t)((values[i] - out->min) * (double)CP_VARY_BINS
                           / width);
        }
        out->bins[bin < last ? bin : last]++;
    }
}

bool cp_vary_summarize(double *values, size_t count, CpVarySummary *out)
{
    if (out == NULL) {
        return false;
    }
    cp_zero_bytes(out, sizeof *out);
    if (values == NULL || count == 0U || count > (size_t)CP_VARY_MAX_RUNS) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (!isfinite(values[i])) {
            return false;
        }
    }
    sort(values, count);
    /* No quantity is near this distance. Below it, no step has an overflow. */
    if (!(values[count - 1U] - values[0] < 1e150)) {
        return false;
    }
    out->count = count;
    out->min = values[0];
    out->max = values[count - 1U];
    find_spread(values, out);
    find_percentiles(values, out);
    find_bins(values, out);
    return true;
}

/* Interval */

enum { MILLION = 1000000 };

/* The probability of at most passed of count, where passed is below
 * count * share. The first term is the largest one, and each next term is the
 * one before multiplied by a factor below 1. The logarithm of the first term
 * keeps it exact where the power of a small number has no double. */
static double lower_tail(size_t passed, size_t count, double share) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double other = 1.0 - share;
    double log_term = (double)passed * log(share)
        + (double)(count - passed) * log1p(-share);
    for (size_t i = 1U; i <= passed; ++i) {
        log_term += log((double)(count - passed + i) / (double)i);
    }
    double term = exp(log_term);
    double sum = term;
    for (size_t i = passed; i > 0U; --i) {
        term *= (double)i * other / ((double)(count - i + 1U) * share);
        sum += term;
    }
    return sum;
}

/* The upper end in millionths: the smallest share for which at most passed of
 * count has a probability of 2.5 percent or less. At the share passed / count,
 * the probability is a half or more. The sum has a small rounding error, which
 * must not move an end that is exactly at a millionth. */
static size_t upper_end(size_t passed, size_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const double most = 0.025 * (1.0 + 1e-11);
    if (passed == count) {
        return (size_t)MILLION;
    }
    size_t low = passed * (size_t)MILLION / count;
    size_t high = (size_t)MILLION;
    while (high - low > 1U) {
        const size_t middle = low + (high - low) / 2U;
        const double share = (double)middle / (double)MILLION;
        if (lower_tail(passed, count, share) > most) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return high;
}

bool cp_vary_interval(size_t passed, size_t count, CpVaryInterval *out) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (out == NULL) {
        return false;
    }
    out->low = 0.0;
    out->high = 0.0;
    if (count == 0U || count > (size_t)CP_VARY_MAX_RUNS || passed > count) {
        return false;
    }
    /* The low end for the passed samples is the mirror image of the high end
     * for the other samples. */
    const size_t low = (size_t)MILLION - upper_end(count - passed, count);
    out->low = (double)low / (double)MILLION;
    out->high = (double)upper_end(passed, count) / (double)MILLION;
    return true;
}
