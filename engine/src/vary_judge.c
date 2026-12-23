#include "vary_run.h"

/* Counts */

static bool passed(const CpVaryResult *item)
{
    return (bool)(item->state == CP_EVIDENCE_PASS && item->has_measured);
}

void cp_vary_count(const CpVaryRun *run, CpVaryCounts *out)
{
    const CpVaryCounts none = {0U, 0U, 0U, 0U};
    *out = none;
    for (size_t i = 0U; i < run->study.runs && i < (size_t)CP_VARY_MAX_RUNS;
         ++i) {
        const CpVaryResult *item = &run->samples[i];
        if (passed(item)) {
            out->passed++;
        } else if (item->state == CP_EVIDENCE_FAIL) {
            out->violated++;
        } else if (item->reason == CP_SIM_REASON_NOT_RUN) {
            out->not_run++;
        } else {
            out->without_value++;
        }
    }
}

/* Sensitivity */

static uint64_t size_of(int64_t value)
{
    return value < 0 ? (uint64_t)(-(value + 1)) + 1U : (uint64_t)value;
}

static void set_change(CpVarySensitivity *item)
{
    const int64_t low = item->low.measured.value_micro;
    const int64_t high = item->high.measured.value_micro;
    item->rank = 0U;
    /* A difference of two values below this size cannot overflow. */
    item->has_change = (bool)(item->low.has_measured && item->high.has_measured
        && item->low.measured.unit == item->high.measured.unit
        && size_of(low) <= (uint64_t)INT64_MAX / 2U
        && size_of(high) <= (uint64_t)INT64_MAX / 2U);
    item->change.unit = item->low.measured.unit;
    item->change.value_micro = item->has_change ? high - low : 0;
}

void cp_vary_rank(CpVaryRun *run)
{
    const size_t count = run->study.parameter_count;
    for (size_t i = 0U; i < count; ++i) {
        set_change(&run->sensitivity[i]);
    }
    for (size_t i = 0U; i < count; ++i) {
        CpVarySensitivity *item = &run->sensitivity[i];
        unsigned larger = 0U;
        for (size_t k = 0U; k < count; ++k) {
            const CpVarySensitivity *other = &run->sensitivity[k];
            larger += other->has_change
                && size_of(other->change.value_micro)
                    > size_of(item->change.value_micro) ? 1U : 0U;
        }
        item->rank = item->has_change ? larger + 1U : 0U;
    }
}

/* Verdict */

typedef struct {
    bool failed;
    bool open;
} Found;

static void look(const CpVaryResult *item, Found *found)
{
    found->failed = (bool)(found->failed || item->state == CP_EVIDENCE_FAIL);
    found->open = (bool)(found->open
        || (item->state != CP_EVIDENCE_FAIL && !passed(item)));
}

static Found look_at_all(const CpVaryRun *run)
{
    CpVaryCounts counts;
    Found found = {(bool)(run->corners == CP_EVIDENCE_FAIL
                          || run->corner_failures > 0U),
                   (bool)(run->corner_runs == 0U || run->corner_open > 0U
                          || run->status != CP_VARY_COMPLETE
                          || run->study.runs == 0U
                          || run->study.parameter_count == 0U
                          || run->replay.state == CP_VARY_REPLAY_INCOMPLETE)};
    look(&run->nominal, &found);
    for (size_t i = 0U; i < run->study.parameter_count; ++i) {
        look(&run->sensitivity[i].low, &found);
        look(&run->sensitivity[i].high, &found);
    }
    cp_vary_count(run, &counts);
    found.failed = (bool)(found.failed || counts.violated > 0U);
    found.open = (bool)(found.open || counts.without_value > 0U
                        || counts.not_run > 0U);
    return found;
}

bool cp_vary_complete(const CpVaryRun *run)
{
    return (bool)!look_at_all(run).open;
}

CpEvidenceState cp_vary_verdict(const CpVaryRun *run)
{
    const Found found = look_at_all(run);
    if (found.failed) {
        return CP_EVIDENCE_FAIL;
    }
    return !found.open && run->corners == CP_EVIDENCE_PASS
            && run->study.review == CP_VARY_REVIEW_CURRENT
            && (run->replay.state == CP_VARY_REPLAY_NONE
                || run->replay.state == CP_VARY_REPLAY_EQUAL)
        ? CP_EVIDENCE_PASS : CP_EVIDENCE_NOT_CHECKED;
}

/* Yield */

/* The number is from 0 to 1, and it is a whole number of millionths. */
static int64_t to_micro(double part)
{
    return (int64_t)(part * 1000000.0 + 0.5);
}

/* A sample without a value can be a pass or a violation. So the lower end
 * counts it as a violation, and the upper end counts it as a pass. */
bool cp_vary_yield(const CpVaryRun *run, CpVaryYield *out)
{
    CpVaryCounts counts;
    CpVaryInterval lower;
    CpVaryInterval upper;
    const size_t all = run->study.runs;
    const CpVaryYield none = {"unreviewed", 0, 0, 0};
    *out = none;
    if (run->status != CP_VARY_COMPLETE) {
        out->reason = run->status == CP_VARY_CANCELLED ? "cancelled"
            : (run->status == CP_VARY_TIME_LIMIT ? "time_limit" : "not_run");
        return true;
    }
    if (run->blocked) {
        out->reason = "no_model";
        return true;
    }
    if (run->study.review != CP_VARY_REVIEW_CURRENT) {
        return true;
    }
    cp_vary_count(run, &counts);
    if (all == 0U || !cp_vary_interval(counts.passed, all, &lower)
        || !cp_vary_interval(counts.passed + counts.without_value, all,
                             &upper)) {
        return false;
    }
    out->reason = NULL;
    out->estimate = (int64_t)((counts.passed * 2000000U + all) / (2U * all));
    out->low = to_micro(lower.low);
    out->high = to_micro(upper.high);
    return true;
}
