#include "stress_fault.h"
#include "text.h"

/* The protection parts: clamps, barriers and current limits. */

static bool ask_number(const CpStressFault *f, CpStressTrace *trace, // NOLINT(bugprone-easily-swappable-parameters)
                       int declaration, CpStressSlot slot, CpRailNeed need, // NOLINT(bugprone-easily-swappable-parameters)
                       CpStressRange *out)
{
    int at = CP_STRESS_NONE;
    const CpStressAsk ask = {declaration, slot, f->point, need};
    return cp_stress_number(f->eval, trace, &ask, out, &at);
}

int cp_stress_protection_of(const CpStressFault *f, int component,
                            unsigned kind)
{
    const CpStressModel *m = &f->eval->facts->model;
    for (size_t i = 0U; i < m->count; ++i) {
        const CpStressDeclaration *d = &m->items[i];
        if (d->kind == CP_STRESS_DECL_PROTECTION && d->choice == kind
            && (d->faults & (1U << f->fault->choice)) != 0U
            && cp_stress_component(f->eval, d, 0U) == component
            && component != f->component
            && cp_stress_fitted(f->eval, component)) {
            return (int)i;
        }
    }
    return CP_STRESS_NONE;
}

/* A rating applies only to the test that it names. */
static bool same_standard(const CpStressFault *f, int protection,
                          CpStressTrace *trace)
{
    const CpStressDeclaration *d = &f->eval->facts->model.items[protection];
    if (d->standard[0] != '\0'
        && cp_text_is(d->standard, f->fault->standard)) {
        return true;
    }
    cp_stress_block(trace, CP_STRESS_CODE_STANDARD, d->id);
    return false;
}

static int64_t magnitude(const CpStressRange *range)
{
    int64_t down = range->low == INT64_MIN ? INT64_MAX : -range->low;
    return range->high > down ? range->high : down;
}

static CpStressGuard settle(const CpStressLoad *load)
{
    bool holds = load->minimum ? (bool)(load->pair[0] >= load->pair[1])
                               : (bool)(load->pair[0] <= load->pair[1]);
    return holds ? CP_STRESS_GUARD_HOLDS : CP_STRESS_GUARD_FAILS;
}

/* A surge gives its voltage across the lowest source impedance, so the
 * calculated current is above the actual current. */
static bool surge_current(const CpStressFault *f, CpStressTrace *trace,
                          int64_t voltage, int64_t *out)
{
    CpStressRange impedance = {0, 0};
    trace->assumptions |= (unsigned)CP_STRESS_ASSUME_SURGE_CURRENT;
    if (!ask_number(f, trace, f->index, CP_STRESS_SLOT_IMPEDANCE,
                    CP_RAIL_NEED_LOW, &impedance)) {
        return false;
    }
    if (cp_rail_scale(voltage, INT64_C(1000000000000), impedance.low,
                      CP_ROUND_UP, out)) {
        return true;
    }
    cp_stress_block(trace, CP_STRESS_CODE_OVERFLOW, f->fault->id);
    return false;
}

CpStressGuard cp_stress_clamp_state(const CpStressFault *f, int protection,
                                    const CpStressRange *range,
                                    CpStressTrace *trace, CpStressLoad *load)
{
    bool discharge = (bool)(f->fault->choice == (unsigned)CP_STRESS_ESD);
    CpStressRange rating = {0, 0};
    size_t before = trace->blocker_count;
    *load = (CpStressLoad){{magnitude(range), 0}, false,
                           discharge ? CP_DIM_VOLTAGE : CP_DIM_CURRENT};
    (void)cp_stress_read(f->eval, trace, protection);
    bool good = same_standard(f, protection, trace);
    if (!discharge) {
        good = (bool)(surge_current(f, trace, magnitude(range),
                                    &load->pair[0]) && good);
    }
    good = (bool)(ask_number(f, trace, protection,
                             discharge ? CP_STRESS_SLOT_ESD_RATING
                                       : CP_STRESS_SLOT_PULSE,
                             CP_RAIL_NEED_HIGH, &rating) && good);
    load->pair[1] = rating.high;
    return good && trace->blocker_count == before
        ? settle(load) : CP_STRESS_GUARD_UNKNOWN;
}

/* A barrier that blocks only negative voltages passes the others, and one that
 * blocks only voltages above a level passes those below it. Then only the outer
 * end of its range is a limit. A range on both sides of zero passes nothing. */
