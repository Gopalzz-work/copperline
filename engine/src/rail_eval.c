#include "rail_eval.h"
#include "text.h"

/* Traces */

void cp_rail_mark(const CpRailEval *e, CpRailTrace *trace,
                  CpRailInputKind kind, size_t index)
{
    size_t at = e->check->input_start[kind] + index;
    if (at < (size_t)CP_RAIL_MAX_INPUTS) {
        trace->used[at / 32U] |= 1U << (unsigned)(at % 32U);
    }
}

void cp_rail_block(CpRailTrace *trace, CpRailCode code, const char *subject)
{
    size_t stored = trace->blocker_count < (size_t)CP_RAIL_MAX_BLOCKERS
        ? trace->blocker_count : (size_t)CP_RAIL_MAX_BLOCKERS;
    for (size_t i = 0U; i < stored; ++i) {
        if (trace->blockers[i].code == code
            && cp_text_is(trace->blockers[i].subject, subject)) {
            return;
        }
    }
    if (stored < (size_t)CP_RAIL_MAX_BLOCKERS) {
        CpText text;
        CpRailBlocker *blocker = &trace->blockers[stored];
        blocker->code = code;
        cp_text_init(&text, blocker->subject, sizeof blocker->subject);
        cp_text_add(&text, subject);
    }
    trace->blocker_count++;
}

void cp_rail_block_input(const CpRailEval *e, CpRailTrace *trace,
                         CpRailCode code, CpRailInputKind kind, size_t index)
{
    cp_rail_block(trace, code,
                  e->check->inputs[e->check->input_start[kind] + index].id);
}

void cp_rail_block_pin(const CpRailFacts *facts, CpRailTrace *trace,
                       CpRailCode code, int pin) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpCircuitPin *p = &facts->graph.pins[pin];
    char subject[CP_RAIL_ID_CAP] = {0};
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, "component:");
    cp_text_add(&text, facts->graph.components[p->component_index]
                           .source_component_id);
    cp_text_char(&text, '/');
    cp_text_add(&text, p->number);
    cp_rail_block(trace, code, subject);
}

bool cp_rail_signal_type(CpPinType type)
{
    return (bool)(type == CP_PIN_INPUT || type == CP_PIN_OUTPUT
                  || type == CP_PIN_BIDIRECTIONAL || type == CP_PIN_TRI_STATE
                  || type == CP_PIN_OPEN_COLLECTOR
                  || type == CP_PIN_OPEN_EMITTER
                  || type == CP_PIN_UNSPECIFIED);
}

void cp_rail_merge(CpRailTrace *trace, const CpRailTrace *other)
{
    for (size_t i = 0U; i < (size_t)CP_RAIL_INPUT_WORDS; ++i) {
        trace->used[i] |= other->used[i];
    }
    trace->assumptions |= other->assumptions;
    size_t stored = other->blocker_count < (size_t)CP_RAIL_MAX_BLOCKERS
        ? other->blocker_count : (size_t)CP_RAIL_MAX_BLOCKERS;
    for (size_t i = 0U; i < stored; ++i) {
        cp_rail_block(trace, other->blockers[i].code,
                      other->blockers[i].subject);
    }
    trace->blocker_count += other->blocker_count - stored;
}

/* Declarations */

static bool needs_evidence(CpRailDeclKind kind)
{
    return (bool)(kind != CP_RAIL_DECL_RETURN && kind != CP_RAIL_DECL_LOAD
                  && kind != CP_RAIL_DECL_EXCLUSION);
}

#define SLOT(slot) (1U << (unsigned)(slot))
#define CAPACITY (SLOT(CP_RAIL_CONTINUOUS) | SLOT(CP_RAIL_STARTUP) \
                  | SLOT(CP_RAIL_PEAK))
#define LIMITS (SLOT(CP_RAIL_INPUT_MAX) | SLOT(CP_RAIL_UNPOWERED_MAX))
#define THRESHOLDS (SLOT(CP_RAIL_VIH) | SLOT(CP_RAIL_VIL))
#define LEVELS (SLOT(CP_RAIL_VOH) | SLOT(CP_RAIL_VOL))

