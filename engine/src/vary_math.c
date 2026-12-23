#include "vary.h"
#include <math.h>
#include "text.h"

/* Random numbers */

const char cp_vary_generator[] = "splitmix64-counter-1";

/* The finalizer of SplitMix64 (Steele, Lea and Flood, 2014). It gives a
 * different result for each argument. */
static uint64_t mix(uint64_t value)
{
    uint64_t z = value + UINT64_C(0x9e3779b97f4a7c15);
    z = (z ^ (z >> 30U)) * UINT64_C(0xbf58476d1ce4e5b9);
    z = (z ^ (z >> 27U)) * UINT64_C(0x94d049bb133111eb);
    return z ^ (z >> 31U);
}

/* splitmix64-counter-1, with sample and parameter from 0:
 *   m(x) = the result of SplitMix64 for the state x
 *   h = m(m(m(seed) xor sample) xor parameter)
 *   number = (floor(h / 2^12) + 0.5) / 2^52
 * Each step mixes the earlier ones before it takes the next argument, so an
 * exchange or a sum of the arguments gives another number. Two parameters of
 * one sample never have the same h. The number uses 52 bits: a half more than
 * a number of 53 bits is not always a double, and the largest one would round
 * to 1. */
double cp_vary_random(uint64_t seed, size_t sample, size_t parameter) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint64_t h = mix(mix(mix(seed) ^ (uint64_t)sample)
                           ^ (uint64_t)parameter);
    return ((double)(h >> 12U) + 0.5) / 4503599627370496.0;
}

/* Normal distribution */

double cp_vary_normal_cdf(double z)
{
    static const double root_half = 0.70710678118654752440;
    return 0.5 * erfc(-z * root_half);
}

/* A quotient of two polynomials of degree 7. The lowest power is first. */
typedef struct {
    double over[8];
    double under[8];
} Quotient;

static double evaluate(const Quotient *q, double x)
{
    double over = q->over[7];
    double under = q->under[7];
    for (size_t i = 7U; i > 0U; --i) {
        over = over * x + q->over[i - 1U];
        under = under * x + q->under[i - 1U];
    }
    return over / under;
}

/* Algorithm AS 241, PPND16: M. J. Wichura, "The Percentage Points of the
 * Normal Distribution", Applied Statistics 37 (1988), pages 477 to 484. This
 * code is written from the formulas of the article. Its relative error is
 * about 1e-16. */
static const Quotient centre = {
    {3.3871328727963666080e0, 1.3314166789178437745e2,
     1.9715909503065514427e3, 1.3731693765509461125e4,
     4.5921953931549871457e4, 6.7265770927008700853e4,
     3.3430575583588128105e4, 2.5090809287301226727e3},
    {1.0, 4.2313330701600911252e1,
     6.8718700749205790830e2, 5.3941960214247511077e3,
     2.1213794301586595867e4, 3.9307895800092710610e4,
     2.8729085735721942674e4, 5.2264952788528545610e3}};
static const Quotient near_tail = {
    {1.42343711074968357734e0, 4.63033784615654529590e0,
     5.76949722146069140550e0, 3.64784832476320460504e0,
     1.27045825245236838258e0, 2.41780725177450611770e-1,
     2.27238449892691845833e-2, 7.74545014278341407640e-4},
    {1.0, 2.05319162663775882187e0,
     1.67638483018380384940e0, 6.89767334985100004550e-1,
     1.48103976427480074590e-1, 1.51986665636164571966e-2,
     5.47593808499534494600e-4, 1.05075007164441684324e-9}};
static const Quotient far_tail = {
    {6.65790464350110377720e0, 5.46378491116411436990e0,
     1.78482653991729133580e0, 2.96560571828504891230e-1,
     2.65321895265761230930e-2, 1.24266094738807843860e-3,
     2.71155556874348757815e-5, 2.01033439929228813265e-7},
    {1.0, 5.99832206555887937690e-1,
     1.36929880922735805310e-1, 1.48753612908506148525e-2,
     7.86869131145613259100e-4, 1.84631831751005468180e-5,
     1.42151175831644588870e-7, 2.04426310338993978564e-15}};

