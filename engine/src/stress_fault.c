#include "stress_fault.h"
#include "text.h"

/* The start of a fault, and its way through the sources and the parts. The
 * levels only become larger, so the search for a stable state ends. */

enum { MAX_PASSES = 64 };

void cp_stress_wave_init(CpStressWave *wave)
{
    cp_zero_bytes(wave, sizeof *wave);
    wave->from = CP_STRESS_NONE;
    wave->via = CP_STRESS_NONE;
    wave->protection = CP_STRESS_NONE;
}

bool cp_stress_is_return(const CpStressEval *e, int net)
{
    return (bool)(net >= 0 && e->rails.facts->nets[net].ret >= 0);
}

bool cp_stress_fault_level(const CpStressFault *f, CpStressTrace *trace,
                           CpStressRange *out)
{
    int at = CP_STRESS_NONE;
    CpStressRange level = {0, 0};
    const CpStressAsk ask = {f->index, CP_STRESS_SLOT_LEVEL, f->point,
                             CP_RAIL_NEED_HIGH};
    bool good = cp_stress_number(f->eval, trace, &ask, &level, &at);
    *out = (CpStressRange){0, level.high};
    if (f->fault->choice == (unsigned)CP_STRESS_ESD) {
        out->low = -level.high;
    } else if (at >= 0 && f->eval->facts->model.numbers[at].has_low
               && level.low < 0) {
        out->low = level.low;
    }
    return good;
}

bool cp_stress_opened(const CpStressFault *f, int component, const char *pin)
{
    const CpRailSpan *pins = &f->fault->pins;
    if (f->fault->choice != (unsigned)CP_STRESS_OPEN
        || component != f->component) {
        return false;
    }
    for (size_t i = 0U; i < pins->count; ++i) {
        if (cp_text_is(cp_stress_name(&f->eval->facts->model, pins, i), pin)) {
            return true;
        }
    }
    return false;
}

/* Admission */

/* True when the trace has something that other does not have. */
static bool trace_grew(const CpStressTrace *trace, const CpStressTrace *other)
{
    bool grew = (bool)(trace->blocker_count != other->blocker_count
                       || trace->assumptions != other->assumptions
                       || trace->rail_assumptions != other->rail_assumptions);
    for (size_t i = 0U; i < (size_t)CP_STRESS_USED_WORDS; ++i) {
        grew = (bool)(grew || trace->used[i] != other->used[i]);
    }
    for (size_t i = 0U; i < (size_t)CP_RAIL_INPUT_WORDS; ++i) {
        grew = (bool)(grew || trace->rail_used[i] != other->rail_used[i]);
    }
    return grew;
}

static void widen(int64_t *low, int64_t *high, const CpStressRange *range, // NOLINT(bugprone-easily-swappable-parameters)
                  bool first)
{
    *low = first || range->low < *low ? range->low : *low;
    *high = first || range->high > *high ? range->high : *high;
}

bool cp_stress_admit(const CpStressFault *f, int net, CpStressWave *wave)
{
    CpStressNet *n = net < 0 ? NULL : &f->nets[net];
    if (n == NULL || cp_stress_is_return(f->eval, net)
        || (!wave->stressed && !wave->lost && !wave->shorted)) {
        return false;
    }
    const CpStressNet old = *n;
    if (wave->stressed) {
        widen(&n->raw_low, &n->raw_high, &wave->range, (bool)!n->stressed);
        cp_stress_clamp_wave(f, net, wave);
        widen(&n->low, &n->high, &wave->range, (bool)!n->stressed);
        n->stressed = true;
    }
    n->lost = (bool)(n->lost || wave->lost);
    n->shorted = (bool)(n->shorted || wave->shorted);
    if (!n->affected) {
        n->from = wave->from;
        n->via = wave->via;
        n->affected = true;
    }
    n->protection = n->protection < 0 ? wave->protection : n->protection;
    cp_stress_merge(&n->trace, &wave->trace);
    return (bool)(!old.affected || old.stressed != n->stressed
                  || old.lost != n->lost || old.shorted != n->shorted
                  || old.low != n->low || old.high != n->high
                  || old.raw_low != n->raw_low || old.raw_high != n->raw_high
                  || trace_grew(&n->trace, &old.trace));
}