/* The numbers that the rules use for the kind of a source or the role of a
 * port. The reader accepts only numbers that a rule uses for the other
 * declarations. */
static unsigned used_slots(const CpRailDeclaration *d)
{
    static const unsigned sources[] = {0U,
        [CP_RAIL_EXTERNAL] = CAPACITY | SLOT(CP_RAIL_VOLTAGE),
        [CP_RAIL_LINEAR] = CAPACITY | SLOT(CP_RAIL_VOLTAGE)
            | SLOT(CP_RAIL_SUPPLY) | SLOT(CP_RAIL_DROPOUT)
            | SLOT(CP_RAIL_QUIESCENT),
        [CP_RAIL_SWITCHING] = CAPACITY | SLOT(CP_RAIL_VOLTAGE)
            | SLOT(CP_RAIL_SUPPLY) | SLOT(CP_RAIL_DROPOUT)
            | SLOT(CP_RAIL_QUIESCENT) | SLOT(CP_RAIL_EFFICIENCY),
        [CP_RAIL_SWITCH] = CAPACITY | SLOT(CP_RAIL_DROP)
            | SLOT(CP_RAIL_SUPPLY) | SLOT(CP_RAIL_QUIESCENT),
        [CP_RAIL_PASS] = CAPACITY | SLOT(CP_RAIL_DROP) | SLOT(CP_RAIL_SUPPLY)};
    static const unsigned ports[] = {0U,
        [CP_RAIL_INPUT] = LIMITS | THRESHOLDS,
        [CP_RAIL_OUTPUT] = LIMITS | LEVELS,
        [CP_RAIL_OPEN_DRAIN] = LIMITS | SLOT(CP_RAIL_VOL),
        [CP_RAIL_TRI_STATE] = LIMITS | LEVELS,
        [CP_RAIL_BIDIRECTIONAL] = LIMITS | LEVELS | THRESHOLDS,
        [CP_RAIL_PULL_UP] = SLOT(CP_RAIL_DROP),
        [CP_RAIL_OPEN_DRAIN_IO] = LIMITS | THRESHOLDS | SLOT(CP_RAIL_VOL)};
    if (d->kind == CP_RAIL_DECL_SOURCE
        && d->choice < sizeof sources / sizeof sources[0]) {
        return sources[d->choice];
    }
    /* The time of a rail starts at an event. */
    if (d->kind == CP_RAIL_DECL_RAIL && d->after[0] == '\0') {
        return 0U;
    }
    return d->kind == CP_RAIL_DECL_PORT
            && d->choice < sizeof ports / sizeof ports[0]
        ? ports[d->choice] : SLOT(CP_RAIL_SLOT_COUNT) - 1U;
}

/* A number that no rule compares must not stay silent. */
static void block_unused(const CpRailEval *e, CpRailTrace *trace,
                         const CpRailDeclaration *d)
{
    unsigned used = used_slots(d);
    for (size_t i = 0U; i < d->statements.count; ++i) {
        size_t at = d->statements.start + i;
        if ((used & SLOT(e->facts->model.statements[at].slot)) == 0U) {
            cp_rail_mark(e, trace, CP_RAIL_INPUT_STATEMENT, at);
            cp_rail_block_input(e, trace, CP_RAIL_CODE_UNUSED_NUMBER,
                                CP_RAIL_INPUT_STATEMENT, at);
        }
    }
}

