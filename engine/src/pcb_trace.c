#include "pcb_eval.h"
#include "text.h"

/* Traces */

void cp_pcb_block(CpPcbTrace *trace, CpPcbCode code, const char *subject)
{
    size_t stored = trace->blocker_count < (size_t)CP_PCB_MAX_BLOCKERS
        ? trace->blocker_count : (size_t)CP_PCB_MAX_BLOCKERS;
    for (size_t i = 0U; i < stored; ++i) {
        if (trace->blockers[i].code == code
            && cp_text_is(trace->blockers[i].subject, subject)) {
            return;
        }
    }
    if (stored < (size_t)CP_PCB_MAX_BLOCKERS) {
        CpText text;
        CpPcbBlocker *blocker = &trace->blockers[stored];
        blocker->code = code;
        cp_text_init(&text, blocker->subject, sizeof blocker->subject);
        cp_text_add(&text, subject);
    }
    trace->blocker_count++;
}

void cp_pcb_block_item(const CpPcbEval *e, CpPcbTrace *trace, CpPcbCode code, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t item, const char *member)
{
    char subject[CP_PCB_ID_CAP] = {0};
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, cp_pcb_item_name(e->model->items[item].kind));
    cp_text_char(&text, ':');
    cp_text_add(&text, e->model->items[item].id);
    if (member[0] != '\0') {
        cp_text_char(&text, '/');
        cp_text_add(&text, member);
    }
    cp_pcb_block(trace, code, subject);
}

void cp_pcb_merge(CpPcbTrace *trace, const CpPcbTrace *other)
{
    for (size_t i = 0U; i < (size_t)CP_PCB_ITEM_WORDS; ++i) {
        trace->used[i] |= other->used[i];
    }
    trace->assumptions |= other->assumptions;
    size_t stored = other->blocker_count < (size_t)CP_PCB_MAX_BLOCKERS
        ? other->blocker_count : (size_t)CP_PCB_MAX_BLOCKERS;
    for (size_t i = 0U; i < stored; ++i) {
        cp_pcb_block(trace, other->blockers[i].code,
                     other->blockers[i].subject);
    }
    trace->blocker_count += other->blocker_count - stored;
}

void cp_pcb_use(const CpPcbEval *e, CpPcbTrace *trace, size_t item)
{
    const CpPcbItem *found = &e->model->items[item];
    trace->used[item / 32U] |= 1U << (unsigned)(item % 32U);
    if (found->review == CP_RAIL_REVIEW_MISSING) {
        cp_pcb_block_item(e, trace, CP_PCB_CODE_UNREVIEWED, item, "");
    } else if (found->review == CP_RAIL_REVIEW_STALE) {
        cp_pcb_block_item(e, trace, CP_PCB_CODE_STALE_REVIEW, item, "");
    }
    if (found->evidence[0] == '\0') {
        cp_pcb_block_item(e, trace, CP_PCB_CODE_MISSING_EVIDENCE, item, "");
    }
}

bool cp_pcb_need(const CpPcbEval *e, CpPcbTrace *trace, size_t item,
                 const CpPcbNumber *number, const char *member,
                 CpPcbCode missing)
{
    if (!number->stated || !number->has_high) {
        cp_pcb_block_item(e, trace, missing, item, member);
        return false;
    }
    if (number->evidence[0] == '\0') {
        cp_pcb_block_item(e, trace, CP_PCB_CODE_MISSING_EVIDENCE, item, member);
        return false;
    }
    return true;
}

bool cp_pcb_process_limit(const CpPcbEval *e, CpPcbTrace *trace,
                          CpPcbLimitKind kind, int64_t *min)
{
    const CpPcbLimit *limit = &e->model->limits[kind];
    if (!limit->stated) {
        cp_pcb_block(trace, CP_PCB_CODE_MISSING_PROCESS_LIMIT,
                     cp_pcb_limit_name(kind));
        return false;
    }
    cp_pcb_use(e, trace, limit->item);
    *min = limit->min;
    return true;
}

/* Results */