CpStressGuard cp_stress_barrier_state(const CpStressFault *f, int protection,
                                      const CpStressRange *range,
                                      CpStressTrace *trace, CpStressLoad *load)
{
    CpStressRange blocks = {0, 0};
    int64_t low = 0;
    int64_t high = 0;
    size_t before = trace->blocker_count;
    *load = (CpStressLoad){{0, 0}, false, CP_DIM_VOLTAGE};
    (void)cp_stress_read(f->eval, trace, protection);
    bool good = ask_number(f, trace, protection, CP_STRESS_SLOT_BLOCKS,
                           CP_RAIL_NEED_BOTH, &blocks);
    if (good && (!cp_rail_subtract(range->low, blocks.low, &low)
                 || !cp_rail_subtract(blocks.high, range->high, &high))) {
        cp_stress_block(trace, CP_STRESS_CODE_OVERFLOW, f->fault->id);
    }
    if (!good || trace->blocker_count != before) {
        return CP_STRESS_GUARD_UNKNOWN;
    }
    load->minimum = blocks.high <= 0 ? true
        : blocks.low >= 0 ? false : (bool)(low < high);
    load->pair[0] = load->minimum ? range->low : range->high;
    load->pair[1] = load->minimum ? blocks.low : blocks.high;
    return settle(load);
}

bool cp_stress_clamp_on(const CpStressFault *f, int component, int net) // NOLINT(bugprone-easily-swappable-parameters)
{
    int nets[2] = {CP_STRESS_NONE, CP_STRESS_NONE};
    const CpCircuitGraph *g = &f->eval->rails.facts->graph;
    if (cp_stress_two_nets(f->eval, component, nets)) {
        return (bool)((nets[0] == net && cp_stress_is_return(f->eval, nets[1]))
            || (nets[1] == net && cp_stress_is_return(f->eval, nets[0])));
    }
    bool on = false;
    bool down = false;
    for (size_t i = 0U; i < g->pin_count; ++i) {
        if ((int)g->pins[i].component_index == component) {
            on = (bool)(on || g->pins[i].net_index == net);
            down = (bool)(down
                || cp_stress_is_return(f->eval, g->pins[i].net_index));
        }
    }
    return (bool)(on && down);
}

/* A clamp that is not strong enough can fail open, so the full level stays. */
static void apply_clamp(const CpStressFault *f, int protection,
                        const CpStressRange *raw, CpStressWave *wave)
{
    CpStressLoad load;
    CpStressRange clamp = {0, 0};
    CpStressGuard state = cp_stress_clamp_state(f, protection, raw,
                                                &wave->trace, &load);
    if (state != CP_STRESS_GUARD_HOLDS
        || !ask_number(f, &wave->trace, protection, CP_STRESS_SLOT_CLAMP,
                       CP_RAIL_NEED_BOTH, &clamp)) {
        return;
    }
    wave->range.low = wave->range.low < clamp.low ? clamp.low
                                                  : wave->range.low;
    wave->range.high = wave->range.high > clamp.high ? clamp.high
                                                     : wave->range.high;
    wave->protection = protection;
}

void cp_stress_clamp_wave(const CpStressFault *f, int net, CpStressWave *wave)
{
    const CpStressModel *m = &f->eval->facts->model;
    const CpStressRange raw = wave->range;
    for (size_t i = 0U; wave->stressed && i < m->count; ++i) {
        const CpStressDeclaration *d = &m->items[i];
        if (d->kind != CP_STRESS_DECL_PROTECTION
            || d->choice != (unsigned)CP_STRESS_CLAMP) {
            continue;
        }
        int component = cp_stress_component(f->eval, d, 0U);
        if (cp_stress_protection_of(f, component, (unsigned)CP_STRESS_CLAMP)
                == (int)i
            && cp_stress_clamp_on(f, component, net)) {
            apply_clamp(f, (int)i, &raw, wave);
        }
    }
}

/* The part of the range that the barrier blocks becomes its let-through. */
static void replace_blocked(const CpStressRange *blocks, // NOLINT(bugprone-easily-swappable-parameters)
                            const CpStressRange *let, CpStressRange *range)
{
    CpStressRange out = *let;
    if (blocks->high <= 0 && range->high > blocks->high) {
        out.high = range->high > out.high ? range->high : out.high;
    }
    if (blocks->low >= 0 && blocks->high > 0 && range->low < blocks->low) {
        out.low = range->low < out.low ? range->low : out.low;
    }
    *range = out;
}

