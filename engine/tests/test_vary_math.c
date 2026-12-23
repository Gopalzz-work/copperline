#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/text.h"
#include "../src/vary.h"

/* The fixed numbers in this file are from a separate calculation with 60
 * digits. It has its own code for the generator, finds each quantile by a
 * bisection of erfc, and each interval by a bisection of the incomplete beta
 * function. */
enum { POOL_SEEDS = 10, POOL = POOL_SEEDS * CP_VARY_MAX_RUNS };

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpVaryStudy study; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpVaryFactor factor; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static double pool[2][POOL]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpVaryRun run; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpVaryRun again; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpVaryEarlier earlier; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static size_t accepted; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char text[CP_VARY_CSV_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char other[CP_VARY_CSV_CAP + 1]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, unsigned long long detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %llu\n", label, detail) < 0) {
            failures++;
        }
    }
}

static bool near_to(double value, double expected, double relative) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(fabs(value - expected) <= fabs(expected) * relative);
}

/* Random numbers */

static void test_random_values(void)
{
    static const struct {
        uint64_t seed;
        size_t sample;
        size_t parameter;
        double steps;
    } fixed[] = {
        {UINT64_C(0), 0U, 0U, 624691647844299.0},
        {UINT64_C(42), 0U, 0U, 1742777206276615.0},
        {UINT64_C(42), 0U, 1U, 3210775319339585.0},
        {UINT64_C(42), 1U, 0U, 2599143516910939.0},
        {UINT64_C(43), 0U, 0U, 2739349873415663.0},
        {UINT64_C(9007199254740991), 999U, 15U, 1126140293015672.0}};
    for (size_t i = 0U; i < sizeof fixed / sizeof fixed[0]; ++i) {
        const double value = cp_vary_random(fixed[i].seed, fixed[i].sample,
                                            fixed[i].parameter);
        check((bool)(fabs(value * 4503599627370496.0 - fixed[i].steps - 0.5)
                     < 0.25), "fixed random number", i);
    }
}

/* All seeds, samples and parameters from 0 to 7: this set has each exchange of
 * two arguments, and many arguments with an equal sum. */
static void test_random_distinct(void)
{
    static double seen[512];
    for (size_t i = 0U; i < 512U; ++i) {
        seen[i] = cp_vary_random((uint64_t)(i / 64U), i / 8U % 8U, i % 8U);
        check((bool)(seen[i] > 0.0 && seen[i] < 1.0), "random range", i);
        for (size_t k = 0U; k < i; ++k) {
            check((bool)(fabs(seen[i] - seen[k]) > 0.0), "random distinct", i);
        }
    }
}

static double chi_square(const unsigned *counts, size_t bins, double expected) // NOLINT(bugprone-easily-swappable-parameters)
{
    double sum = 0.0;
    for (size_t i = 0U; i < bins; ++i) {
        const double excess = (double)counts[i] - expected;
        sum += excess * excess / expected;
    }
    return sum;
}

/* 20 bins of one parameter, and 16 cells of two numbers that are neighbours.
 * A good generator is above these bounds in less than 1 of 10^5 tests, and the
 * seeds are fixed. */
static void check_uniform(uint64_t seed, size_t p) // NOLINT(bugprone-easily-swappable-parameters)
{
    unsigned bins[20] = {0U};
    unsigned across[16] = {0U};
    unsigned along[16] = {0U};
    for (size_t i = 0U; i < 1000U; ++i) {
        const double value = cp_vary_random(seed, i, p);
        const size_t row = (size_t)(value * 4.0) * 4U;
        bins[(size_t)(value * 20.0)]++;
        across[row + (size_t)(cp_vary_random(seed, i, p + 1U) * 4.0)]++;
        along[row + (size_t)(cp_vary_random(seed, i + 1U, p) * 4.0)]++;
    }
    check((bool)(chi_square(bins, 20U, 50.0) < 55.0), "20 bins", seed);
    check((bool)(chi_square(across, 16U, 62.5) < 50.0), "two parameters", seed);
    check((bool)(chi_square(along, 16U, 62.5) < 50.0), "two samples", seed);
}

static void test_random_uniform(void)
{
    for (uint64_t seed = 0U; seed < 20U; ++seed) {
        for (size_t p = 0U; p < 16U; p += 5U) {
            check_uniform(seed, p);
        }
    }
}

/* Normal distribution */

static void test_quantile(void)
{
    static const double fixed[][2] = {
        {0.500001, 2.5066282747057051991e-6}, {0.6, 2.5334710313579974132e-1},
        {0.75, 6.744897501960817432e-1}, {0.9, 1.2815515655446005935},
        {0.925, 1.4395314709384562291}, {0.9250001, 1.4395321773759004884},
        {0.975, 1.9599639845400538556}, {0.999, 3.0902323061678132778},
        {0.999999, 4.7534243088170877657}, {0.075, -1.4395314709384559349},
        {0.0749999, -1.4395321773759005864}, {0.025, -1.9599639845400542118},
        {1e-3, -3.0902323061678135354}, {1e-9, -5.9978070150076868614},
        {1.4e-11, -6.6567230915181836356}, {1.3e-11, -6.6676114565107408347},
        {1e-20, -9.2623400897984075796}, {1e-100, -2.1273453560965324294e+1},
        {1e-300, -3.7047096299361199237e+1}};
    for (size_t i = 0U; i < sizeof fixed / sizeof fixed[0]; ++i) {
        check(near_to(cp_vary_normal_quantile(fixed[i][0]), fixed[i][1], 1e-13),
              "quantile", i);
    }
    check((bool)(fabs(cp_vary_normal_quantile(0.5)) <= 0.0), "median", 0U);
    check((bool)(cp_vary_normal_quantile(0.0) < -1e300
                 && cp_vary_normal_quantile(1.0) > 1e300), "no quantile", 0U);
    double before = -HUGE_VAL;
    for (int i = 1; i < 4000; ++i) {
        const double p = i < 2000 ? exp((double)(i - 2000) / 3.0) / 2.0
                                  : (double)i / 4000.0;
        const double z = cp_vary_normal_quantile(p);
        check((bool)(z > before), "quantile order", (unsigned long long)i);
        check(near_to(cp_vary_normal_cdf(z), p, 1e-11), "quantile inverse",
              (unsigned long long)i);
        before = z;
    }
}

static void test_cdf(void)
{
    static const double fixed[][2] = {
        {-35.0, 1.124910706472406244e-268}, {-10.0, 7.619853024160526066e-24},
        {-3.0, 1.3498980316300945267e-3}, {-1.0, 1.5865525393145705141e-1},
        {0.0, 0.5}, {0.5, 6.9146246127401310364e-1},
        {1.0, 8.4134474606854294859e-1}, {2.0, 9.772498680518207928e-1},
        {5.0, 9.9999971334842812081e-1}};
    for (size_t i = 0U; i < sizeof fixed / sizeof fixed[0]; ++i) {
        check(near_to(cp_vary_normal_cdf(fixed[i][0]), fixed[i][1], 1e-12),
              "cdf", i);
    }
}

/* Correlation */

static void test_factor(void)
{
    static const CpVaryPair pairs[] = {{0U, 1U, 0.8}, {2U, 0U, -0.5}, {1U, 3U, 0.3}};
    static const double matrix[4][4] = {{1.0, 0.8, -0.5, 0.0},
        {0.8, 1.0, 0.0, 0.3}, {-0.5, 0.0, 1.0, 0.0}, {0.0, 0.3, 0.0, 1.0}};
    check(cp_vary_factor(pairs, 3U, 4U, &factor), "factor", 0U);
    check((bool)(factor.count == 4U && fabs(factor.rows[1][1] - 0.6) < 1e-15),
          "factor of 0.8", 0U);
    for (size_t i = 0U; i < 16U; ++i) {
        const double *left = factor.rows[i / 4U];
        const double *right = factor.rows[i % 4U];
        double sum = 0.0;
        for (size_t k = 0U; k < 4U; ++k) {
            sum += left[k] * right[k];
        }
        check((bool)(fabs(sum - matrix[i / 4U][i % 4U]) < 1e-14), "product", i);
        check((bool)(i % 4U <= i / 4U || fabs(left[i % 4U]) <= 0.0),
              "lower triangle", i);
    }
    check(cp_vary_factor(NULL, 0U, 16U, &factor), "independent", 0U);
    check((bool)(fabs(factor.rows[15][15] - 1.0) <= 0.0
                 && fabs(factor.rows[15][3]) <= 0.0), "identity", 0U);
}