const CpRailDeclaration *cp_rail_read(const CpRailEval *e, CpRailTrace *trace,
                                      int index)
{
    const CpRailDeclaration *d = &e->facts->model.items[index];
    const struct {
        bool applies;
        CpRailCode code;
    } rules[] = {
        {(bool)(d->review == CP_RAIL_REVIEW_MISSING), CP_RAIL_CODE_UNREVIEWED},
        {(bool)(d->review == CP_RAIL_REVIEW_STALE), CP_RAIL_CODE_STALE_REVIEW},
        {(bool)(needs_evidence(d->kind) && d->evidence[0] == '\0'),
         CP_RAIL_CODE_MISSING_EVIDENCE},
        {(bool)(d->kind == CP_RAIL_DECL_EXCLUSION && d->reason[0] == '\0'),
         CP_RAIL_CODE_MISSING_EVIDENCE},
        {d->record_incomplete, CP_RAIL_CODE_INCOMPLETE_RECORD},
        {d->number_conflict, CP_RAIL_CODE_PART_NUMBER},
        {d->pin_conflict, CP_RAIL_CODE_PIN_ROLE},
        {d->open_pin, CP_RAIL_CODE_OPEN_PIN},
        {d->split, CP_RAIL_CODE_SPLIT_LOAD}
    };
    cp_rail_mark(e, trace, CP_RAIL_INPUT_DECLARATION, (size_t)index);
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        if (rules[i].applies) {
            cp_rail_block_input(e, trace, rules[i].code,
                                CP_RAIL_INPUT_DECLARATION, (size_t)index);
        }
    }
    block_unused(e, trace, d);
    return d;
}

const CpRailNet *cp_rail_read_net(const CpRailEval *e, CpRailTrace *trace,
                                  int net)
{
    cp_rail_mark(e, trace, CP_RAIL_INPUT_NET, (size_t)net);
    return &e->facts->nets[net];
}

/* Numbers */

bool cp_rail_states(const CpRailEval *e, int index, CpRailSlot slot, int point) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRailModel *m = &e->facts->model;
    const CpRailSpan *span = &m->items[index].statements;
    for (size_t i = 0U; i < span->count; ++i) {
        const CpRailStatement *s = &m->statements[span->start + i];
        if (s->slot == slot && (s->cases & (1U << (unsigned)point)) != 0U) {
            return true;
        }
    }
    return false;
}

bool cp_rail_states_any(const CpRailEval *e, int index, CpRailSlot slot) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (int point = 0; point < (int)CP_OPERATING_COUNT; ++point) {
        if (cp_rail_states(e, index, slot, point)) {
            return true;
        }
    }
    return false;
}

static void block_number(const CpRailEval *e, CpRailTrace *trace, int index, // NOLINT(bugprone-easily-swappable-parameters)
                         CpRailSlot slot, int point)
{
    const CpRailDeclaration *d = &e->facts->model.items[index];
    char subject[CP_RAIL_ID_CAP] = {0};
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, cp_rail_kind_name(d->kind));
    cp_text_char(&text, ':');
    cp_text_add(&text, d->id);
    cp_text_char(&text, '/');
    cp_text_add(&text, cp_rail_slot_name(slot));
    cp_text_char(&text, '/');
    cp_text_add(&text, cp_operating_point_name((CpOperatingPoint)point));
    bool absolute = (bool)(d->absolute_voltage
        && (slot == CP_RAIL_SUPPLY || slot == CP_RAIL_INPUT_MAX
            || slot == CP_RAIL_UNPOWERED_MAX));
    cp_rail_block(trace, absolute ? CP_RAIL_CODE_ABSOLUTE_ONLY
                                  : CP_RAIL_CODE_MISSING_NUMBER, subject);
}