/* Starts */

static const char *pin_name(const CpStressFault *f, size_t index)
{
    return cp_stress_name(&f->eval->facts->model, &f->fault->pins, index);
}

static int pin_net(const CpStressFault *f, size_t index)
{
    return cp_stress_net_of(f->eval, f->component, pin_name(f, index));
}

static int pin_index(const CpStressFault *f, size_t index)
{
    return cp_rail_pin(f->eval->rails.facts, f->component, pin_name(f, index));
}

static void strike(const CpStressFault *f, int net, CpStressWave *wave)
{
    if (net >= 0 && !cp_stress_is_return(f->eval, net)) {
        (void)cp_stress_admit(f, net, wave);
        f->nets[net].struck = true;
    }
}

/* The lowest voltage of a struck rail is that of its normal supply. */
static void keep_supply(const CpStressFault *f, int net, CpStressRange *range)
{
    CpStressTrace unused;
    CpStressRange normal = {0, 0};
    if (net < 0 || range->low < 0
        || f->eval->rails.facts->nets[net].rail < 0) {
        return;
    }
    cp_zero_bytes(&unused, sizeof unused);
    if (cp_stress_net_range(f->eval, &unused, net, f->point, &normal)
        && normal.low <= range->high) {
        range->low = normal.low;
    }
}

/* The level reaches each pin of the fault. */
static bool seed_level(const CpStressFault *f)
{
    CpStressRange level = {0, 0};
    (void)cp_stress_fault_level(f, f->trace, &level);
    for (size_t i = 0U; i < f->fault->pins.count; ++i) {
        CpStressWave wave;
        cp_stress_wave_init(&wave);
        wave.stressed = true;
        wave.range = level;
        keep_supply(f, pin_net(f, i), &wave.range);
        strike(f, pin_net(f, i), &wave);
    }
    return true;
}

static bool seed_reverse(const CpStressFault *f)
{
    for (size_t i = 0U; i < f->fault->pins.count; ++i) {
        CpStressWave wave;
        CpStressRange normal = {0, 0};
        cp_stress_wave_init(&wave);
        (void)cp_stress_net_range(f->eval, &wave.trace, pin_net(f, i),
                                  f->point, &normal);
        wave.stressed = true;
        wave.lost = true;
        wave.range = (CpStressRange){-normal.high, -normal.low};
        strike(f, pin_net(f, i), &wave);
    }
    return true;
}

/* A source without regulation gives its input voltage. A source that can give
 * more than its input has no such limit. */
static bool unregulated(const CpStressFault *f, int source)
{
    const CpRailFacts *r = f->eval->rails.facts;
    const CpRailDeclaration *d = &r->model.items[source];
    CpStressWave wave;
    CpStressRange input = {0, 0};
    CpStressRange output = {0, 0};
    cp_stress_wave_init(&wave);
    if (d->choice != (unsigned)CP_RAIL_LINEAR
        && d->choice != (unsigned)CP_RAIL_SWITCHING) {
        return false;
    }
    int pin = cp_rail_first_pin(r, source, &d->pins, 0U);
    int in = cp_rail_first_pin(r, source, &d->inputs, 0U);
    (void)cp_stress_source_range(f->eval, &wave.trace, source, true, f->point,
                                 &input);
    (void)cp_stress_source_range(f->eval, &wave.trace, source, false, f->point,
                                 &output);
    if (pin < 0 || in < 0 || output.high > input.high) {
        return false;
    }
    wave.trace.assumptions |= (unsigned)CP_STRESS_ASSUME_UNREGULATED;
    wave.stressed = true;
    wave.range = (CpStressRange){output.low, input.high};
    wave.from = r->graph.pins[in].net_index;
    wave.via = (int)r->graph.pins[in].component_index;
    strike(f, r->graph.pins[pin].net_index, &wave);
    return true;
}

static bool lose_output(const CpStressFault *f, int source)
{
    const CpRailFacts *r = f->eval->rails.facts;
    CpStressWave wave;
    cp_stress_wave_init(&wave);
    wave.lost = true;
    int pin = cp_rail_first_pin(r, source, &r->model.items[source].pins, 0U);
    strike(f, pin < 0 ? CP_STRESS_NONE : r->graph.pins[pin].net_index, &wave);
    return true;
}

