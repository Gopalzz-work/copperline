#include "stress_eval.h"
#include "text.h"

/* Traces */

/* A count above the size of the table means that there are more blockers. */
static void add_blocker(CpStressTrace *trace, const CpStressBlocker *blocker)
{
    size_t stored = trace->blocker_count < (size_t)CP_STRESS_MAX_BLOCKERS
        ? trace->blocker_count : (size_t)CP_STRESS_MAX_BLOCKERS;
    for (size_t i = 0U; i < stored; ++i) {
        const CpStressBlocker *known = &trace->blockers[i];
        if (known->code == blocker->code && known->rail == blocker->rail
            && cp_text_is(known->subject, blocker->subject)) {
            return;
        }
    }
    if (stored < (size_t)CP_STRESS_MAX_BLOCKERS) {
        trace->blockers[stored] = *blocker;
    }
    trace->blocker_count = stored + 1U;
}

void cp_stress_block(CpStressTrace *trace, CpStressCode code,
                     const char *subject)
{
    CpStressBlocker blocker = {code, CP_RAIL_CODE_NONE, {0}};
    CpText text;
    cp_text_init(&text, blocker.subject, sizeof blocker.subject);
    cp_text_add(&text, subject);
    add_blocker(trace, &blocker);
}

void cp_stress_merge(CpStressTrace *trace, const CpStressTrace *other)
{
    size_t stored = other->blocker_count < (size_t)CP_STRESS_MAX_BLOCKERS
        ? other->blocker_count : (size_t)CP_STRESS_MAX_BLOCKERS;
    for (size_t i = 0U; i < (size_t)CP_STRESS_USED_WORDS; ++i) {
        trace->used[i] |= other->used[i];
    }
    for (size_t i = 0U; i < (size_t)CP_RAIL_INPUT_WORDS; ++i) {
        trace->rail_used[i] |= other->rail_used[i];
    }
    trace->assumptions |= other->assumptions;
    trace->rail_assumptions |= other->rail_assumptions;
    for (size_t i = 0U; i < stored; ++i) {
        add_blocker(trace, &other->blockers[i]);
    }
    trace->blocker_count = other->blocker_count > stored
        ? (size_t)CP_STRESS_MAX_BLOCKERS + 1U : trace->blocker_count;
}

void cp_stress_merge_rail(CpStressTrace *trace, const CpRailTrace *other)
{
    size_t stored = other->blocker_count < (size_t)CP_RAIL_MAX_BLOCKERS
        ? other->blocker_count : (size_t)CP_RAIL_MAX_BLOCKERS;
    for (size_t i = 0U; i < (size_t)CP_RAIL_INPUT_WORDS; ++i) {
        trace->rail_used[i] |= other->used[i];
    }
    trace->rail_assumptions |= other->assumptions;
    for (size_t i = 0U; i < stored; ++i) {
        CpStressBlocker blocker = {CP_STRESS_CODE_RAIL,
                                   other->blockers[i].code, {0}};
        (void)cp_copy(blocker.subject, sizeof blocker.subject,
                      other->blockers[i].subject);
        add_blocker(trace, &blocker);
    }
    trace->blocker_count = other->blocker_count > stored
        ? (size_t)CP_STRESS_MAX_BLOCKERS + 1U : trace->blocker_count;
}

/* Declarations */

static void subject_of(const CpStressDeclaration *d, const char *item, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *point, char out[CP_RAIL_ID_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_RAIL_ID_CAP);
    cp_text_add(&text, cp_stress_kind_name(d->kind));
    cp_text_char(&text, ':');
    cp_text_add(&text, d->id);
    if (item[0] != '\0') {
        cp_text_char(&text, '/');
        cp_text_add(&text, item);
    }
    if (point[0] != '\0') {
        cp_text_char(&text, '/');
        cp_text_add(&text, point);
    }
}