/* Block when the evidence of a number is not usable. */
static bool statement_usable(const CpRailEval *e, CpRailTrace *trace,
                             size_t at, CpRailNeed need) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRailStatement *s = &e->facts->model.statements[at];
    CpRailCode code = CP_RAIL_CODE_NONE;
    if (s->rating_state == CP_RAIL_RATING_MISSING) {
        code = CP_RAIL_CODE_MISSING_RATING;
    } else if (s->rating_state == CP_RAIL_RATING_ABSOLUTE) {
        code = CP_RAIL_CODE_ABSOLUTE_ONLY;
    } else if (s->rating_state == CP_RAIL_RATING_CONFLICT) {
        code = CP_RAIL_CODE_CONFLICTING_SOURCES;
    } else if (s->evidence[0] == '\0') {
        code = CP_RAIL_CODE_MISSING_EVIDENCE;
    } else if ((((unsigned)need & (unsigned)CP_RAIL_NEED_LOW) != 0U
                && !s->has_low)
               || (((unsigned)need & (unsigned)CP_RAIL_NEED_HIGH) != 0U
                   && !s->has_high)) {
        code = CP_RAIL_CODE_MISSING_BOUND;
    }
    if (code != CP_RAIL_CODE_NONE) {
        cp_rail_block_input(e, trace, code, CP_RAIL_INPUT_STATEMENT, at);
    }
    return (bool)(code == CP_RAIL_CODE_NONE);
}

static bool same_value(const CpRailStatement *a, const CpRailStatement *b)
{
    return (bool)(a->has_low == b->has_low && a->has_high == b->has_high
                  && (!a->has_low || a->low == b->low)
                  && (!a->has_high || a->high == b->high)
                  && a->scaled == b->scaled && a->of_supply == b->of_supply);
}

bool cp_rail_number(const CpRailEval *e, CpRailTrace *trace, int index, // NOLINT(bugprone-easily-swappable-parameters)
                    CpRailSlot slot, int point, CpRailNeed need, // NOLINT(bugprone-easily-swappable-parameters)
                    CpRailValue *out)
{
    const CpRailModel *m = &e->facts->model;
    const CpRailSpan *span = &m->items[index].statements;
    const CpRailStatement *found = NULL;
    bool good = true;
    cp_zero_bytes(out, sizeof *out);
    for (size_t i = 0U; i < span->count; ++i) {
        size_t at = span->start + i;
        const CpRailStatement *s = &m->statements[at];
        if (s->slot != slot || (s->cases & (1U << (unsigned)point)) == 0U) {
            continue;
        }
        cp_rail_mark(e, trace, CP_RAIL_INPUT_STATEMENT, at);
        good = (bool)(statement_usable(e, trace, at, need) && good);
        if (found != NULL && !same_value(found, s)) {
            cp_rail_block_input(e, trace, CP_RAIL_CODE_CONFLICTING_SOURCES,
                                CP_RAIL_INPUT_STATEMENT, at);
            good = false;
        }
        found = s;
    }
    if (found == NULL) {
        block_number(e, trace, index, slot, point);
        return false;
    }
    if (found->conditions[0] != '\0') {
        trace->assumptions |= (unsigned)CP_RAIL_ASSUME_CONDITIONS;
    }
    *out = (CpRailValue){found->low, found->high, found->has_low,
                         found->has_high, found->scaled, found->of_supply};
    return good;
}

/* Reuse */

static bool copy_trace(const CpRailEval *e, const CpRailTrace *old,
                       CpRailTrace *trace)
{
    const CpRailCheck *check = e->check;
    *trace = *old;
    for (size_t i = 0U; i < (size_t)CP_RAIL_INPUT_WORDS; ++i) {
        trace->used[i] = 0U;
    }
    for (size_t i = 0U; i < e->previous->input_count; ++i) {
        if ((old->used[i / 32U] & (1U << (unsigned)(i % 32U))) == 0U) {
            continue;
        }
        int at = check->map[i];
        if (at < 0
            || check->inputs[at].digest != e->previous->inputs[i].digest) {
            return false;
        }
        trace->used[(size_t)at / 32U] |= 1U << (unsigned)((unsigned)at % 32U);
    }
    return true;
}

bool cp_rail_reuse_figure(const CpRailEval *e, const CpRailFigure *old,
                          CpRailFigure *figure)
{
    if (old == NULL || !old->done) {
        return false;
    }
    CpRailFigure copy = *old;
    if (!copy_trace(e, &old->trace, &copy.trace)) {
        return false;
    }
    *figure = copy;
    return true;
}