/* An open signal pin leaves its net without a signal. */
static bool seed_open_pin(const CpStressFault *f, size_t index)
{
    const CpRailFacts *r = f->eval->rails.facts;
    int pin = pin_index(f, index);
    int net = pin_net(f, index);
    if (pin < 0 || net < 0) {
        return false;
    }
    if (r->pins[pin].use == CP_RAIL_USE_OUTPUT
        || r->pins[pin].use == CP_RAIL_USE_INPUT) {
        return lose_output(f, r->pins[pin].supply_owner);
    }
    if (r->pins[pin].use == CP_RAIL_USE_LOAD
        && cp_stress_feedback_of(f->eval, f->component, CP_STRESS_NONE) < 0) {
        /* A capacitor or a clamp takes no load current, and Copperline does
         * not know what the circuit loses without it. */
        return (bool)(r->model.items[r->pins[pin].supply_owner].reason[0]
                      == '\0');
    }
    if (r->pins[pin].port >= 0) {
        CpStressWave wave;
        cp_stress_wave_init(&wave);
        wave.lost = true;
        strike(f, net, &wave);
        return true;
    }
    int source = f->eval->facts->source_of[f->component];
    bool ground = cp_stress_is_return(f->eval, net);
    if (source >= 0 && ground
        && r->model.items[source].choice == (unsigned)CP_RAIL_EXTERNAL) {
        return lose_output(f, source);
    }
    int feedback = cp_stress_feedback_of(f->eval, f->component,
                                         source >= 0 ? net : CP_STRESS_NONE);
    if (feedback >= 0) {
        return unregulated(f, feedback);
    }
    return (bool)(source >= 0 && ground && unregulated(f, source));
}

/* Two nets of a short have the range of both. */
static bool seed_union(const CpStressFault *f, const int nets[2])
{
    CpStressRange range[2] = {{0, 0}, {0, 0}};
    CpStressWave both;
    cp_stress_wave_init(&both);
    for (size_t i = 0U; i < 2U; ++i) {
        (void)cp_stress_net_range(f->eval, &both.trace, nets[i], f->point,
                                  &range[i]);
    }
    both.stressed = true;
    both.range = range[0];
    widen(&both.range.low, &both.range.high, &range[1], false);
    for (size_t i = 0U; i < 2U; ++i) {
        CpStressWave wave = both;
        strike(f, nets[i], &wave);
    }
    return true;
}

static bool seed_short(const CpStressFault *f)
{
    const int nets[2] = {pin_net(f, 0U), pin_net(f, 1U)};
    bool ground[2] = {cp_stress_is_return(f->eval, nets[0]),
                      cp_stress_is_return(f->eval, nets[1])};
    if (nets[0] < 0 || nets[1] < 0 || nets[0] == nets[1]
        || (ground[0] && ground[1])) {
        return false;
    }
    int hot = ground[0] ? nets[1] : nets[0];
    int source = cp_stress_feedback_of(f->eval, f->component, hot);
    if (source < 0) {
        source = cp_stress_feedback_of(f->eval, f->component, nets[1]);
    }
    if (source >= 0) {
        return unregulated(f, source);
    }
    if (!ground[0] && !ground[1]) {
        return seed_union(f, nets);
    }
    CpStressWave wave;
    cp_stress_wave_init(&wave);
    wave.lost = true;
    wave.shorted = true;
    strike(f, hot, &wave);
    return true;
}

bool cp_stress_seed(const CpStressFault *f)
{
    bool good = true;
    switch ((CpStressFaultKind)f->fault->choice) {
    case CP_STRESS_OPEN:
        for (size_t i = 0U; i < f->fault->pins.count; ++i) {
            good = (bool)(seed_open_pin(f, i) && good);
        }
        return good;
    case CP_STRESS_SHORT: return seed_short(f);
    case CP_STRESS_REVERSE: return seed_reverse(f);
    case CP_STRESS_SURGE:
    case CP_STRESS_ESD: return seed_level(f);
    default: return false;
    }
}

/* Sources */

/* A converter keeps the fault from its output only if its own input pins
 * survive the voltage. */