void cp_stress_barrier_wave(const CpStressFault *f, int component,
                            CpStressWave *wave)
{
    CpStressLoad load;
    CpStressRange let = {0, 0};
    CpStressRange blocks = {0, 0};
    int protection = cp_stress_protection_of(f, component,
                                             (unsigned)CP_STRESS_BARRIER);
    if (!wave->stressed || protection < 0) {
        return;
    }
    CpStressGuard state = cp_stress_barrier_state(f, protection, &wave->range,
                                                  &wave->trace, &load);
    bool good = (bool)(state == CP_STRESS_GUARD_HOLDS
        && ask_number(f, &wave->trace, protection, CP_STRESS_SLOT_BLOCKS,
                      CP_RAIL_NEED_BOTH, &blocks)
        && ask_number(f, &wave->trace, protection, CP_STRESS_SLOT_LET_THROUGH,
                      CP_RAIL_NEED_BOTH, &let));
    /* A range that the barrier does not block goes through it. */
    if (good && wave->range.low < blocks.high
        && wave->range.high > blocks.low) {
        replace_blocked(&blocks, &let, &wave->range);
        wave->protection = protection;
    }
}

/* Results */

static void guard_result(const CpStressFault *f, int protection, int net, // NOLINT(bugprone-easily-swappable-parameters)
                         const CpStressRange *range)
{
    const CpStressDeclaration *d = &f->eval->facts->model.items[protection];
    bool clamp = (bool)(d->choice == (unsigned)CP_STRESS_CLAMP);
    const CpStressKey key = {"protection", f->fault->id, d->id, "", f->point};
    CpStressLoad load;
    CpStressResult *r = cp_stress_fault_result(f, &key);
    if (r == NULL) {
        return;
    }
    cp_stress_merge(&r->trace, &f->nets[net].trace);
    r->protection = protection;
    (void)cp_copy(r->limiting.component, sizeof r->limiting.component,
                  cp_stress_name(&f->eval->facts->model, &d->components, 0U));
    (void)cp_copy(r->limiting.net, sizeof r->limiting.net,
                  cp_stress_net_name(f->eval, net));
    cp_stress_set_path(f, net, r);
    CpStressGuard state = clamp
        ? cp_stress_clamp_state(f, protection, range, &r->trace, &load)
        : cp_stress_barrier_state(f, protection, range, &r->trace, &load);
    if (state == CP_STRESS_GUARD_UNKNOWN) {
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return;
    }
    cp_stress_compare(r, load.pair, load.minimum, load.dimension,
                      clamp ? CP_STRESS_CODE_OVERLOADED
                            : CP_STRESS_CODE_NOT_BLOCKED);
}

/* The net from which the fault reaches the part. */
static int guarded_net(const CpStressFault *f, int component, bool clamp)
{
    const CpCircuitGraph *g = &f->eval->rails.facts->graph;
    int found = CP_STRESS_NONE;
    for (size_t i = 0U; i < g->pin_count; ++i) {
        int net = g->pins[i].net_index;
        if ((int)g->pins[i].component_index != component || net < 0
            || !f->nets[net].stressed || f->nets[net].via == component) {
            continue;
        }
        if (!clamp || cp_stress_clamp_on(f, component, net)) {
            found = found < 0 ? net : found;
        }
    }
    return found;
}

void cp_stress_report_guards(const CpStressFault *f)
{
    const CpStressModel *m = &f->eval->facts->model;
    for (size_t i = 0U; i < m->count; ++i) {
        const CpStressDeclaration *d = &m->items[i];
        bool clamp = (bool)(d->choice == (unsigned)CP_STRESS_CLAMP);
        if (d->kind != CP_STRESS_DECL_PROTECTION
            || d->choice == (unsigned)CP_STRESS_CURRENT_LIMIT) {
            continue;
        }
        int component = cp_stress_component(f->eval, d, 0U);
        int net = cp_stress_protection_of(f, component, d->choice) == (int)i
            ? guarded_net(f, component, clamp) : CP_STRESS_NONE;
        if (net >= 0) {
            const CpStressNet *n = &f->nets[net];
            const CpStressRange range = {clamp ? n->raw_low : n->low,
                                         clamp ? n->raw_high : n->high};
            guard_result(f, (int)i, net, &range);
        }
    }
}

/* A short of a rail to a return. The nearest part that limits the current is
 * between the short and the external source. */