static int find_input(const CpRailCheck *check, const char *id)
{
    for (size_t i = 0U; i < check->input_count; ++i) {
        if (cp_text_is(check->inputs[i].id, id)) {
            return (int)i;
        }
    }
    return CP_RAIL_NONE;
}

static void map_inputs(const CpRailEval *e)
{
    CpRailCheck *check = e->check;
    for (size_t i = 0U; e->previous != NULL && i < e->previous->input_count;
         ++i) {
        const char *id = e->previous->inputs[i].id;
        /* Most inputs keep their position. */
        bool same = (bool)(i < check->input_count
                           && cp_text_is(check->inputs[i].id, id));
        check->map[i] = same ? (int)i : find_input(check, id);
    }
}

/* Results */

static void write_id(const CpRailKey *key, char out[CP_RAIL_ID_CAP])
{
    static const char *const modes[CP_RAIL_MODE_COUNT] = {
        "continuous", "startup", "peak"};
    CpText text;
    cp_text_init(&text, out, (size_t)CP_RAIL_ID_CAP);
    cp_text_add(&text, key->kind);
    cp_text_char(&text, ':');
    cp_text_add(&text, key->subject);
    if (key->item[0] != '\0') {
        cp_text_char(&text, '/');
        cp_text_add(&text, key->item);
    }
    if (key->point >= 0) {
        cp_text_char(&text, '/');
        cp_text_add(&text,
                    cp_operating_point_name((CpOperatingPoint)key->point));
    }
    if (key->mode >= 0 && key->mode < (int)CP_RAIL_MODE_COUNT) {
        cp_text_char(&text, '/');
        cp_text_add(&text, modes[key->mode]);
    }
}

/* Copy the previous result with this identifier if no input changed. */
static bool reuse_result(const CpRailEval *e, const char *id,
                         CpRailResult *result)
{
    for (size_t i = 0U; e->previous != NULL && i < e->previous->result_count;
         ++i) {
        const CpRailResult *old = &e->previous->results[i];
        if (!cp_text_is(old->id, id)) {
            continue;
        }
        int owner = old->requirements;
        *result = *old;
        result->requirements = owner < 0 ? CP_RAIL_NONE : e->check->map[owner];
        return copy_trace(e, &old->trace, &result->trace);
    }
    return false;
}

/* Keep the first identifier that an earlier result has too. */
static void find_repeated(CpRailCheck *check, const char *id)
{
    for (size_t i = 0U; check->repeated[0] == '\0' && i < check->result_count;
         ++i) {
        if (cp_text_is(check->results[i].id, id)) {
            (void)cp_copy(check->repeated, sizeof check->repeated, id);
        }
    }
}

CpRailResult *cp_rail_begin(const CpRailEval *e, const CpRailKey *key)
{
    CpRailCheck *check = e->check;
    if (check->result_count >= (size_t)CP_RAIL_MAX_RESULTS) {
        check->overflow = true;
        return NULL;
    }
    char id[CP_RAIL_ID_CAP] = {0};
    CpRailResult *result = &check->results[check->result_count];
    write_id(key, id);
    find_repeated(check, id);
    check->result_count++;
    if (reuse_result(e, id, result)) {
        return NULL;
    }
    cp_zero_bytes(result, sizeof *result);
    (void)cp_copy(result->id, sizeof result->id, id);
    result->point = key->point;
    result->requirements = CP_RAIL_NONE;
    check->evaluated++;
    return result;
}

void cp_rail_finish(CpRailResult *result, CpRailCode reason)
{
    if (result->trace.blocker_count > 0U) {
        result->state = CP_EVIDENCE_NOT_CHECKED;
        result->reason = result->trace.blockers[0].code;
        result->measured = false;
        return;
    }
    result->reason = reason;
    result->state = reason == CP_RAIL_CODE_NONE ? CP_EVIDENCE_PASS
                                                : CP_EVIDENCE_FAIL;
}

void cp_rail_not_applicable(CpRailResult *result, CpRailCode reason)
{
    cp_rail_finish(result, CP_RAIL_CODE_NONE);
    if (result->state == CP_EVIDENCE_PASS) {
        result->state = CP_EVIDENCE_NOT_APPLICABLE;
        result->reason = reason;
    }
}