static void test_factor_full(void)
{
    static CpVaryPair pairs[CP_VARY_MAX_PAIRS + 1];
    size_t count = 0U;
    for (size_t i = 0U; i < 16U; ++i) {
        for (size_t k = 0U; k < i; ++k) {
            const CpVaryPair p = {i, k, 0.5};
            pairs[count] = p;
            count++;
        }
    }
    check(cp_vary_factor(pairs, count, 16U, &factor), "all pairs", count);
    check((bool)!cp_vary_factor(pairs, count + 1U, 16U, &factor),
          "too many pairs", 0U);
}

static void test_factor_refused(void)
{
    static const CpVaryPair impossible[] = {
        {0U, 1U, 0.9}, {1U, 2U, 0.9}, {0U, 2U, -0.9}};
    static const CpVaryPair singular[] = {
        {0U, 1U, 0.6}, {0U, 2U, 0.8}, {1U, 2U, 0.0}, {0U, 3U, 0.1}};
    static const CpVaryPair twice[] = {{0U, 1U, 0.5}, {1U, 0U, 0.5}};
    const CpVaryPair single[] = {
        {0U, 1U, 1.0}, {0U, 1U, -1.0}, {0U, 1U, 1.5}, {0U, 1U, (double)NAN},
        {0U, 1U, 0.9999999999}, {1U, 1U, 0.5}, {0U, 3U, 0.5}, {3U, 0U, 0.5}};
    for (size_t i = 0U; i < sizeof single / sizeof single[0]; ++i) {
        check((bool)!cp_vary_factor(&single[i], 1U, 3U, &factor),
              "refused pair", i);
    }
    check((bool)!cp_vary_factor(impossible, 3U, 3U, &factor), "impossible", 0U);
    check((bool)!cp_vary_factor(singular, 4U, 4U, &factor), "singular", 0U);
    check((bool)!cp_vary_factor(twice, 2U, 3U, &factor), "pair twice", 0U);
    check((bool)!cp_vary_factor(NULL, 1U, 3U, &factor), "no pairs", 0U);
    check((bool)!cp_vary_factor(NULL, 0U, 0U, &factor), "no parameter", 0U);
    check((bool)!cp_vary_factor(NULL, 0U, 17U, &factor), "17 parameters", 0U);
    check((bool)!cp_vary_factor(NULL, 0U, 3U, NULL), "no factor", 0U);
}

/* Samples */

static CpQuantity kohm(int64_t micro)
{
    const CpQuantity q = {micro, CP_UNIT_KOHM};
    return q;
}

/* A deviation of 0 is for a uniform distribution. */
static void add_parameter(int64_t min, int64_t max, int64_t mean, // NOLINT(bugprone-easily-swappable-parameters)
                          int64_t deviation)
{
    CpVaryParameter *p = &study.parameters[study.parameter_count];
    study.parameter_count++;
    p->component[0] = 'R';
    p->component[1] = (char)('A' + (int)study.parameter_count);
    p->min = kohm(min);
    p->max = kohm(max);
    p->nominal = kohm(min + (max - min) / 2);
    p->kind = deviation > 0 ? CP_VARY_NORMAL : CP_VARY_UNIFORM;
    p->mean = kohm(mean);
    p->deviation = kohm(deviation);
}

static void start_study(uint64_t seed)
{
    cp_zero_bytes(&study, sizeof study);
    study.seed = seed;
    study.runs = CP_VARY_MAX_RUNS;
}

static void five_parameters(void)
{
    start_study(UINT64_C(42));
    add_parameter(9900000, 10100000, 0, 0);
    add_parameter(9900000, 10100000, 10000000, 40000);
    add_parameter(1000000, 9000000, 1000000, 8000);
    add_parameter(1000000, 9000000, 8999000, 80000000);
    add_parameter(-5000000, 3000000, 2999999, 3000000);
}

/* A tie of the rounding can fall to the other side with another compiler. */
static void check_sample(size_t sample, const int64_t expected[5])
{
    CpQuantity values[CP_VARY_MAX_PARAMETERS];
    if (!cp_vary_sample(&study, &factor, sample, values)) {
        check(false, "sample", sample);
        return;
    }
    for (size_t i = 0U; i < 5U; ++i) {
        const int64_t excess = values[i].value_micro - expected[i];
        check((bool)(values[i].unit == CP_UNIT_KOHM && excess <= 1
                     && excess >= -1), "fixed sample", sample * 10U + i);
    }
}

static void test_fixed_samples(void)
{
    static const size_t samples[4] = {0U, 1U, 2U, 999U};
    static const int64_t independent[4][5] = {
        {9977395, 10022169, 1011983, 2362540, -3438503},
        {10015425, 9983688, 1015942, 5652702, 1815146},
        {9905092, 10032296, 1001423, 1898387, -609072},
        {10041662, 10046786, 1004375, 7978974, 1556679}};
    static const int64_t correlated[4][5] = {
        {9977395, 10004243, 1011983, 3345725, -4008683},
        {10015425, 9996354, 1015942, 4910826, 171898},
        {9905092, 9957997, 1001423, 3085249, 761120},
        {10041662, 10045298, 1004375, 8545444, 1654776}};
    static const CpVaryPair pairs[] = {
        {0U, 1U, 0.8}, {2U, 4U, -0.5}, {1U, 3U, 0.3}};
    five_parameters();
    check(cp_vary_factor(NULL, 0U, 5U, &factor), "factor", 0U);
    for (size_t i = 0U; i < 4U; ++i) {
        check_sample(samples[i], independent[i]);
    }
    check(cp_vary_factor(pairs, 3U, 5U, &factor), "factor", 1U);
    for (size_t i = 0U; i < 4U; ++i) {
        check_sample(samples[i], correlated[i]);
    }
}

/* A factor of 4 gives scores in the far tails, where a probability near 1 has
 * no precision. Bounds at 500 deviations have no effect, so the value is the
 * score. */
static void test_far_tails(void)
{
    CpQuantity values[CP_VARY_MAX_PARAMETERS];
    double farthest = 0.0;
    start_study(3U);
    add_parameter(0, 1000000000, 500000000, 1000000);
    check(cp_vary_factor(NULL, 0U, 1U, &factor), "factor", 8U);
    factor.rows[0][0] = 4.0;
    for (size_t i = 0U; i < 1000U; ++i) {
        const double score = 4.0 * cp_vary_normal_quantile(
            cp_vary_random(3U, i, 0U));
        check(cp_vary_sample(&study, &factor, i, values), "far tail", i);
        check((bool)(fabs((double)values[0].value_micro - 500000000.0
                          - 1000000.0 * score) <= 1.0), "far tail", i);
        farthest = fmax(farthest, score);
    }
    check((bool)(farthest > 10.0), "far enough", 0U);
}

/* A longer study starts with the same samples, and in an independent study the
 * other parameters have no effect. */
static void test_stable_samples(void)
{
    static CpQuantity first[100][CP_VARY_MAX_PARAMETERS];
    CpQuantity values[CP_VARY_MAX_PARAMETERS];
    five_parameters();
    study.runs = 100U;
    check(cp_vary_factor(NULL, 0U, 5U, &factor), "factor", 2U);
    for (size_t i = 0U; i < 100U; ++i) {
        check(cp_vary_sample(&study, &factor, i, first[i]), "short study", i);
    }
    study.runs = CP_VARY_MAX_RUNS;
    study.parameters[0].min = kohm(5000000);
    study.parameters[2].kind = CP_VARY_UNIFORM;
    study.parameters[4] = study.parameters[3];
    add_parameter(1, 100, 0, 0);
    check(cp_vary_factor(NULL, 0U, 6U, &factor), "factor", 3U);
    for (size_t i = 0U; i < 100U; ++i) {
        check(cp_vary_sample(&study, &factor, i, values), "long study", i);
        check((bool)(values[1].value_micro == first[i][1].value_micro
                     && values[3].value_micro == first[i][3].value_micro),
              "other parameters", i);
    }
}