double cp_vary_normal_quantile(double probability)
{
    if (!(probability > 0.0)) {
        return -HUGE_VAL;
    }
    if (probability >= 1.0) {
        return HUGE_VAL;
    }
    const double distance = probability - 0.5;
    if (fabs(distance) <= 0.425) {
        return distance * evaluate(&centre, 0.180625 - distance * distance);
    }
    const double tail = distance < 0.0 ? probability : 1.0 - probability;
    const double depth = sqrt(-log(tail));
    const double size = depth <= 5.0 ? evaluate(&near_tail, depth - 1.6)
                                     : evaluate(&far_tail, depth - 5.0);
    return distance < 0.0 ? -size : size;
}

/* Correlation */

static bool read_pairs(const CpVaryPair *pairs, size_t pair_count,
                       CpVaryFactor *matrix)
{
    for (size_t i = 0U; i < pair_count; ++i) {
        const CpVaryPair *p = &pairs[i];
        if (p->first >= matrix->count || p->second >= matrix->count
            || p->first == p->second || !(fabs(p->coefficient) < 1.0)
            || fabs(matrix->rows[p->first][p->second]) > 0.0) {
            return false;
        }
        matrix->rows[p->first][p->second] = p->coefficient;
        matrix->rows[p->second][p->first] = p->coefficient;
    }
    return true;
}

/* One row of the Cholesky factor in the place of the row of the matrix. The
 * rows above it are complete. The pivot is the part of the variance that the
 * parameters before do not give. */
static bool factor_row(CpVaryFactor *f, size_t row)
{
    static const double least_pivot = 1e-9;
    double *own = f->rows[row];
    double pivot = own[row];
    for (size_t k = 0U; k < row; ++k) {
        const double *above = f->rows[k];
        double value = own[k];
        for (size_t j = 0U; j < k; ++j) {
            value -= own[j] * above[j];
        }
        own[k] = value / above[k];
        pivot -= own[k] * own[k];
    }
    if (!(pivot > least_pivot)) {
        return false;
    }
    own[row] = sqrt(pivot);
    for (size_t k = row + 1U; k < f->count; ++k) {
        own[k] = 0.0;
    }
    return true;
}

bool cp_vary_factor(const CpVaryPair *pairs, size_t pair_count, size_t count, // NOLINT(bugprone-easily-swappable-parameters)
                    CpVaryFactor *factor)
{
    if (factor == NULL) {
        return false;
    }
    cp_zero_bytes(factor, sizeof *factor);
    if (count == 0U || count > (size_t)CP_VARY_MAX_PARAMETERS
        || pair_count > (size_t)CP_VARY_MAX_PAIRS
        || (pairs == NULL && pair_count > 0U)) {
        return false;
    }
    factor->count = count;
    for (size_t i = 0U; i < count; ++i) {
        factor->rows[i][i] = 1.0;
    }
    bool ok = read_pairs(pairs, pair_count, factor);
    for (size_t i = 0U; ok && i < count; ++i) {
        ok = factor_row(factor, i);
    }
    if (!ok) {
        cp_zero_bytes(factor, sizeof *factor);
    }
    return ok;
}

/* Samples. All quantities of a parameter have the same unit, so the
 * calculation uses millionths of it. */

/* A probability and 1 less the probability. Each one keeps its precision when
 * the other one is near 1. */
typedef struct {
    double below;
    double above;
} Share;

static bool in_range(const CpQuantity *value, const CpVaryParameter *p)
{
    return (bool)(value->unit == p->nominal.unit
                  && value->value_micro >= p->min.value_micro
                  && value->value_micro <= p->max.value_micro);
}