const CpStressDeclaration *cp_stress_read(const CpStressEval *e,
                                          CpStressTrace *trace, int index)
{
    const CpStressDeclaration *d = &e->facts->model.items[index];
    bool evidence = (bool)(d->kind == CP_STRESS_DECL_POLICY
                           || d->kind == CP_STRESS_DECL_NETWORK
                           || d->kind == CP_STRESS_DECL_PROTECTION
                           || d->kind == CP_STRESS_DECL_FAULT);
    const struct {
        bool applies;
        CpStressCode code;
    } rules[] = {
        {(bool)(d->review == CP_RAIL_REVIEW_MISSING),
         CP_STRESS_CODE_UNREVIEWED},
        {(bool)(d->review == CP_RAIL_REVIEW_STALE),
         CP_STRESS_CODE_STALE_REVIEW},
        {(bool)(evidence && d->evidence[0] == '\0'),
         CP_STRESS_CODE_MISSING_EVIDENCE},
        {(bool)(d->kind == CP_STRESS_DECL_EXCLUSION && d->reason[0] == '\0'),
         CP_STRESS_CODE_MISSING_REASON},
        {d->record_incomplete, CP_STRESS_CODE_INCOMPLETE_RECORD},
        {d->number_conflict, CP_STRESS_CODE_PART_NUMBER}
    };
    char subject[CP_RAIL_ID_CAP] = {0};
    subject_of(d, "", "", subject);
    trace->used[(size_t)index / 32U] |= 1U << (unsigned)((unsigned)index % 32U);
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        if (rules[i].applies) {
            cp_stress_block(trace, rules[i].code, subject);
        }
    }
    return d;
}

/* Numbers */

bool cp_stress_states(const CpStressEval *e, int index, CpStressSlot slot, // NOLINT(bugprone-easily-swappable-parameters)
                      int point)
{
    const CpStressModel *m = &e->facts->model;
    const CpRailSpan *span = &m->items[index].numbers;
    for (size_t i = 0U; i < span->count; ++i) {
        const CpStressNumber *n = &m->numbers[span->start + i];
        if (n->slot == slot && (n->cases & (1U << (unsigned)point)) != 0U) {
            return true;
        }
    }
    return false;
}

static CpStressCode number_problem(const CpStressNumber *n, CpRailNeed need)
{
    bool named = (bool)(n->list != CP_STRESS_LIST_NONE);
    if (named && (n->rating_state == CP_RAIL_RATING_MISSING
                  || n->rating_state == CP_RAIL_RATING_NONE)) {
        return CP_STRESS_CODE_MISSING_RATING;
    }
    if (n->rating_state == CP_RAIL_RATING_CONFLICT) {
        return CP_STRESS_CODE_CONFLICTING;
    }
    if (n->evidence[0] == '\0') {
        return CP_STRESS_CODE_MISSING_EVIDENCE;
    }
    if (n->points.count > 0U) {
        return CP_STRESS_CODE_NONE;
    }
    bool low = (bool)(((unsigned)need & (unsigned)CP_RAIL_NEED_LOW) != 0U);
    bool high = (bool)(((unsigned)need & (unsigned)CP_RAIL_NEED_HIGH) != 0U);
    return (low && !n->has_low) || (high && !n->has_high)
        ? CP_STRESS_CODE_MISSING_BOUND : CP_STRESS_CODE_NONE;
}

static bool same_number(const CpStressNumber *a, const CpStressNumber *b)
{
    return (bool)(a->has_low == b->has_low && a->has_high == b->has_high
                  && a->low == b->low && a->high == b->high);
}