static bool refused_with(size_t change)
{
    CpQuantity values[CP_VARY_MAX_PARAMETERS];
    size_t sample = 0U;
    five_parameters();
    CpVaryParameter *p = &study.parameters[1];
    switch (change) {
    case 0U: p->mean = kohm(9899999); break;
    case 1U: p->mean = kohm(10100001); break;
    case 2U: p->deviation = kohm(0); break;
    case 3U: p->deviation = kohm(199); break;
    case 4U: p->deviation = kohm(2000010); break;
    case 5U: p->deviation.unit = CP_UNIT_OHM; break;
    case 6U: p->mean.unit = CP_UNIT_OHM; break;
    case 7U: p->min.unit = CP_UNIT_OHM; break;
    case 8U: p->max.unit = CP_UNIT_OHM; break;
    case 9U: p->nominal.unit = CP_UNIT_NONE; break;
    case 10U: p->max = p->min; break;
    case 11U: p->nominal = kohm(9899999); break;
    case 12U: p->nominal = kohm(10100001); break;
    case 13U: p->kind = (CpVaryDistribution)2; break;
    case 14U: p->max = kohm(INT64_MAX); break;
    case 15U: p->min = kohm(INT64_MIN); break;
    case 16U: study.parameter_count = 0U; break;
    case 17U: study.parameter_count = 17U; break;
    case 18U: study.parameter_count = 4U; break;
    case 19U: sample = CP_VARY_MAX_RUNS; break;
    default: return false;
    }
    return (bool)!cp_vary_sample(&study, &factor, sample, values);
}

static void test_refused_samples(void)
{
    CpQuantity values[CP_VARY_MAX_PARAMETERS];
    check(cp_vary_factor(NULL, 0U, 5U, &factor), "factor", 4U);
    for (size_t i = 0U; i < 20U; ++i) {
        check(refused_with(i), "refused sample", i);
    }
    five_parameters();
    check(cp_vary_sample(&study, &factor, 0U, values), "limits", 0U);
    study.parameters[1].deviation = kohm(200);
    check(cp_vary_sample(&study, &factor, 0U, values), "limits", 1U);
    study.parameters[1].deviation = kohm(2000000);
    check(cp_vary_sample(&study, &factor, 0U, values), "limits", 2U);
    check((bool)(!cp_vary_sample(NULL, &factor, 0U, values)
                 && !cp_vary_sample(&study, NULL, 0U, values)
                 && !cp_vary_sample(&study, &factor, 0U, NULL)), "null", 0U);
}

/* The first two parameters of 1000 samples for each of 10 seeds. */
static void fill_pool(size_t label)
{
    CpQuantity values[CP_VARY_MAX_PARAMETERS] = {{0, CP_UNIT_NONE}};
    for (size_t i = 0U; i < (size_t)POOL; ++i) {
        study.seed = (uint64_t)(i / (size_t)CP_VARY_MAX_RUNS);
        check(cp_vary_sample(&study, &factor, i % (size_t)CP_VARY_MAX_RUNS,
                             values), "pool", label);
        for (size_t k = 0U; k < 2U; ++k) {
            const CpVaryParameter *p = &study.parameters[k];
            check((bool)(values[k].value_micro >= p->min.value_micro
                         && values[k].value_micro <= p->max.value_micro),
                  "outside the bounds", label);
            pool[k][i] = (double)values[k].value_micro;
        }
    }
}

typedef struct {
    double mean;
    double deviation;
} Moments;

static Moments pool_moments(size_t index)
{
    Moments m = {0.0, 0.0};
    for (size_t i = 0U; i < (size_t)POOL; ++i) {
        m.mean += pool[index][i] / (double)POOL;
    }
    for (size_t i = 0U; i < (size_t)POOL; ++i) {
        const double excess = pool[index][i] - m.mean;
        m.deviation += excess * excess / (double)POOL;
    }
    m.deviation = sqrt(m.deviation);
    return m;
}

/* The midpoint rule for the density without its part outside the bounds. It
 * uses no function of vary_math.c. weights has the share of 20 equal parts of
 * the range from low to high, which has all of the probability. */
static Moments theory(double low, double high, double mean, double deviation, // NOLINT(bugprone-easily-swappable-parameters)
                      double weights[20])
{
    double sum = 0.0;
    double first = 0.0;
    double second = 0.0;
    for (size_t i = 0U; i < 20U; ++i) {
        weights[i] = 0.0;
    }
    for (size_t i = 0U; i < 20000U; ++i) {
        const double x = low + (high - low) * ((double)i + 0.5) / 20000.0;
        const double z = (x - mean) / deviation;
        const double density = exp(-0.5 * z * z);
        sum += density;
        first += density * (x - mean);
        second += density * (x - mean) * (x - mean);
        weights[i / 1000U] += density;
    }
    for (size_t i = 0U; i < 20U; ++i) {
        weights[i] /= sum;
    }
    first /= sum;
    const Moments m = {mean + first, sqrt(second / sum - first * first)};
    return m;
}

/* Each part of the range must have the number of samples of the theory. With
 * fixed seeds, 5 deviations are a safe bound for a correct distribution. */
static void check_shape(size_t label, double low, double high, // NOLINT(bugprone-easily-swappable-parameters)
                        const double weights[20])
{
    unsigned counts[20] = {0U};
    for (size_t i = 0U; i < (size_t)POOL; ++i) {
        const double part = floor((pool[0][i] - low) * 20.0 / (high - low));
        counts[(size_t)fmin(fmax(part, 0.0), 19.0)]++;
    }
    for (size_t i = 0U; i < 20U; ++i) {
        const double expected = weights[i] * (double)POOL;
        check((bool)(fabs((double)counts[i] - expected)
                     <= 5.0 * sqrt(expected) + 3.0), "shape",
              label * 100U + i);
    }
}

/* The bounds are 1 and 5 kohm. The deviation goes from 1/1000 to 10 times
 * their distance, and the mean is anywhere between them. */
static void test_truncated(void)
{
    static const int64_t means[] = {1000000, 1004000, 3000000, 4999999, 5000000};
    static const int64_t deviations[] = {4000, 100000, 2000000, 40000000};
    for (size_t i = 0U; i < 20U; ++i) {
        const int64_t mean = means[i % 5U];
        const int64_t deviation = deviations[i / 5U];
        const double reach = 8.0 * (double)deviation;
        const double low = fmax(1000000.0, (double)mean - reach);
        const double high = fmin(5000000.0, (double)mean + reach);
        double weights[20];
        size_t at_bound = 0U;
        start_study(0U);
        add_parameter(1000000, 5000000, mean, deviation);
        add_parameter(1000000, 5000000, 0, 0);
        check(cp_vary_factor(NULL, 0U, 2U, &factor), "factor", 5U);
        fill_pool(i);
        const Moments found = pool_moments(0U);
        const Moments expected = theory(low, high, (double)mean,
                                        (double)deviation, weights);
        check((bool)(fabs(found.mean - expected.mean)
                     < 5.0 * expected.deviation / sqrt((double)POOL)),
              "mean", i);
        check(near_to(found.deviation, expected.deviation, 0.04),
              "deviation", i);
        check_shape(i, low, high, weights);
        for (size_t k = 0U; k < (size_t)POOL; ++k) {
            at_bound += pool[0][k] <= 1000000.0 || pool[0][k] >= 5000000.0
                ? 1U : 0U;
        }
        /* Half of a millionth beside a bound rounds to it: with a deviation
         * of 4000 millionths, this is 1 of 10^4 samples. A distribution that
         * is moved to its bound has at least 5000 of these samples if the
         * mean is at the bound. */
        check((bool)(at_bound <= 6U), "moved to the bound", at_bound);
    }
}