void cp_rail_compare(CpRailResult *result, const int64_t pair[2], bool minimum,
                     CpDimension dimension, CpRailCode reason)
{
    int64_t margin = 0;
    if (!cp_rail_subtract(minimum ? pair[0] : pair[1],
                          minimum ? pair[1] : pair[0], &margin)) {
        cp_rail_block(&result->trace, CP_RAIL_CODE_OVERFLOW, result->id);
    }
    result->dimension = dimension;
    result->measured = true;
    result->limit_is_minimum = minimum;
    result->value = pair[0];
    result->limit = pair[1];
    result->margin = margin;
    cp_rail_finish(result, margin < 0 ? reason : CP_RAIL_CODE_NONE);
}

void cp_rail_place_net(const char *net, CpRailPlace *place)
{
    cp_zero_bytes(place, sizeof *place);
    (void)cp_copy(place->net, sizeof place->net, net);
}

void cp_rail_place_pin(const CpRailFacts *facts, int pin, CpRailPlace *place)
{
    cp_zero_bytes(place, sizeof *place);
    if (pin < 0) {
        return;
    }
    const CpCircuitPin *p = &facts->graph.pins[pin];
    (void)cp_copy(place->component, sizeof place->component,
        facts->graph.components[p->component_index].source_component_id);
    (void)cp_copy(place->pin, sizeof place->pin, p->number);
    if (p->net_index >= 0) {
        (void)cp_copy(place->net, sizeof place->net,
                      facts->graph.nets[p->net_index].name);
    }
}

int cp_rail_position(const CpRailEval *e, int declaration)
{
    for (size_t i = 0U; declaration >= 0 && i < e->check->rail_count; ++i) {
        if (cp_text_is(e->check->rails[i],
                       e->facts->model.items[declaration].id)) {
            return (int)i;
        }
    }
    return CP_RAIL_NONE;
}

static void count_results(CpRailCheck *check)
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
    check->complete = (bool)(!check->overflow && check->repeated[0] == '\0'
        && check->counts.not_checked == 0U
        && check->counts.pass + check->counts.fail > 0U);
    check->ok = (bool)(check->complete && check->counts.fail == 0U);
}

/* The table of results is large, and cp_rail_begin clears each result. */
static void reset(CpRailCheck *check)
{
    cp_zero_bytes(check->figures, sizeof check->figures);
    cp_zero_bytes(check->rails, sizeof check->rails);
    cp_zero_bytes(&check->counts, sizeof check->counts);
    check->rail_count = 0U;
    check->input_count = 0U;
    check->result_count = 0U;
    check->evaluated = 0U;
    check->evaluated_figures = 0U;
    check->overflow = false;
    check->repeated[0] = '\0';
    check->complete = false;
    check->ok = false;
}

static void evaluate(const CpRailFacts *facts, const CpRailCheck *previous,
                     CpRailCheck *check)
{
    const CpRailEval eval = {facts, previous, check};
    reset(check);
    cp_rail_inputs_build(facts, check);
    map_inputs(&eval);
    cp_rail_figures_build(&eval);
    cp_rail_check_budgets(&eval);
    cp_rail_check_requirements(&eval);
    cp_rail_check_signals(&eval);
    cp_rail_check_order(&eval);
    cp_rail_check_scope(&eval);
    count_results(check);
}

void cp_rail_evaluate(const CpRailFacts *facts, const CpRailCheck *previous,
                      CpRailCheck *check)
{
    if (facts == NULL || check == NULL || previous == check) {
        return;
    }
    /* The identifier selects the result to copy, so it must be unique in both
     * checks. */
    bool copies = (bool)(previous != NULL && previous->repeated[0] == '\0');
    evaluate(facts, copies ? previous : NULL, check);
    if (copies && check->repeated[0] != '\0') {
        evaluate(facts, NULL, check);
    }
}
