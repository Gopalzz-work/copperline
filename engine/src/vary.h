#ifndef COPPERLINE_VARY_H
#define COPPERLINE_VARY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_tree.h"
#include "requirements.h"
#include "sim_result.h"
#include "sink.h"
#include "status.h"

/* A variation study: how the reviewed variation of components changes one
 * measurement of a circuit test bench. The corners of the bench always run
 * too, and a study never changes their result. Keep docs/variation-study.md in
 * step. */
enum {
    CP_VARY_MAX_PARAMETERS = 16,
    CP_VARY_MAX_PAIRS = 120, /* Each pair of 16 parameters. */
    CP_VARY_MAX_RUNS = 1000,
    CP_VARY_MAX_LISTED = 16, /* Samples that the report lists. */
    CP_VARY_BINS = 20,
    CP_VARY_PERCENTILES = 5,
    CP_VARY_MAX_REQUIRED = CP_REQ_MAX_REQUIREMENTS * CP_REQ_MAX_VERIFICATIONS,
    CP_VARY_TEXT_CAP = 256,
    CP_VARY_CSV_CAP = 1048576
};

/* The generator and its use. Another name means other samples. */
#define CP_VARY_GENERATOR "splitmix64-counter-1"

typedef enum {
    CP_VARY_UNIFORM = 0,
    /* A normal distribution without the part outside the bounds. */
    CP_VARY_NORMAL = 1
} CpVaryDistribution;

/* One component. min and max are the bounds: no sample is outside. mean and
 * deviation are for the normal distribution. All have the unit of nominal. */
typedef struct {
    char component[CP_SIM_ID_CAP];
    CpQuantity nominal;
    CpQuantity min;
    CpQuantity max;
    CpVaryDistribution kind;
    CpQuantity mean;
    CpQuantity deviation;
    char evidence[CP_VARY_TEXT_CAP];
} CpVaryParameter;

/* The correlation of the normal scores of two parameters (a Gaussian copula).
 * It is above -1 and below 1. */
typedef struct {
    size_t first;
    size_t second;
    double coefficient;
} CpVaryPair;

typedef struct {
    char name[CP_REQ_CONDITION_CAP];
    CpQuantity value;
} CpVaryCondition;

typedef enum {
    CP_VARY_REVIEW_MISSING = 0,
    CP_VARY_REVIEW_STALE = 1,
    CP_VARY_REVIEW_CURRENT = 2
} CpVaryReview;

typedef struct {
    char bench_hash[CP_SIM_HASH_CAP];
    char test[CP_SIM_ID_CAP];
    CpOperatingPoint point;
    CpVaryCondition conditions[CP_REQ_MAX_CONDITIONS];
    size_t condition_count;
    CpVaryParameter parameters[CP_VARY_MAX_PARAMETERS];
    size_t parameter_count;
    bool correlated; /* False: the study states that they are independent. */
    CpVaryPair pairs[CP_VARY_MAX_PAIRS];
    size_t pair_count;
    char correlation_reason[CP_VARY_TEXT_CAP];
    uint64_t seed; /* At most 2^53 - 1, so that JSON keeps it exactly. */
    size_t runs;
    CpQuantity replay_tolerance;
    char reviewer[CP_VARY_TEXT_CAP];
    char date[16];
    char stated_digest[CP_SIM_HASH_CAP];
    char digest[CP_SIM_HASH_CAP]; /* Of the study without its review. */
    CpVaryReview review;
} CpVaryStudy;

/* vary_math.c: numbers that depend only on their arguments. */

/* A number above 0 and below 1. Each sample and parameter has its own number,
 * so a longer study starts with the samples of a shorter one. */
double cp_vary_random(uint64_t seed, size_t sample, size_t parameter);
double cp_vary_normal_cdf(double z);
/* The inverse of cp_vary_normal_cdf for a probability above 0 and below 1. */
double cp_vary_normal_quantile(double probability);
/* The lower triangle with factor * transposed(factor) = correlation. False if
 * the matrix is not positive definite, or a pair is out of range. */
typedef struct {
    double rows[CP_VARY_MAX_PARAMETERS][CP_VARY_MAX_PARAMETERS];
    size_t count;
} CpVaryFactor;
bool cp_vary_factor(const CpVaryPair *pairs, size_t pair_count, size_t count,
                    CpVaryFactor *factor);
/* The values of one sample, each with the unit of its nominal value and inside
 * its bounds. factor is from cp_vary_factor. */
bool cp_vary_sample(const CpVaryStudy *study, const CpVaryFactor *factor,
                    size_t sample, CpQuantity values[CP_VARY_MAX_PARAMETERS]);

/* vary_stats.c */

/* Percentiles 1, 5, 50, 95 and 99, with a straight line between two ranks. A
 * bin has its low end and not its high end; the last bin has both. If all
 * values are equal, all are in the first bin. deviation divides by count - 1,
 * and is 0 for one value. */
typedef struct {
    size_t count;
    double min;
    double max;
    double mean;
    double deviation;
    double percentiles[CP_VARY_PERCENTILES];
    size_t bins[CP_VARY_BINS];
} CpVarySummary;
/* Sort values, and summarize them. False without a value, or with one that is
 * not finite. */