static void test_uniform(void)
{
    double weights[20];
    start_study(0U);
    add_parameter(1000000, 5000000, 0, 0);
    add_parameter(7, 8, 0, 0);
    check(cp_vary_factor(NULL, 0U, 2U, &factor), "factor", 6U);
    fill_pool(100U);
    for (size_t i = 0U; i < 20U; ++i) {
        weights[i] = 0.05;
    }
    check_shape(100U, 1000000.0, 5000000.0, weights);
    const Moments wide = pool_moments(0U);
    const Moments narrow = pool_moments(1U);
    check((bool)(fabs(wide.mean - 3000000.0) < 50000.0
                 && near_to(wide.deviation, 4000000.0 / sqrt(12.0), 0.03)),
          "uniform", 0U);
    check((bool)(fabs(narrow.mean - 7.5) < 0.03), "two values", 0U);
}

static double pool_correlation(void)
{
    const Moments a = pool_moments(0U);
    const Moments b = pool_moments(1U);
    double sum = 0.0;
    for (size_t i = 0U; i < (size_t)POOL; ++i) {
        sum += (pool[0][i] - a.mean) * (pool[1][i] - b.mean) / (double)POOL;
    }
    return sum / (a.deviation * b.deviation);
}

/* Bounds at 10 deviations have no effect, so the correlation of the values is
 * the coefficient. For two uniform distributions, it is
 * 6 / pi * asin(coefficient / 2). Each one keeps its own distribution. */
static void test_correlation(void)
{
    static const double coefficients[] = {0.0, 0.8, -0.5, 0.99};
    static const double pi = 3.14159265358979323846;
    for (size_t i = 0U; i < 8U; ++i) {
        const CpVaryPair pair = {1U, 0U, coefficients[i % 4U]};
        const bool uniform = (bool)(i >= 4U);
        const double expected = uniform
            ? 6.0 / pi * asin(pair.coefficient / 2.0) : pair.coefficient;
        start_study(0U);
        add_parameter(1000000, 3000000, 2000000, uniform ? 0 : 100000);
        add_parameter(1000000, 3000000, 2000000, uniform ? 0 : 100000);
        check(cp_vary_factor(&pair, i % 4U == 0U ? 0U : 1U, 2U, &factor),
              "factor", 7U);
        fill_pool(200U + i);
        check((bool)(fabs(pool_correlation() - expected)
                     < 0.05 * (1.0 - expected * expected) + 0.0005),
              "correlation", i);
        const Moments m = pool_moments(1U);
        check(near_to(m.deviation, uniform ? 2000000.0 / sqrt(12.0) : 100000.0,
                      0.04), "own distribution", i);
        check((bool)(fabs(m.mean - 2000000.0) < 0.05 * m.deviation),
              "own mean", i);
    }
}

/* Summary */

static int compare_doubles(const void *left, const void *right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double a = *(const double *)left;
    const double b = *(const double *)right;
    return (a > b ? 1 : 0) - (a < b ? 1 : 0);
}

static void test_small_summary(void)
{
    static const double percentiles[5] = {1.04, 1.2, 3.0, 4.8, 4.96};
    double values[5] = {4.0, 1.0, 5.0, 3.0, 2.0};
    double equal[3] = {3.3, 3.3, 3.3};
    double ends[21];
    CpVarySummary s;
    check(cp_vary_summarize(values, 5U, &s), "summary", 0U);
    check((bool)(s.count == 5U && near_to(s.min, 1.0, 0.0)
                 && near_to(s.max, 5.0, 0.0) && near_to(s.mean, 3.0, 1e-15)
                 && near_to(s.deviation, sqrt(2.5), 1e-14)), "summary", 1U);
    for (size_t i = 0U; i < 5U; ++i) {
        check(near_to(s.percentiles[i], percentiles[i], 1e-14),
              "percentile", i);
        check(near_to(values[i], (double)i + 1.0, 0.0), "sorted", i);
    }
    check(cp_vary_summarize(equal, 3U, &s), "equal values", 0U);
    check((bool)(s.bins[0] == 3U && s.bins[19] == 0U && s.deviation <= 0.0
                 && near_to(s.mean, 3.3, 0.0)
                 && near_to(s.percentiles[4], 3.3, 0.0)), "equal values", 1U);
    check(cp_vary_summarize(values, 1U, &s), "one value", 0U);
    check((bool)(s.bins[0] == 1U && s.deviation <= 0.0
                 && near_to(s.percentiles[0], 1.0, 0.0)), "one value", 1U);
    for (size_t i = 0U; i < 21U; ++i) {
        ends[i] = 7.0 + 3.0 * (double)i;
    }
    check(cp_vary_summarize(ends, 21U, &s), "ends of bins", 0U);
    for (size_t i = 0U; i < 20U; ++i) {
        check((bool)(s.bins[i] == (i < 19U ? 1U : 2U)), "end of bin", i);
    }
}

static void test_naive_summary(void)
{
    static double values[CP_VARY_MAX_RUNS];
    static double sorted[CP_VARY_MAX_RUNS];
    static const double percents[5] = {0.01, 0.05, 0.5, 0.95, 0.99};
    size_t bins[20] = {0U};
    double sum = 0.0;
    double squares = 0.0;
    CpVarySummary s;
    for (size_t i = 0U; i < 1000U; ++i) {
        values[i] = 3.3 + 0.1 * cp_vary_random(5U, i, 0U);
        sorted[i] = values[i];
        sum += values[i];
    }
    qsort(sorted, 1000U, sizeof sorted[0], compare_doubles);
    for (size_t i = 0U; i < 1000U; ++i) {
        size_t bin = 0U;
        squares += (values[i] - sum / 1000.0) * (values[i] - sum / 1000.0);
        while (bin < 19U && values[i] >= sorted[0]
               + (sorted[999] - sorted[0]) * ((double)bin + 1.0) / 20.0) {
            bin++;
        }
        bins[bin]++;
    }
    check(cp_vary_summarize(values, 1000U, &s), "naive", 0U);
    check((bool)(near_to(s.mean, sum / 1000.0, 1e-13)
                 && near_to(s.deviation, sqrt(squares / 999.0), 1e-10)),
          "naive", 1U);
    for (size_t i = 0U; i < 1000U; ++i) {
        check(near_to(values[i], sorted[i], 0.0), "naive order", i);
    }
    check((bool)(memcmp(bins, s.bins, sizeof bins) == 0), "naive", 3U);
    for (size_t i = 0U; i < 5U; ++i) {
        const double at = percents[i] * 999.0;
        const size_t rank = (size_t)at;
        check(near_to(s.percentiles[i], sorted[rank] + (at - floor(at))
                      * (sorted[rank + 1U] - sorted[rank]), 1e-13),
              "naive percentile", i);
    }
}

static void test_refused_summary(void)
{
    static double values[CP_VARY_MAX_RUNS + 1];
    CpVarySummary s;
    check((bool)!cp_vary_summarize(values, 0U, &s), "no value", 0U);
    check((bool)!cp_vary_summarize(NULL, 1U, &s), "no value", 1U);
    check((bool)!cp_vary_summarize(values, 1U, NULL), "no value", 2U);
    check((bool)!cp_vary_summarize(values, CP_VARY_MAX_RUNS + 1U, &s),
          "too many values", 0U);
    values[1] = (double)NAN;
    check((bool)!cp_vary_summarize(values, 3U, &s), "not a number", 0U);
    values[1] = HUGE_VAL;
    check((bool)!cp_vary_summarize(values, 3U, &s), "infinite", 0U);
    values[1] = 1e308;
    check((bool)!cp_vary_summarize(values, 3U, &s), "too large", 0U);
}

/* Interval */

static void test_fixed_intervals(void)
{
    static const struct {
        size_t passed;
        size_t count;
        double low;
        double high;
    } fixed[] = {
        {0U, 1U, 0.0, 0.975}, {1U, 1U, 0.025, 1.0},
        {0U, 10U, 0.0, 0.308498}, {1U, 10U, 0.002528, 0.445017},
        {5U, 10U, 0.187086, 0.812914}, {8U, 10U, 0.443904, 0.974790},
        {10U, 10U, 0.691502, 1.0}, {95U, 100U, 0.887165, 0.983569},
        {100U, 100U, 0.963783, 1.0}, {500U, 1000U, 0.468549, 0.531451},
        {998U, 1000U, 0.992794, 0.999758}, {999U, 1000U, 0.994441, 0.999975},
        {1000U, 1000U, 0.996317, 1.0}, {1U, 1000U, 0.000025, 0.005559},
        {0U, 1000U, 0.0, 0.003683}};
    CpVaryInterval v;
    for (size_t i = 0U; i < sizeof fixed / sizeof fixed[0]; ++i) {
        check(cp_vary_interval(fixed[i].passed, fixed[i].count, &v),
              "interval", i);
        check((bool)(fabs(v.low - fixed[i].low) < 1e-12
                     && fabs(v.high - fixed[i].high) < 1e-12),
              "fixed interval", i);
    }
    check((bool)(!cp_vary_interval(0U, 0U, &v) && !cp_vary_interval(2U, 1U, &v)
                 && !cp_vary_interval(1U, 1001U, &v)
                 && !cp_vary_interval(1U, 1U, NULL)), "no interval", 0U);
}