static CpStressGuard contains(const CpStressFault *f, int source, int net, // NOLINT(bugprone-easily-swappable-parameters)
                              CpStressTrace *trace)
{
    const CpRailFacts *r = f->eval->rails.facts;
    const CpRailDeclaration *d = &r->model.items[source];
    int component = cp_rail_component(r, cp_rail_name(r, &d->components, 0U));
    CpStressGuard state = CP_STRESS_GUARD_HOLDS;
    for (size_t i = 0U; i < d->inputs.count; ++i) {
        const char *name = cp_rail_name(r, &d->inputs, i);
        int pin = cp_rail_pin(r, component, name);
        int index = pin < 0 ? CP_STRESS_NONE : f->eval->facts->withstand_of[pin];
        CpStressRange survives = {0, 0};
        int at = CP_STRESS_NONE;
        if (index < 0) {
            cp_stress_block(trace, CP_STRESS_CODE_NO_WITHSTAND,
                            cp_stress_component_id(f->eval, component));
            return CP_STRESS_GUARD_UNKNOWN;
        }
        if (cp_stress_read(f->eval, trace, index)->reason[0] != '\0') {
            continue;
        }
        const CpStressAsk ask = {index, CP_STRESS_SLOT_SURVIVES, f->point,
                                 CP_RAIL_NEED_BOTH};
        if (!cp_stress_number(f->eval, trace, &ask, &survives, &at)) {
            return CP_STRESS_GUARD_UNKNOWN;
        }
        if (f->nets[net].low < survives.low
            || f->nets[net].high > survives.high) {
            state = CP_STRESS_GUARD_FAILS;
        }
    }
    return state;
}

/* A failed converter can connect its input to its output. */
static void through_converter(const CpStressFault *f, int source, int net, // NOLINT(bugprone-easily-swappable-parameters)
                              CpStressWave *wave)
{
    if (!wave->stressed) {
        return;
    }
    if (contains(f, source, net, &wave->trace) == CP_STRESS_GUARD_HOLDS) {
        wave->stressed = false;
        return;
    }
    wave->trace.assumptions |= (unsigned)CP_STRESS_ASSUME_CONVERTER_FAILS;
    wave->range.low = wave->range.low < 0 ? wave->range.low : 0;
    wave->range.high = wave->range.high > 0 ? wave->range.high : 0;
}

/* Take what is on a net to the other side of a part. */
static void leave(const CpStressFault *f, int net, int component, // NOLINT(bugprone-easily-swappable-parameters)
                  CpStressWave *wave)
{
    const CpStressNet *n = &f->nets[net];
    cp_stress_wave_init(wave);
    wave->stressed = n->stressed;
    wave->lost = n->lost;
    wave->range = (CpStressRange){n->low, n->high};
    wave->from = net;
    wave->via = component;
    wave->protection = n->protection;
    cp_stress_merge(&wave->trace, &n->trace);
}

static bool through_source(const CpStressFault *f, int source)
{
    const CpRailFacts *r = f->eval->rails.facts;
    const CpRailDeclaration *d = &r->model.items[source];
    CpStressWave wave;
    bool changed = false;
    if (d->choice == (unsigned)CP_RAIL_EXTERNAL) {
        return false;
    }
    int in_pin = cp_rail_first_pin(r, source, &d->inputs, 0U);
    int out_pin = cp_rail_first_pin(r, source, &d->pins, 0U);
    int in = in_pin < 0 ? CP_STRESS_NONE : r->graph.pins[in_pin].net_index;
    int out = out_pin < 0 ? CP_STRESS_NONE : r->graph.pins[out_pin].net_index;
    int component = cp_rail_component(r, cp_rail_name(r, &d->components, 0U));
    if (in < 0 || out < 0 || !cp_stress_fitted(f->eval, component)) {
        return false;
    }
    bool converter = (bool)(d->choice == (unsigned)CP_RAIL_LINEAR
                            || d->choice == (unsigned)CP_RAIL_SWITCHING);
    if (f->nets[in].affected && f->nets[in].from != out) {
        leave(f, in, component, &wave);
        if (converter) {
            through_converter(f, source, in, &wave);
        } else {
            cp_stress_barrier_wave(f, component, &wave);
        }
        changed = cp_stress_admit(f, out, &wave);
    }
    if (!converter && f->nets[out].affected && f->nets[out].from != in) {
        leave(f, out, component, &wave);
        wave.lost = (bool)(d->choice == (unsigned)CP_RAIL_PASS
                           && f->nets[out].shorted);
        wave.shorted = wave.lost;
        changed = (bool)(cp_stress_admit(f, in, &wave) || changed);
    }
    return changed;
}