bool cp_stress_number(const CpStressEval *e, CpStressTrace *trace,
                      const CpStressAsk *ask, CpStressRange *out, int *at)
{
    const CpStressModel *m = &e->facts->model;
    const CpStressDeclaration *d = &m->items[ask->declaration];
    const CpStressNumber *found = NULL;
    char subject[CP_RAIL_ID_CAP] = {0};
    bool good = true;
    subject_of(d, cp_stress_slot_name(ask->slot),
               cp_operating_point_name((CpOperatingPoint)ask->point), subject);
    *out = (CpStressRange){0, 0};
    *at = CP_STRESS_NONE;
    for (size_t i = 0U; i < d->numbers.count; ++i) {
        const CpStressNumber *n = &m->numbers[d->numbers.start + i];
        if (n->slot != ask->slot
            || (n->cases & (1U << (unsigned)ask->point)) == 0U) {
            continue;
        }
        CpStressCode problem = number_problem(n, ask->need);
        if (problem == CP_STRESS_CODE_NONE && found != NULL
            && !same_number(found, n)) {
            problem = CP_STRESS_CODE_CONFLICTING;
        }
        if (problem != CP_STRESS_CODE_NONE) {
            cp_stress_block(trace, problem, subject);
            good = false;
        }
        found = n;
        *at = (int)(d->numbers.start + i);
    }
    if (found == NULL) {
        cp_stress_block(trace, CP_STRESS_CODE_MISSING_NUMBER, subject);
        return false;
    }
    if (found->conditions[0] != '\0') {
        trace->assumptions |= (unsigned)CP_STRESS_ASSUME_CONDITIONS;
    }
    *out = (CpStressRange){found->low, found->high};
    return good;
}

bool cp_stress_case_used(const CpStressEval *e, int point)
{
    return cp_rail_case_used(&e->rails, point);
}

bool cp_stress_ambient(const CpStressEval *e, CpStressTrace *trace, int point,
                       CpStressRange *out)
{
    int index = cp_stress_find(&e->facts->model, CP_STRESS_DECL_ENVIRONMENT,
                               "ambient");
    int at = CP_STRESS_NONE;
    *out = (CpStressRange){0, 0};
    if (index < 0) {
        cp_stress_block(trace, CP_STRESS_CODE_MISSING_AMBIENT, "environment");
        return false;
    }
    (void)cp_stress_read(e, trace, index);
    const CpStressAsk ask = {index, CP_STRESS_SLOT_AMBIENT, point,
                             CP_RAIL_NEED_BOTH};
    return cp_stress_number(e, trace, &ask, out, &at);
}

/* Results */

static void write_id(const CpStressKey *key, char out[CP_RAIL_ID_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_RAIL_ID_CAP);
    cp_text_add(&text, key->kind);
    cp_text_char(&text, ':');
    cp_text_add(&text, key->subject);
    if (key->item[0] != '\0') {
        cp_text_char(&text, '/');
        cp_text_add(&text, key->item);
    }
    if (key->pin[0] != '\0') {
        cp_text_char(&text, '.');
        cp_text_add(&text, key->pin);
    }
    if (key->point >= 0) {
        cp_text_char(&text, '/');
        cp_text_add(&text,
                    cp_operating_point_name((CpOperatingPoint)key->point));
    }
}

/* Keep the first identifier that an earlier result has too. */
static void find_repeated(CpStressCheck *check, const char *id)
{
    for (size_t i = 0U; check->repeated[0] == '\0' && i < check->result_count;
         ++i) {
        if (cp_text_is(check->results[i].id, id)) {
            (void)cp_copy(check->repeated, sizeof check->repeated, id);
        }
    }
}

CpStressResult *cp_stress_begin(const CpStressEval *e, const CpStressKey *key)
{
    CpStressCheck *check = e->check;
    if (check->result_count >= (size_t)CP_STRESS_MAX_RESULTS) {
        check->overflow = true;
        return NULL;
    }
    CpStressResult *r = &check->results[check->result_count];
    cp_zero_bytes(r, sizeof *r);
    write_id(key, r->id);
    find_repeated(check, r->id);
    r->point = key->point;
    r->number = CP_STRESS_NONE;
    r->curve = CP_STRESS_NONE;
    r->policy = CP_STRESS_NONE;
    r->fault = CP_STRESS_NONE;
    r->protection = CP_STRESS_NONE;
    check->result_count++;
    return r;
}