/* The probability of at most passed of count, from the first term up. */
static double naive_tail(size_t passed, size_t count, double share) // NOLINT(bugprone-easily-swappable-parameters)
{
    double term = pow(1.0 - share, (double)count);
    double sum = term;
    for (size_t i = 1U; i <= passed; ++i) {
        term *= (double)(count - i + 1U) / (double)i * share / (1.0 - share);
        sum += term;
    }
    return sum;
}

/* Each end holds the 2.5 percent, and an end that is one millionth nearer does
 * not. */
static void test_all_small_intervals(void)
{
    CpVaryInterval v;
    for (size_t count = 2U; count <= 40U; ++count) {
        for (size_t passed = 0U; passed < count; ++passed) {
            check(cp_vary_interval(passed, count, &v), "interval", count);
            check((bool)(naive_tail(passed, count, v.high) <= 0.025 + 1e-13
                         && naive_tail(passed, count, v.high - 1e-6)
                             > 0.025), "high end", count * 100U + passed);
            const double high = v.high;
            check(cp_vary_interval(count - passed, count, &v), "interval",
                  count);
            check((bool)(fabs(v.low + high - 1.0) < 1e-12), "low end",
                  count * 100U + passed);
        }
    }
}

/* The file samples.csv */

static void result(size_t index, CpEvidenceState state, CpSimReason reason, // NOLINT(bugprone-easily-swappable-parameters)
                   int64_t measured)
{
    CpVaryResult *r = &run.samples[index];
    r->state = state;
    r->reason = reason;
    r->has_measured = (bool)(measured != 0);
    r->has_margin = r->has_measured;
    if (r->has_measured) {
        r->measured.value_micro = measured;
        r->measured.unit = CP_UNIT_V;
        r->margin.value_micro = measured - 2450000;
        r->margin.unit = CP_UNIT_V;
    }
}

static void name_identity(CpVaryIdentity *id)
{
    (void)cp_copy(id->study, sizeof id->study, "fnv1a64:0123456789abcdef");
    (void)cp_copy(id->bench, sizeof id->bench, "fnv1a64:1");
    (void)cp_copy(id->requirements, sizeof id->requirements, "fnv1a64:2");
    (void)cp_copy(id->models, sizeof id->models, "");
    (void)cp_copy(id->design, sizeof id->design, "fnv1a64:4");
    (void)cp_copy(id->kicad, sizeof id->kicad, "KiCad 10.0.8");
    (void)cp_copy(id->solver, sizeof id->solver, "ngspice-42 a=b,\"c\"\n%");
    (void)cp_copy(id->generator, sizeof id->generator, cp_vary_generator);
    (void)cp_copy(id->engine, sizeof id->engine, "0.1.0");
}

/* 3 of 5 samples have run. One of the others has no parameters. */
static void start_run(void)
{
    start_study(1U);
    add_parameter(9900000, 10100000, 0, 0);
    add_parameter(-1, 1000, 0, 0);
    study.runs = 5U;
    study.replay_tolerance.value_micro = 10000; /* 10 uV */
    study.replay_tolerance.unit = CP_UNIT_MV;
    (void)cp_copy(study.parameters[1].component, CP_SIM_ID_CAP,
                  "C,[1]\n=\xc3\xa9");
    study.parameters[1].nominal.unit = CP_UNIT_NF;
    cp_zero_bytes(&run, sizeof run);
    run.study = study;
    name_identity(&run.identity);
    run.executed = 3U;
    result(0U, CP_EVIDENCE_PASS, CP_SIM_REASON_NONE, 2500000);
    result(1U, CP_EVIDENCE_FAIL, CP_SIM_REASON_BELOW_MIN, -7);
    result(2U, CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_NOT_CONVERGED, 0);
    result(3U, CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_NOT_RUN, 0);
    result(4U, CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_NOT_RUN, 0);
    for (size_t i = 0U; i < 4U; ++i) {
        run.samples[i].values[0] = kohm(10012345 - (int64_t)i * 1000000);
        run.samples[i].values[1].value_micro = (int64_t)i - 1;
        run.samples[i].values[1].unit = CP_UNIT_NF;
    }
}

static const char expected_text[] =
    "# copperline.variation-samples.v1 study=fnv1a64:0123456789abcdef "
    "bench=fnv1a64:1 requirements=fnv1a64:2 models= design=fnv1a64:4 "
    "kicad=KiCad%2010.0.8 solver=ngspice-42%20a%3Db%2C%22c%22%0A%25 "
    "generator=splitmix64-counter-1 engine=0.1.0 "
    "requested=5 executed=3 parameters=2\n"
    "sample,state,reason,measured,measured_unit,margin,margin_unit,"
    "RB[kohm],C%2C%5B1%5D%0A%3D%C3%A9[nF]\n"
    "1,pass,none,2.500000,V,0.050000,V,10.012345,-0.000001\n"
    "2,fail,below_min,-0.000007,V,-2.450007,V,9.012345,0.000000\n"
    "3,not_checked,not_converged,,,,,8.012345,0.000001\n"
    "4,not_checked,not_run,,,,,7.012345,0.000002\n"
    "5,not_checked,not_run,,,,,,\n";

/* The length of the text of a run in out, or 0. */
static size_t write_run(const CpVaryRun *source, char *out)
{
    CpSink sink;
    cp_sink_buffer(&sink, out, CP_VARY_CSV_CAP);
    return cp_vary_samples_write(source, &sink) ? sink.len : 0U;
}

static bool equal_quantity(const CpQuantity *a, const CpQuantity *b)
{
    return (bool)(a->value_micro == b->value_micro && a->unit == b->unit);
}

static void check_samples_equal(size_t label)
{
    char columns[CP_SIM_HASH_CAP] = {0};
    check((bool)(cp_vary_columns(&run.study, columns)
                 && cp_text_is(columns, earlier.columns)), "columns", label);
    check((bool)(earlier.requested == run.study.runs
                 && earlier.executed == run.executed
                 && earlier.parameter_count == run.study.parameter_count
                 && cp_vary_identity_differs(&earlier.identity, &run.identity)
                     == NULL), "header", label);
    for (size_t i = 0U; i < earlier.requested; ++i) {
        const CpVaryResult *a = &earlier.samples[i];
        const CpVaryResult *b = &run.samples[i];
        bool same = (bool)(a->state == b->state && a->reason == b->reason
            && a->has_measured == b->has_measured
            && a->has_margin == b->has_margin
            && equal_quantity(&a->measured, &b->measured)
            && equal_quantity(&a->margin, &b->margin));
        for (size_t k = 0U; k < earlier.parameter_count; ++k) {
            same = (bool)(same && equal_quantity(&a->values[k], &b->values[k]));
        }
        check(same, "sample of the file", label * 10000U + i);
    }
}

static void test_round_trip(void)
{
    CpError error;
    start_run();
    const size_t length = write_run(&run, text);
    check((bool)(length == sizeof expected_text - 1U
                 && memcmp(text, expected_text, length) == 0), "file", length);
    cp_error_clear(&error);
    check(cp_vary_samples_read(text, length, &earlier, &error), "read", 0U);
    check_samples_equal(0U);
    run.samples[0].measured.value_micro = INT64_MIN;
    run.samples[0].margin.value_micro = INT64_MAX;
    run.samples[0].values[0].value_micro = -1000000;
    const size_t next = write_run(&run, text);
    check(cp_vary_samples_read(text, next, &earlier, &error), "read", 1U);
    check_samples_equal(1U);
}