static bool parameter_ok(const CpVaryParameter *p)
{
    /* The difference of two values and its double are inside int64_t. */
    static const int64_t most = INT64_C(4000000000000000000);
    CpDimension dimension = CP_DIM_NONE;
    if (!cp_unit_dimension(p->nominal.unit, &dimension)
        || p->min.unit != p->nominal.unit || p->max.unit != p->nominal.unit
        || p->min.value_micro < -most || p->max.value_micro > most
        || p->min.value_micro >= p->max.value_micro
        || !in_range(&p->nominal, p)) {
        return false;
    }
    if (p->kind == CP_VARY_UNIFORM) {
        return true;
    }
    const int64_t width = p->max.value_micro - p->min.value_micro;
    return (bool)(p->kind == CP_VARY_NORMAL && in_range(&p->mean, p)
                  && p->deviation.unit == p->nominal.unit
                  && p->deviation.value_micro > 0
                  && p->deviation.value_micro >= width / 1000
                  && p->deviation.value_micro / 10 <= width);
}

/* The quantile of the distribution without the part outside the bounds, as a
 * distance from the mean. The mean is inside the bounds, so the lost part of
 * each side is at most a half. The calculation starts from the nearer end, and
 * the upper end is the mirror image of the lower one. */
static double truncated(const CpVaryParameter *p, Share share)
{
    const double deviation = (double)p->deviation.value_micro;
    const double low = (double)(p->min.value_micro - p->mean.value_micro);
    const double high = (double)(p->max.value_micro - p->mean.value_micro);
    const double lost_low = cp_vary_normal_cdf(low / deviation);
    const double lost_high = cp_vary_normal_cdf(-high / deviation);
    const double kept = 1.0 - lost_low - lost_high;
    const double below = lost_low + share.below * kept;
    const double z = below <= 0.5
        ? cp_vary_normal_quantile(below)
        : -cp_vary_normal_quantile(lost_high + share.above * kept);
    return fmin(fmax(deviation * z, low), high);
}

static int64_t inverse(const CpVaryParameter *p, Share share)
{
    const int64_t width = p->max.value_micro - p->min.value_micro;
    const int64_t value = p->kind == CP_VARY_UNIFORM
        ? p->min.value_micro + (int64_t)round(share.below * (double)width)
        : p->mean.value_micro + (int64_t)round(truncated(p, share));
    if (value < p->min.value_micro) {
        return p->min.value_micro;
    }
    return value > p->max.value_micro ? p->max.value_micro : value;
}

static bool study_ok(const CpVaryStudy *study, const CpVaryFactor *factor)
{
    if (study->parameter_count == 0U
        || study->parameter_count > (size_t)CP_VARY_MAX_PARAMETERS
        || factor->count != study->parameter_count) {
        return false;
    }
    for (size_t i = 0U; i < study->parameter_count; ++i) {
        if (!parameter_ok(&study->parameters[i])) {
            return false;
        }
    }
    return true;
}

bool cp_vary_sample(const CpVaryStudy *study, const CpVaryFactor *factor,
                    size_t sample, CpQuantity values[CP_VARY_MAX_PARAMETERS])
{
    double normals[CP_VARY_MAX_PARAMETERS] = {0.0};
    if (study == NULL || factor == NULL || values == NULL
        || sample >= (size_t)CP_VARY_MAX_RUNS || !study_ok(study, factor)) {
        return false;
    }
    for (size_t i = 0U; i < study->parameter_count; ++i) {
        normals[i] = cp_vary_normal_quantile(
            cp_vary_random(study->seed, sample, i));
    }
    for (size_t i = 0U; i < study->parameter_count; ++i) {
        const CpVaryParameter *p = &study->parameters[i];
        double score = 0.0;
        for (size_t k = 0U; k <= i; ++k) {
            score += factor->rows[i][k] * normals[k];
        }
        if (!isfinite(score)) {
            return false;
        }
        const Share share = {cp_vary_normal_cdf(score),
                             cp_vary_normal_cdf(-score)};
        values[i].value_micro = inverse(p, share);
        values[i].unit = p->nominal.unit;
    }
    return true;
}