bool cp_vary_summarize(double *values, size_t count, CpVarySummary *out);
/* The exact interval of Clopper and Pearson with 95 percent confidence: 2.5
 * percent on each side. low rounds down and high rounds up to a millionth. */
typedef struct {
    double low;
    double high;
} CpVaryInterval;
bool cp_vary_interval(size_t passed, size_t count, CpVaryInterval *out);

/* Results */

typedef enum {
    CP_VARY_COMPLETE = 0,
    CP_VARY_CANCELLED = 1,
    CP_VARY_TIME_LIMIT = 2,
    /* An invalid input or an error stopped the study before the samples. */
    CP_VARY_NOT_RUN = 3
} CpVaryStatus;

/* One simulation: state and reason as in the report of the simulation. A
 * sample that did not run has CP_SIM_REASON_NOT_RUN. */
typedef struct {
    CpQuantity values[CP_VARY_MAX_PARAMETERS];
    CpEvidenceState state;
    CpSimReason reason;
    bool has_measured;
    CpQuantity measured;
    bool has_margin;
    CpQuantity margin;
    char detail[CP_SIM_DETAIL_CAP];
} CpVaryResult;

/* One parameter at each bound, and all others at their nominal value. change
 * is the measured value at max less that at min. rank 1 has the largest
 * change, equal changes have equal ranks, and 0 is for a missing value. */
typedef struct {
    CpVaryResult low;
    CpVaryResult high;
    bool has_change;
    CpQuantity change;
    unsigned rank;
} CpVarySensitivity;

/* A verification method that is not a simulation. It stays necessary. */
typedef struct {
    size_t requirement;
    size_t method;
} CpVaryRequired;

typedef enum {
    CP_VARY_REPLAY_NONE = 0,      /* No earlier result was given. */
    CP_VARY_REPLAY_EQUAL = 1,     /* Each sample is inside the tolerance. */
    CP_VARY_REPLAY_DIFFERENT = 2,
    CP_VARY_REPLAY_INCOMPLETE = 3 /* One of the two studies is not complete. */
} CpVaryReplayState;

typedef struct {
    CpVaryReplayState state;
    size_t compared;
    size_t different;
    size_t first_different; /* The number of the sample from 1, or 0. */
    bool has_largest;
    CpQuantity largest; /* The largest difference of a measured value. */
} CpVaryReplay;

/* What makes two studies equal, apart from the samples. Each text is a hash, a
 * version or a name. */
typedef struct {
    char study[CP_SIM_HASH_CAP];
    char bench[CP_SIM_HASH_CAP];
    char requirements[CP_SIM_HASH_CAP];
    char models[CP_SIM_HASH_CAP]; /* Of the hashes of all model files. */
    char design[CP_SIM_HASH_CAP];
    char kicad[CP_NAME_CAP]; /* The program that made the netlist. */
    char solver[CP_NAME_CAP];
    char generator[CP_SIM_ID_CAP];
    char engine[CP_SIM_ID_CAP]; /* The version of Copperline. */
} CpVaryIdentity;

typedef struct {
    CpVaryStudy study;
    CpVaryIdentity identity;
    CpVaryStatus status;
    CpVaryResult nominal;
    CpVarySensitivity sensitivity[CP_VARY_MAX_PARAMETERS];
    CpVaryResult samples[CP_VARY_MAX_RUNS];
    size_t executed; /* The samples from 0 to executed - 1 have run. */
    /* The circuit has no complete model, so no simulation can start. */
    bool blocked;
    char samples_hash[CP_SIM_HASH_CAP];
    CpVaryReplay replay;
    CpVaryRequired required[CP_VARY_MAX_REQUIRED];
    size_t required_count;
    CpEvidenceState corners; /* The verdict of all corners of the bench. */
    size_t corner_runs;
    size_t corner_failures;
    size_t corner_open;
} CpVaryRun;

/* vary_samples.c: the file samples.csv, and the comparison with an earlier
 * one. The first line starts with '#' and has the identity. */
bool cp_vary_samples_write(const CpVaryRun *run, CpSink *sink);
typedef struct {
    CpVaryIdentity identity;
    size_t requested;
    size_t executed;
    size_t parameter_count;
    char columns[CP_SIM_HASH_CAP]; /* As from cp_vary_columns. */
    CpVaryResult samples[CP_VARY_MAX_RUNS]; /* Without detail. */
} CpVaryEarlier;
/* The hash of the names and the units of the parameters. The file has them
 * only for a person, so a caller must compare them with those of its study. */
bool cp_vary_columns(const CpVaryStudy *study, char out[CP_SIM_HASH_CAP]);
/* Read a file that cp_vary_samples_write wrote. Refuse each other text. */
bool cp_vary_samples_read(const char *text, size_t length,
                          CpVaryEarlier *earlier, CpError *error);
/* The name of the first member that is different, or NULL. */
const char *cp_vary_identity_differs(const CpVaryIdentity *left,
                                     const CpVaryIdentity *right);
/* Two samples agree if their state, their reason and their values are equal,
 * the measured values differ by at most the tolerance of the study, and the
 * margins by at most the tolerance and one millionth of the unit. */
void cp_vary_compare(const CpVaryEarlier *earlier, CpVaryRun *run);

#endif