/* The largest file: 1000 samples, 16 parameters, and the longest numbers. */
static void test_largest_file(void)
{
    CpError error;
    start_run();
    run.study.runs = CP_VARY_MAX_RUNS;
    run.executed = CP_VARY_MAX_RUNS;
    run.study.parameter_count = CP_VARY_MAX_PARAMETERS;
    for (size_t i = 0U; i < 16U; ++i) {
        char *name = run.study.parameters[i].component;
        (void)memset(name, '%', CP_SIM_ID_CAP - 1U);
        name[0] = (char)('a' + (int)i);
        name[CP_SIM_ID_CAP - 1] = '\0';
        run.study.parameters[i].nominal.unit = CP_UNIT_KOHM;
    }
    for (size_t i = 0U; i < 1000U; ++i) {
        result(i, CP_EVIDENCE_NOT_CHECKED,
               CP_SIM_REASON_INSUFFICIENT_RESOLUTION, 1);
        run.samples[i].measured.value_micro = INT64_MIN;
        run.samples[i].margin.value_micro = INT64_MIN;
        for (size_t k = 0U; k < 16U; ++k) {
            run.samples[i].values[k] = kohm(INT64_MIN + (int64_t)(i * 16U + k));
        }
    }
    const size_t length = write_run(&run, text);
    check((bool)(length > 300000U), "largest file", length);
    check(cp_vary_samples_read(text, length, &earlier, &error), "read", 2U);
    check_samples_equal(2U);
}

static bool write_refused(size_t change)
{
    start_run();
    CpVaryResult *r = run.samples;
    switch (change) {
    case 0U: run.study.runs = 0U; break;
    case 1U: run.study.runs = 1001U; break;
    case 2U: run.executed = 6U; break;
    case 3U: run.study.parameter_count = 0U; break;
    case 4U: run.study.parameter_count = 17U; break;
    case 5U: run.study.parameters[0].component[0] = '\0'; break;
    case 6U: (void)cp_copy(run.study.parameters[1].component, CP_SIM_ID_CAP,
                           run.study.parameters[0].component); break;
    case 7U: run.study.parameters[0].nominal.unit = CP_UNIT_NONE; break;
    case 8U: r[0].values[0].unit = CP_UNIT_OHM; break;
    case 9U: r[4].values[1].unit = CP_UNIT_NF; break;
    case 10U: r[2].values[0].unit = CP_UNIT_NONE;
        r[2].values[1].unit = CP_UNIT_NONE; break;
    case 11U: r[0].has_measured = false; break;
    case 12U: r[0].reason = CP_SIM_REASON_ABOVE_MAX; break;
    case 13U: r[1].reason = CP_SIM_REASON_NONE; break;
    case 14U: r[2].reason = CP_SIM_REASON_NOT_RUN; break;
    case 15U: r[3].reason = CP_SIM_REASON_TIMEOUT; break;
    case 16U: r[3].has_measured = true;
        r[3].measured.unit = CP_UNIT_V; break;
    case 17U: r[1].state = CP_EVIDENCE_WAIVED; break;
    case 18U: r[1].reason = CP_SIM_REASON_COUNT; break;
    case 19U: r[0].measured.unit = CP_UNIT_NONE; break;
    case 20U: r[0].margin.unit = CP_UNIT_COUNT; break;
    case 21U: (void)memset(run.identity.solver, 'x', CP_NAME_CAP); break;
    case 22U: (void)memset(run.study.parameters[0].component, 'x',
                           CP_SIM_ID_CAP); break;
    case 23U: r[0].has_margin = false; break;
    case 24U: r[0].margin.value_micro = -1; break;
    case 25U: r[1].margin.value_micro = 0; break;
    case 26U: r[2].has_margin = true;
        r[2].margin.unit = CP_UNIT_V; break;
    default: return false;
    }
    return (bool)(write_run(&run, text) == 0U);
}

static void test_refused_writes(void)
{
    char small[100];
    CpSink sink;
    for (size_t i = 0U; i < 27U; ++i) {
        check(write_refused(i), "refused write", i);
    }
    start_run();
    cp_sink_buffer(&sink, small, sizeof small);
    check((bool)!cp_vary_samples_write(&run, &sink), "small buffer", 0U);
    check((bool)(!cp_vary_samples_write(NULL, &sink)
                 && !cp_vary_samples_write(&run, NULL)), "null", 1U);
}

static bool read_refused(const char *bytes, size_t length)
{
    CpError error;
    cp_error_clear(&error);
    return (bool)(!cp_vary_samples_read(bytes, length, &earlier, &error)
                  && error.status == CP_STATUS_INPUT
                  && cp_text_is(error.reason, "invalid_replay")
                  && earlier.requested == 0U && earlier.executed == 0U
                  && earlier.parameter_count == 0U);
}

/* An old text and a new text. The first place of the old text changes. */
static const char *const changes[][2] = {
    {"samples.v1", "samples.v2"}, {"# ", ""}, {" bench", "  bench"},
    {"study=", "Study="}, {"study=fnv1a64:0123456789abcdef ", ""},
    {"bench=fnv1a64:1 requirements=fnv1a64:2",
     "requirements=fnv1a64:2 bench=fnv1a64:1"},
    {"fnv1a64:0123456789abcdef", "fnv1a64:0123456789abcdef12345678"},
    {" kicad=KiCad%2010.0.8", ""}, {"kicad=", "KiCad="}, {"%25 ", "%2 "}, {"%20", " "}, {"%2C", "%2c"}, {"%20", "%41"},
    {"%20", "%00"}, {"%20", "%G0"}, {"%C3", "\xc3"}, {"%25", "%"},
    {"requested=5", "requested=4"}, {"requested=5", "requested=6"},
    {"requested=5", "requested=0"}, {"requested=5", "requested=05"},
    {"requested=5", "requested=1001"}, {"requested=5", "requested="},
    {"requested=5", "requested=+5"},
    {"requested=5", "requested=18446744073709551621"},
    {"executed=3", "executed=2"}, {"executed=3", "executed=4"},
    {"executed=3", "executed=6"}, {"parameters=2", "parameters=1"},
    {"parameters=2", "parameters=3"}, {"parameters=2", "parameters=0"},
    {"parameters=2", "parameters=17"}, {"parameters=2\n", "parameters=2 \n"},
    {"parameters=2\n", "parameters=2\r\n"},
    {"parameters=2\n", "parameters=2\n\n"}, {"state,reason", "reason,state"},
    {"RB[kohm]", "[kohm]"}, {"RB[kohm]", "RB[Kohm]"}, {"RB[kohm]", "RB"},
    {"RB[kohm]", "RB[]"}, {"RB[kohm]", "RB[kohm],RC[kohm]"},
    {"RB", "C%2C%5B1%5D%0A%3D%C3%A9"}, {"[nF]\n", "[nF],\n"},
    {"\n1,", "\n2,"}, {"\n1,", "\n0,"}, {"\n1,", "\n01,"}, {"\n1,", "\n"},
    {"\n2,", "\n1,"}, {"pass", "Pass"}, {"pass", "waived"}, {"pass", ""},
    {"pass", "fail"}, {"pass,none", "pass,above_max"},
    {"none", "no_reason"}, {"none", "unknown"}, {"none", "not_run"},
    {"below_min", "none"}, {"not_converged", "not_run"},
    {"2.500000,V", ","}, {"2.500000", "2.50000"},
    {"2.500000", "2.5000000"}, {"2.500000", "2,500000"},
    {"2.500000", "02.500000"}, {"2.500000", "+2.500000"},
    {"2.500000", "2.5e0"}, {"2.500000", " 2.500000"},
    {"2.500000", ".500000"}, {"2.500000", "-0.000000"},
    {"2.500000", "nan"}, {"2.500000", "--2.500000"},
    {"2.500000", "9223372036854.775808"},
    {"2.500000", "-9223372036854.775809"},
    {"2.500000", "18446744073709.551616"},
    {"2.500000", "99999999999999999999.000000"},
    {"2.500000,V", "2.500000,"}, {"2.500000,V", "2.500000,volt"},
    {"2.500000,V", ",V"}, {"0.050000,V", "0.050000"},
    {"0.050000,V", ","}, {"0.050000", "-0.050000"}, {"0.050000", "-0.000001"},
    {"-2.450007", "2.450007"}, {"-2.450007", "0.000000"},
    {"3,not_checked,not_converged,,,,", "3,not_checked,not_converged,,,1.000000,V"},
    {"10.012345,", ","}, {"10.012345", ""}, {",10.012345", ""},
    {"10.012345", "10.012345,1.000000"}, {"10.012345", "10.012345V"},
    {"-0.000001\n", "\n"}, {"-0.000001\n", "-0.000001"},
    {"-0.000001\n", "-0.000001 \n"}, {"8.012345,0.000001", ","},
    {"7.012345,", ","}, {"0.000002\n", "\n"},
    {"4,not_checked,not_run,,,,", "4,not_checked,not_run,1.000000,V,,"},
    {"4,not_checked,not_run,,,,", "4,not_checked,not_run,,,1.000000,V"},
    {"4,not_checked,not_run", "4,not_checked,timeout"},
    {"4,not_checked,not_run", "4,fail,not_run"},
    {"5,not_checked,not_run,,,,,,\n", ""},
    {"5,not_checked,not_run,,,,,,\n", "5,not_checked,not_run,,,,,,"},
    {"5,not_checked,not_run,,,,,,\n",
     "5,not_checked,not_run,,,,,,\n5,not_checked,not_run,,,,,,\n"},
    {"5,not_checked,not_run,,,,,,\n",
     "5,not_checked,not_run,,,,,,\n6,not_checked,not_run,,,,,,\n"},
    {"5,not_checked,not_run,,,,,,\n", "5,not_checked,not_run,,,,,,\n\n"},
    {"4,not_checked,not_run,,,,,7.012345,0.000002\n"
     "5,not_checked,not_run,,,,,,\n",
     "5,not_checked,not_run,,,,,,\n"
     "4,not_checked,not_run,,,,,7.012345,0.000002\n"}};