void cp_stress_finish(CpStressResult *r, CpStressCode reason)
{
    /* Without a comparison there is no pass. */
    if (r->trace.blocker_count == 0U && reason == CP_STRESS_CODE_NONE
        && !r->measured) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_OVERFLOW, r->id);
    }
    if (r->trace.blocker_count > 0U) {
        r->state = CP_EVIDENCE_NOT_CHECKED;
        r->reason = r->trace.blockers[0].code;
        r->measured = false;
        r->has_nominal = false;
        return;
    }
    r->reason = reason;
    r->state = reason == CP_STRESS_CODE_NONE ? CP_EVIDENCE_PASS
                                             : CP_EVIDENCE_FAIL;
}

void cp_stress_not_applicable(CpStressResult *r, CpStressCode reason)
{
    if (r->trace.blocker_count > 0U) {
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return;
    }
    r->state = CP_EVIDENCE_NOT_APPLICABLE;
    r->reason = reason;
}

void cp_stress_compare(CpStressResult *r, const int64_t pair[2], bool minimum,
                       CpDimension dimension, CpStressCode reason)
{
    int64_t margin = 0;
    if (!cp_rail_subtract(minimum ? pair[0] : pair[1],
                          minimum ? pair[1] : pair[0], &margin)) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_OVERFLOW, r->id);
    }
    r->dimension = dimension;
    r->measured = true;
    r->limit_is_minimum = minimum;
    r->value = pair[0];
    r->limit = pair[1];
    r->margin = margin;
    cp_stress_finish(r, margin < 0 ? reason : CP_STRESS_CODE_NONE);
}

void cp_stress_compare_range(CpStressResult *r, const CpStressRange *value,
                             const CpStressRange *limit, CpDimension dimension,
                             const CpStressCode reasons[2])
{
    int64_t low = 0;
    int64_t high = 0;
    if (!cp_rail_subtract(value->low, limit->low, &low)
        || !cp_rail_subtract(limit->high, value->high, &high)) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_OVERFLOW, r->id);
    }
    bool minimum = (bool)(low < high);
    const int64_t pair[2] = {minimum ? value->low : value->high,
                             minimum ? limit->low : limit->high};
    cp_stress_compare(r, pair, minimum, dimension, reasons[minimum ? 0 : 1]);
}

/* The voltages and the currents come from the rail check, so a rail check that
 * fails or is not complete has the same effect here. */
static void count_results(const CpRailCheck *rails, CpStressCheck *check)
{
    for (size_t i = 0U; i < check->result_count; ++i) {
        switch (check->results[i].state) {
        case CP_EVIDENCE_PASS: check->counts.pass++; break;
        case CP_EVIDENCE_FAIL: check->counts.fail++; break;
        case CP_EVIDENCE_NOT_APPLICABLE: check->counts.not_applicable++; break;
        case CP_EVIDENCE_NOT_CHECKED:
        case CP_EVIDENCE_WAIVED:
        default: check->counts.not_checked++; break;
        }
    }
    check->complete = (bool)(!check->overflow && rails->complete
        && check->counts.not_checked == 0U
        && check->counts.pass + check->counts.fail > 0U);
    check->ok = (bool)(check->complete && rails->ok
                       && check->counts.fail == 0U);
}

void cp_stress_evaluate(CpStressRun *run)
{
    if (run == NULL) {
        return;
    }
    const CpStressEval eval = {
        {&run->rails.facts, NULL, &run->rails.check}, &run->facts, &run->check};
    run->check.result_count = 0U;
    run->check.overflow = false;
    run->check.repeated[0] = '\0';
    cp_zero_bytes(&run->check.counts, sizeof run->check.counts);
    cp_stress_check_ambient(&eval);
    cp_stress_check_parts(&eval);
    cp_stress_check_networks(&eval);
    cp_stress_check_faults(&eval);
    cp_stress_check_scope(&eval);
    count_results(&run->rails.check, &run->check);
}