/* Other parts */

/* A part with two pins on two nets takes a voltage to the other net. A pull-up
 * is not in this group, because its resistance limits the effect on the rail,
 * and the level of the signal follows the rail. */
static bool couples(const CpStressFault *f, int component)
{
    const int *nets = f->eval->facts->ends[component];
    return (bool)(nets[0] >= 0 && component != f->component
                  && (f->nets[nets[0]].stressed || f->nets[nets[1]].stressed)
                  && f->eval->facts->coupled[component]
                  && cp_stress_fitted(f->eval, component));
}

static bool through_part(const CpStressFault *f, int component)
{
    const int *nets = f->eval->facts->ends[component];
    bool changed = false;
    if (!couples(f, component)) {
        return false;
    }
    for (size_t i = 0U; i < 2U; ++i) {
        int from = nets[i];
        int to = nets[1U - i];
        CpStressWave wave;
        if (!f->nets[from].stressed || f->nets[from].from == to) {
            continue;
        }
        leave(f, from, component, &wave);
        wave.lost = false;
        cp_stress_barrier_wave(f, component, &wave);
        changed = (bool)(cp_stress_admit(f, to, &wave) || changed);
    }
    return changed;
}

/* The stressed supply of a pin that drives the net, or CP_STRESS_NONE. */
static int raised_supply(const CpStressFault *f, int net, int *component)
{
    const CpRailFacts *r = f->eval->rails.facts;
    for (size_t i = 0U; i < (size_t)r->graph.nets[net].pin_count; ++i) {
        int pin = cp_circuit_net_pin(&r->graph, (size_t)net, i);
        int port = pin < 0 ? CP_STRESS_NONE : r->pins[pin].port;
        if (port < 0 || !cp_stress_drives_high(&r->model.items[port])) {
            continue;
        }
        int supply = f->eval->facts->supply_net[pin];
        *component = (int)r->graph.pins[pin].component_index;
        if (supply >= 0 && supply != net && f->nets[supply].stressed) {
            return supply;
        }
    }
    return CP_STRESS_NONE;
}

/* A driver or a pull-up on a raised supply raises its signal. */
static bool raise_signal(const CpStressFault *f, int net)
{
    const CpRailNet *role = &f->eval->rails.facts->nets[net];
    int component = CP_STRESS_NONE;
    int driver = CP_STRESS_NONE;
    CpStressWave wave;
    int supply = role->rail >= 0 || role->ret >= 0
        ? CP_STRESS_NONE : raised_supply(f, net, &component);
    if (supply < 0) {
        return false;
    }
    cp_stress_wave_init(&wave);
    const CpStressSignal signal = {net, f->point, CP_STRESS_NONE, f->nets};
    bool good = cp_stress_signal_high(f->eval, &wave.trace, &signal,
                                      &wave.range.high, &driver);
    if (good && driver < 0) {
        return false;
    }
    wave.stressed = true;
    wave.from = supply;
    wave.via = component;
    cp_stress_merge(&wave.trace, &f->nets[supply].trace);
    return cp_stress_admit(f, net, &wave);
}

static bool spread_once(const CpStressFault *f)
{
    const CpRailFacts *r = f->eval->rails.facts;
    bool changed = false;
    for (size_t i = 0U; i < r->model.count; ++i) {
        if (r->model.items[i].kind == CP_RAIL_DECL_SOURCE) {
            changed = (bool)(through_source(f, (int)i) || changed);
        }
    }
    for (size_t i = 0U; i < r->graph.component_count; ++i) {
        changed = (bool)(through_part(f, (int)i) || changed);
    }
    for (size_t i = 0U; i < r->graph.net_count; ++i) {
        changed = (bool)(raise_signal(f, (int)i) || changed);
    }
    return changed;
}

bool cp_stress_spread(const CpStressFault *f)
{
    for (int i = 0; i < MAX_PASSES; ++i) {
        if (!spread_once(f)) {
            return true;
        }
    }
    return false;
}