static void test_refused_reads(void)
{
    const size_t length = sizeof expected_text - 1U;
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        const char *place = strstr(expected_text, changes[i][0]);
        if (place == NULL) {
            check(false, "text to change", i);
            continue;
        }
        const size_t head = (size_t)(place - expected_text);
        const size_t cut = strlen(changes[i][0]);
        const size_t added = strlen(changes[i][1]);
        (void)memcpy(other, expected_text, head);
        (void)memcpy(other + head, changes[i][1], added);
        (void)memcpy(other + head + added, place + cut, length - head - cut);
        check(read_refused(other, length - cut + added), "changed text", i);
    }
}

static void test_refused_lengths(void)
{
    const size_t length = sizeof expected_text - 1U;
    for (size_t i = 0U; i < length; ++i) {
        check(read_refused(expected_text, i), "part of the text", i);
    }
    /* The byte after the text is a zero. */
    check(read_refused(expected_text, length + 1U), "extra zero", 0U);
    check(read_refused(other, sizeof other), "too long", 0U);
    check(read_refused(NULL, 0U), "null", 2U);
    check((bool)!cp_vary_samples_read(expected_text, length, NULL, NULL),
          "null", 3U);
}

/* A text that the reader accepts must be the text that the writer gives for
 * the samples of the reader. The reader does not keep the component names, so
 * a change of them has no effect here. */
static void check_canonical(size_t length, size_t place)
{
    CpError error;
    const char *names = strstr(expected_text, "RB[");
    const char *end = strstr(expected_text, "\n1,");
    if (!cp_vary_samples_read(other, length, &earlier, &error)) {
        return;
    }
    accepted++;
    if (names == NULL || end == NULL) {
        check(false, "names in the text", place);
        return;
    }
    if (place >= (size_t)(names - expected_text)
        && place < (size_t)(end - expected_text)) {
        return;
    }
    again.study = run.study;
    again.study.runs = earlier.requested;
    again.study.parameter_count = earlier.parameter_count;
    again.executed = earlier.executed;
    again.identity = earlier.identity;
    (void)memcpy(again.samples, earlier.samples,
                 earlier.requested * sizeof again.samples[0]);
    const size_t written = write_run(&again, text);
    check((bool)(written == length && memcmp(text, other, length) == 0),
          "text of the writer", place);
}

/* Remove, repeat and replace each byte. */
static void test_each_byte(void)
{
    static const char bytes[] = "0159-+., \n\r\t%=[]\"#AFVefmnu_\x7f\x80";
    const size_t length = sizeof expected_text - 1U;
    start_run();
    for (size_t i = 0U; i < length; ++i) {
        (void)memcpy(other, expected_text, i);
        (void)memcpy(other + i, expected_text + i + 1U, length - i - 1U);
        check_canonical(length - 1U, i);
        other[i] = expected_text[i];
        (void)memcpy(other + i + 1U, expected_text + i, length - i);
        check_canonical(length + 1U, i);
        (void)memcpy(other, expected_text, length);
        for (size_t k = 0U; k < sizeof bytes; ++k) {
            other[i] = bytes[k];
            check_canonical(length, i);
        }
    }
    /* Other digits and names are valid, so the check above has work to do. */
    check((bool)(accepted > 500U), "accepted texts", accepted);
}

/* Comparison */

static void test_identity(void)
{
    static const char *const names[] = {"study", "bench", "requirements",
        "models", "design", "kicad", "solver", "generator", "engine"};
    static const size_t offsets[] = {offsetof(CpVaryIdentity, study),
        offsetof(CpVaryIdentity, bench), offsetof(CpVaryIdentity, requirements),
        offsetof(CpVaryIdentity, models), offsetof(CpVaryIdentity, design),
        offsetof(CpVaryIdentity, kicad), offsetof(CpVaryIdentity, solver),
        offsetof(CpVaryIdentity, generator),
        offsetof(CpVaryIdentity, engine)};
    CpVaryIdentity a;
    cp_zero_bytes(&a, sizeof a);
    name_identity(&a);
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        CpVaryIdentity b = a;
        check((bool)(cp_vary_identity_differs(&a, &b) == NULL), "equal", i);
        ((char *)&b)[offsets[i]] = 'x';
        check(cp_text_is(cp_vary_identity_differs(&a, &b), names[i]),
              "different member", i);
        (void)cp_copy(b.engine, sizeof b.engine, "9");
        check(cp_text_is(cp_vary_identity_differs(&a, &b), names[i]),
              "first member", i);
    }
    check((bool)(cp_vary_identity_differs(NULL, &a) != NULL
                 && cp_vary_identity_differs(&a, NULL) != NULL), "null", 4U);
}

/* Both studies are complete with 5 samples of 2.5 V. */
static void start_compare(void)
{
    start_run();
    run.executed = 5U;
    earlier.requested = 5U;
    earlier.executed = 5U;
    earlier.parameter_count = 2U;
    for (size_t i = 0U; i < 5U; ++i) {
        result(i, CP_EVIDENCE_PASS, CP_SIM_REASON_NONE, 2500000);
        run.samples[i].values[0] = kohm(10000000);
        run.samples[i].values[1].value_micro = 500;
        run.samples[i].values[1].unit = CP_UNIT_NF;
        earlier.samples[i] = run.samples[i];
    }
}

typedef struct {
    CpVaryReplayState state;
    size_t compared;
    size_t different;
    size_t first;
} Outcome;