CpPcbResult *cp_pcb_begin(const CpPcbEval *e, CpPcbResultKind kind,
                          const char *prefix, const char *first, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *second)
{
    CpPcbCheck *check = e->check;
    if (check->result_count >= (size_t)CP_PCB_MAX_RESULTS) {
        check->overflow = true;
        return NULL;
    }
    CpPcbResult *r = &check->results[check->result_count];
    check->result_count++;
    cp_zero_bytes(r, sizeof *r);
    CpText text;
    cp_text_init(&text, r->id, sizeof r->id);
    cp_text_add(&text, prefix);
    cp_text_char(&text, ':');
    cp_text_add(&text, first);
    if (second[0] != '\0') {
        cp_text_char(&text, '/');
        cp_text_add(&text, second);
    }
    r->kind = kind;
    r->index = CP_PCB_NONE;
    r->other = CP_PCB_NONE;
    r->net = CP_PCB_NONE;
    r->other_net = CP_PCB_NONE;
    int64_t *const numbers[] = {&r->minimum, &r->maximum, &r->preferred,
        &r->by_heating, &r->by_drop, &r->by_voltage, &r->by_process,
        &r->current, &r->difference};
    for (size_t i = 0U; i < sizeof numbers / sizeof numbers[0]; ++i) {
        *numbers[i] = CP_PCB_NONE;
    }
    return r;
}

static void digest_number(uint64_t *hash, int64_t value)
{
    unsigned char bytes[8];
    uint64_t bits = (uint64_t)value;
    for (size_t i = 0U; i < sizeof bytes; ++i) {
        bytes[i] = (unsigned char)(bits & 0xFFU);
        bits >>= 8U;
    }
    cp_hash_fnv1a_update(hash, bytes, sizeof bytes);
}

/* The inputs of the result: its items, their reviews and the values that come
 * from the rail check. */
static uint64_t digest_inputs(const CpPcbEval *e, const CpPcbResult *r)
{
    uint64_t hash = 14695981039346656037ULL;
    cp_part_digest_text(&hash, r->id);
    for (size_t i = 0U; i < e->model->item_count; ++i) {
        if ((r->trace.used[i / 32U] & (1U << (unsigned)(i % 32U))) != 0U) {
            cp_part_digest_text(&hash, e->model->items[i].digest);
            digest_number(&hash, (int64_t)e->model->items[i].review);
        }
    }
    digest_number(&hash, r->current);
    digest_number(&hash, r->difference);
    cp_part_digest_text(&hash, r->source);
    for (size_t i = 0U; i < r->trace.blocker_count
                        && i < (size_t)CP_PCB_MAX_BLOCKERS; ++i) {
        digest_number(&hash, (int64_t)r->trace.blockers[i].code);
        cp_part_digest_text(&hash, r->trace.blockers[i].subject);
    }
    return hash;
}

void cp_pcb_finish(const CpPcbEval *e, CpPcbResult *result, CpPcbCode reason)
{
    CpPcbCounts *counts = &e->check->counts;
    result->trace.digest = digest_inputs(e, result);
    result->reason = reason;
    if (result->trace.blocker_count > 0U) {
        result->state = CP_EVIDENCE_NOT_CHECKED;
        result->reason = result->trace.blockers[0].code;
        result->minimum = CP_PCB_NONE;
        counts->not_checked++;
    } else if (result->kind == CP_PCB_RESULT_OBLIGATION) {
        result->state = CP_EVIDENCE_NOT_CHECKED;
        counts->obligations++;
    } else if (reason != CP_PCB_CODE_NONE) {
        result->state = CP_EVIDENCE_FAIL;
        counts->fail++;
    } else {
        result->state = CP_EVIDENCE_PASS;
        counts->pass++;
    }
}

CpPcbCode cp_pcb_compare(const CpPcbResult *result)
{
    if (result->maximum >= 0 && result->minimum > result->maximum) {
        return CP_PCB_CODE_CONFLICTING_BOUNDS;
    }
    if (result->preferred >= 0 && result->preferred < result->minimum) {
        return CP_PCB_CODE_PREFERRED_BELOW_MINIMUM;
    }
    if (result->preferred >= 0 && result->maximum >= 0
        && result->preferred > result->maximum) {
        return CP_PCB_CODE_PREFERRED_ABOVE_MAXIMUM;
    }
    return CP_PCB_CODE_NONE;
}

const CpPcbResult *cp_pcb_find(const CpPcbCheck *check, CpPcbResultKind kind, // NOLINT(bugprone-easily-swappable-parameters)
                               int index, int other)
{
    for (size_t i = 0U; check != NULL && i < check->result_count; ++i) {
        const CpPcbResult *r = &check->results[i];
        if (r->kind == kind && r->index == index && r->other == other) {
            return r;
        }
    }
    return NULL;
}