static int limiter_of(const CpStressFault *f, CpStressTrace *trace, int net)
{
    const CpRailFacts *rails = f->eval->rails.facts;
    for (int i = 0; i < CP_RAIL_MAX_RAILS && net >= 0
                    && rails->nets[net].rail >= 0; ++i) {
        CpRailTrace used;
        cp_zero_bytes(&used, sizeof used);
        int source = cp_rail_source_of(&f->eval->rails, &used, net);
        cp_stress_merge_rail(trace, &used);
        if (source < 0) {
            return CP_STRESS_NONE;
        }
        const CpRailDeclaration *d = &rails->model.items[source];
        int found = cp_stress_protection_of(f,
            cp_rail_component(rails, cp_rail_name(rails, &d->components, 0U)),
            (unsigned)CP_STRESS_CURRENT_LIMIT);
        if (found >= 0 || d->choice == (unsigned)CP_RAIL_EXTERNAL
            || d->choice == (unsigned)CP_RAIL_SWITCHING) {
            return found;
        }
        int pin = cp_rail_first_pin(rails, source, &d->inputs, 0U);
        net = pin < 0 ? CP_STRESS_NONE : rails->graph.pins[pin].net_index;
    }
    return CP_STRESS_NONE;
}

static void short_result(const CpStressFault *f, int net, int component)
{
    const CpStressKey key = {"short_circuit", f->fault->id,
        cp_stress_component_id(f->eval, component), "", f->point};
    CpStressRange current = {0, 0};
    CpStressRange path = {0, 0};
    CpStressResult *r = cp_stress_fault_result(f, &key);
    if (r == NULL) {
        return;
    }
    bool rail = (bool)(f->eval->rails.facts->nets[net].rail >= 0);
    int limiter = rail ? limiter_of(f, &r->trace, net)
        : cp_stress_protection_of(f, component,
                                  (unsigned)CP_STRESS_CURRENT_LIMIT);
    (void)cp_copy(r->limiting.component, sizeof r->limiting.component,
                  key.item);
    (void)cp_copy(r->limiting.net, sizeof r->limiting.net,
                  cp_stress_net_name(f->eval, net));
    cp_stress_set_path(f, net, r);
    if (limiter < 0) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_NO_CURRENT_LIMIT,
                        cp_stress_net_name(f->eval, net));
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return;
    }
    r->protection = limiter;
    (void)cp_stress_read(f->eval, &r->trace, limiter);
    bool good = ask_number(f, &r->trace, limiter, CP_STRESS_SLOT_FAULT_CURRENT,
                           CP_RAIL_NEED_HIGH, &current);
    good = (bool)(ask_number(f, &r->trace, limiter,
                             CP_STRESS_SLOT_PATH_CURRENT, CP_RAIL_NEED_HIGH,
                             &path) && good);
    if (!good) {
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return;
    }
    const int64_t pair[2] = {current.high, path.high};
    cp_stress_compare(r, pair, false, CP_DIM_CURRENT,
                      CP_STRESS_CODE_SHORT_CURRENT);
}

static bool drives(const CpRailDeclaration *port)
{
    return (bool)(port->choice == (unsigned)CP_RAIL_OUTPUT
                  || port->choice == (unsigned)CP_RAIL_TRI_STATE
                  || port->choice == (unsigned)CP_RAIL_BIDIRECTIONAL);
}

/* On a signal net each output gives its own current. */
static void report_drivers(const CpStressFault *f, size_t net)
{
    const CpRailFacts *rails = f->eval->rails.facts;
    for (size_t i = 0U; i < (size_t)rails->graph.nets[net].pin_count; ++i) {
        int pin = cp_circuit_net_pin(&rails->graph, net, i);
        int port = pin < 0 ? CP_STRESS_NONE : rails->pins[pin].port;
        int component = pin < 0 ? CP_STRESS_NONE
                                : (int)rails->graph.pins[pin].component_index;
        if (port >= 0 && drives(&rails->model.items[port])
            && cp_stress_fitted(f->eval, component)) {
            short_result(f, (int)net, component);
        }
    }
}

/* A rail has one current. */
void cp_stress_report_short(const CpStressFault *f)
{
    const CpRailFacts *rails = f->eval->rails.facts;
    for (size_t i = 0U; i < rails->graph.net_count; ++i) {
        if (!f->nets[i].struck || !f->nets[i].shorted) {
            continue;
        }
        if (rails->nets[i].rail >= 0) {
            short_result(f, (int)i, f->component);
        } else {
            report_drivers(f, i);
        }
    }
}