static void change_sample(size_t change)
{
    CpVaryResult *a = earlier.samples;
    CpVaryResult *b = run.samples;
    switch (change) {
    case 0U: break;
    case 1U: b[1].values[1].value_micro = 502; break;
    case 2U: b[1].values[1].value_micro = 503; break;
    case 3U: b[1].values[1].value_micro = 497; break;
    case 4U: b[1].values[1].unit = CP_UNIT_PF; break;
    case 5U: b[2].measured.value_micro += 10; break;
    case 6U: b[2].measured.value_micro += 11; break;
    case 7U: a[2].measured.value_micro += 11; break;
    case 8U: a[2].measured.value_micro = 2500010000;
        a[2].measured.unit = CP_UNIT_MV; break;
    case 9U: a[2].measured.value_micro = 2500010001;
        a[2].measured.unit = CP_UNIT_MV; break;
    case 10U: a[2].measured.unit = CP_UNIT_A; break;
    case 11U: b[3].state = CP_EVIDENCE_FAIL; break;
    case 12U: b[3].reason = CP_SIM_REASON_ABOVE_MAX; break;
    case 13U: b[3].has_measured = false; break;
    case 14U: a[3].has_measured = false; break;
    case 15U: b[4].state = CP_EVIDENCE_FAIL;
        b[4].reason = CP_SIM_REASON_ABOVE_MAX;
        b[4].measured.value_micro = 9;
        b[4].values[0].value_micro = 1;
        b[4].values[1].value_micro = 1;
        b[2].measured.value_micro = 9; break;
    default: check(false, "unknown change", change); break;
    }
}

static void change_study(size_t change)
{
    CpVaryResult *a = earlier.samples;
    CpVaryResult *b = run.samples;
    switch (change) {
    case 16U: run.executed = 4U; b[4].state = CP_EVIDENCE_FAIL; break;
    case 17U: earlier.executed = 0U; break;
    case 18U: run.executed = 4U;
        b[1].values[0].value_micro += 3; break;
    case 19U: earlier.requested = 6U; break;
    case 20U: run.study.runs = 6U; break;
    case 21U: earlier.parameter_count = 1U; break;
    case 22U: a[0].measured.value_micro = INT64_MIN;
        b[0].measured.value_micro = INT64_MAX; break;
    case 23U: a[0].values[0].value_micro = INT64_MIN;
        b[0].values[0].value_micro = INT64_MAX; break;
    case 24U: a[0].measured.value_micro = INT64_MAX;
        a[0].measured.unit = CP_UNIT_KV; break;
    case 25U: run.study.replay_tolerance.value_micro = 0; break;
    case 26U: run.study.replay_tolerance.value_micro = 0;
        b[0].measured.value_micro += 1; break;
    case 27U: run.study.replay_tolerance.unit = CP_UNIT_NONE;
        b[0].measured.value_micro += 1; break;
    case 28U: earlier.requested = 1001U; earlier.executed = 1001U; break;
    default: check(false, "unknown change", change); break;
    }
}

static void test_compare(void)
{
    static const Outcome expected[] = {
        {CP_VARY_REPLAY_EQUAL, 5U, 0U, 0U}, {CP_VARY_REPLAY_EQUAL, 5U, 0U, 0U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 2U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 2U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 2U},
        {CP_VARY_REPLAY_EQUAL, 5U, 0U, 0U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 3U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 3U},
        {CP_VARY_REPLAY_EQUAL, 5U, 0U, 0U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 3U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 3U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 4U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 4U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 4U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 4U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 2U, 3U},
        {CP_VARY_REPLAY_INCOMPLETE, 4U, 0U, 0U},
        {CP_VARY_REPLAY_INCOMPLETE, 0U, 0U, 0U},
        {CP_VARY_REPLAY_DIFFERENT, 4U, 1U, 2U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 0U, 0U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 0U, 0U},
        {CP_VARY_REPLAY_DIFFERENT, 0U, 0U, 0U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 1U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 1U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 1U},
        {CP_VARY_REPLAY_EQUAL, 5U, 0U, 0U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 1U, 1U},
        {CP_VARY_REPLAY_DIFFERENT, 5U, 5U, 1U},
        {CP_VARY_REPLAY_DIFFERENT, 0U, 0U, 0U}};
    for (size_t i = 0U; i < sizeof expected / sizeof expected[0]; ++i) {
        const Outcome *e = &expected[i];
        const CpVaryReplay *r = &run.replay;
        start_compare();
        if (i < 16U) {
            change_sample(i);
        } else {
            change_study(i);
        }
        cp_vary_compare(&earlier, &run);
        check((bool)(r->state == e->state && r->compared == e->compared
                     && r->different == e->different
                     && r->first_different == e->first), "comparison", i);
    }
}

/* Another name or unit in the second line is another hash. */
static void test_columns(void)
{
    char columns[CP_SIM_HASH_CAP] = {0};
    char next[CP_SIM_HASH_CAP] = {0};
    start_run();
    check(cp_vary_columns(&run.study, columns), "hash", 0U);
    run.study.parameters[0].component[0]++;
    check((bool)(cp_vary_columns(&run.study, next)
                 && !cp_text_is(columns, next)), "name", 0U);
    run.study.parameters[0].component[0]--;
    run.study.parameters[1].nominal.unit = CP_UNIT_PF;
    check((bool)(cp_vary_columns(&run.study, next)
                 && !cp_text_is(columns, next)), "unit", 0U);
}

/* The tolerance is 10 uV, and the margin has one more step for its rounding. */
static void test_margin(void)
{
    static const struct {
        int64_t change;
        bool equal;
    } cases[] = {{11, true}, {-11, true}, {12, false}, {-12, false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        start_compare();
        run.samples[2].margin.value_micro += cases[i].change;
        cp_vary_compare(&earlier, &run);
        check((bool)(run.replay.state == (cases[i].equal
                         ? CP_VARY_REPLAY_EQUAL : CP_VARY_REPLAY_DIFFERENT)
                     && run.replay.first_different
                         == (cases[i].equal ? 0U : 3U)), "margin", i);
    }
    for (size_t i = 0U; i < 3U; ++i) {
        start_compare();
        run.samples[2].has_margin = (bool)(i != 0U);
        earlier.samples[2].has_margin = (bool)(i != 1U);
        run.samples[2].margin.unit = i == 2U ? CP_UNIT_A : CP_UNIT_V;
        cp_vary_compare(&earlier, &run);
        check((bool)(run.replay.state == CP_VARY_REPLAY_DIFFERENT
                     && run.replay.first_different == 3U), "margin", 10U + i);
    }
}

/* The largest difference: 7 uV of V and mV, and then 20 uV of V. */
static void test_largest_difference(void)
{
    const CpVaryReplay *r = &run.replay;
    start_compare();
    cp_vary_compare(&earlier, &run);
    check((bool)(r->has_largest && r->largest.value_micro == 0
                 && r->largest.unit == CP_UNIT_V), "largest", 0U);
    run.samples[0].measured.value_micro -= 5;
    earlier.samples[1].measured.value_micro = 2500007000;
    earlier.samples[1].measured.unit = CP_UNIT_MV;
    run.samples[2].measured.value_micro += 6;
    cp_vary_compare(&earlier, &run);
    check((bool)(r->largest.value_micro == 7000
                 && r->largest.unit == CP_UNIT_MV), "largest", 1U);
    run.samples[3].measured.value_micro -= 20;
    run.samples[3].state = CP_EVIDENCE_FAIL;
    cp_vary_compare(&earlier, &run);
    check((bool)(r->largest.value_micro == 20 && r->largest.unit == CP_UNIT_V
                 && r->different == 1U), "largest", 2U);
    for (size_t i = 0U; i < 5U; ++i) {
        run.samples[i].has_measured = false;
    }
    cp_vary_compare(&earlier, &run);
    check((bool)(!r->has_largest && r->different == 5U), "largest", 3U);
    cp_vary_compare(NULL, &run);
    check((bool)(r->state == CP_VARY_REPLAY_NONE && r->compared == 0U),
          "no replay", 0U);
    cp_vary_compare(&earlier, NULL);
}

int main(void)
{
    test_random_values();
    test_random_distinct();
    test_random_uniform();
    test_quantile();
    test_cdf();
    test_factor();
    test_factor_full();
    test_factor_refused();
    test_fixed_samples();
    test_far_tails();
    test_stable_samples();
    test_refused_samples();
    test_truncated();
    test_uniform();
    test_correlation();
    test_small_summary();
    test_naive_summary();
    test_refused_summary();
    test_fixed_intervals();
    test_all_small_intervals();
    test_round_trip();
    test_largest_file();
    test_refused_writes();
    test_refused_reads();
    test_refused_lengths();
    test_each_byte();
    test_identity();
    test_columns();
    test_margin();
    test_compare();
    test_largest_difference();
    if (failures > 0) {
        (void)fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    (void)puts("vary_math: all tests passed");
    return 0;
}
