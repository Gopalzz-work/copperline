#include "stress_eval.h"
#include "text.h"

/* The values that the stress rules take from the circuit and from the rail
 * check. */

enum { MICRO = 1000000 };

const char *cp_stress_component_id(const CpStressEval *e, int component)
{
    return component < 0 ? ""
        : e->rails.facts->graph.components[component].source_component_id;
}

const char *cp_stress_net_name(const CpStressEval *e, int net)
{
    return net < 0 ? "" : e->rails.facts->graph.nets[net].name;
}

int cp_stress_net_of(const CpStressEval *e, int component, const char *pin)
{
    int at = cp_rail_pin(e->rails.facts, component, pin);
    return at < 0 ? CP_STRESS_NONE : e->rails.facts->graph.pins[at].net_index;
}

bool cp_stress_fitted(const CpStressEval *e, int component)
{
    return (bool)(component >= 0
                  && e->rails.facts->components[component].fitted);
}

int cp_stress_component(const CpStressEval *e, const CpStressDeclaration *d,
                        size_t index)
{
    return cp_rail_component(e->rails.facts,
                             cp_stress_name(&e->facts->model, &d->components,
                                            index));
}

/* Rails */

static const CpRailFigures *figures_of(const CpStressEval *e, int rail, // NOLINT(bugprone-easily-swappable-parameters)
                                       int point)
{
    int position = cp_rail_position(&e->rails, rail);
    return position < 0 ? NULL : &e->rails.check->figures[position][point];
}

/* The rail of the input or of the output of a source. */
static int source_rail(const CpStressEval *e, CpStressTrace *trace, int source,
                       bool input)
{
    const CpRailFacts *f = e->rails.facts;
    const CpRailDeclaration *d = &f->model.items[source];
    CpRailTrace used;
    cp_zero_bytes(&used, sizeof used);
    int rail = cp_rail_of_pin(f, cp_rail_first_pin(
        f, source, input ? &d->inputs : &d->pins, 0U));
    if (rail < 0) {
        cp_rail_block_input(&e->rails, &used, CP_RAIL_CODE_NOT_ON_RAIL,
                            CP_RAIL_INPUT_DECLARATION, (size_t)source);
        cp_stress_merge_rail(trace, &used);
    }
    return rail;
}

bool cp_stress_demand(const CpStressEval *e, CpStressTrace *trace, int source, // NOLINT(bugprone-easily-swappable-parameters)
                      int point, CpRailSlot mode, int64_t *out)
{
    int rail = source_rail(e, trace, source, false);
    const CpRailFigures *figures = figures_of(e, rail, point);
    if (figures == NULL) {
        return false;
    }
    const CpRailFigure *demand = &figures->demand[mode];
    cp_stress_merge_rail(trace, &demand->trace);
    if (mode == CP_RAIL_CONTINUOUS) {
        trace->assumptions |= (unsigned)CP_STRESS_ASSUME_SHORT_PEAKS;
    }
    *out = demand->high;
    return (bool)(demand->trace.blocker_count == 0U);
}

static bool rail_range(const CpStressEval *e, CpStressTrace *trace, int rail, // NOLINT(bugprone-easily-swappable-parameters)
                       int point, CpStressRange *out)
{
    const CpRailFigures *figures = figures_of(e, rail, point);
    if (figures == NULL) {
        return false;
    }
    cp_stress_merge_rail(trace, &figures->voltage.trace);
    *out = (CpStressRange){figures->voltage.low, figures->voltage.high};
    return (bool)(figures->voltage.trace.blocker_count == 0U);
}

bool cp_stress_source_range(const CpStressEval *e, CpStressTrace *trace,
                            int source, bool input, int point, // NOLINT(bugprone-easily-swappable-parameters)
                            CpStressRange *out)
{
    *out = (CpStressRange){0, 0};
    int rail = source_rail(e, trace, source, input);
    return (bool)(rail >= 0 && rail_range(e, trace, rail, point, out));
}

/* Signals */

bool cp_stress_drives_high(const CpRailDeclaration *port)
{
    return (bool)(port->choice == (unsigned)CP_RAIL_OUTPUT
                  || port->choice == (unsigned)CP_RAIL_TRI_STATE
                  || port->choice == (unsigned)CP_RAIL_BIDIRECTIONAL
                  || port->choice == (unsigned)CP_RAIL_PULL_UP);
}

/* The highest supply voltage of a driver. powered is false when the fault
 * takes its supply away. */
static bool driver_supply(const CpStressEval *e, CpStressTrace *trace,
                          const CpStressSignal *s, int net, int64_t *high,
                          bool *powered)
{
    CpStressRange range = {0, 0};
    *powered = true;
    if (net >= 0 && s->nets != NULL && s->nets[net].affected) {
        cp_stress_merge(trace, &s->nets[net].trace);
        *powered = (bool)!s->nets[net].lost;
        *high = s->nets[net].high;
        if (s->nets[net].stressed || s->nets[net].lost) {
            return true;
        }
    }
    int rail = net < 0 ? CP_STRESS_NONE : e->rails.facts->nets[net].rail;
    if (rail < 0) {
        cp_stress_block(trace, CP_STRESS_CODE_NET_LEVEL,
                        cp_stress_net_name(e, s->net));
        return false;
    }
    bool good = rail_range(e, trace, rail, s->point, &range);
    *high = range.high;
    return good;
}

/* The highest level of a port that states its high level. */
static bool stated_level(const CpStressEval *e, CpStressTrace *trace,
                         const CpStressSignal *s, int port, int64_t supply, // NOLINT(bugprone-easily-swappable-parameters)
                         int64_t *out)
{
    CpRailTrace used;
    CpRailValue value;
    int64_t scaled = 0;
    cp_zero_bytes(&used, sizeof used);
    bool good = cp_rail_number(&e->rails, &used, port, CP_RAIL_VOH, s->point,
                               CP_RAIL_NEED_LOW, &value);
    cp_stress_merge_rail(trace, &used);
    if (!good || !value.has_high) {
        *out = supply;
        return good;
    }
    *out = value.high;
    if (value.scaled
        && (!cp_rail_scale(supply, value.of_supply, (int64_t)MICRO,
                           CP_ROUND_UP, &scaled)
            || !cp_rail_add(scaled, value.high, out))) {
        cp_stress_block(trace, CP_STRESS_CODE_OVERFLOW,
                        cp_stress_net_name(e, s->net));
        return false;
    }
    return true;
}

/* One driver. A supply above its normal voltage raises the level. */
static bool driver_level(const CpStressEval *e, CpStressTrace *trace,
                         const CpStressSignal *s, int pin, int64_t *level,
                         bool *powered)
{
    const CpRailFacts *f = e->rails.facts;
    int port = f->pins[pin].port;
    CpRailTrace used;
    int64_t supply = 0;
    cp_zero_bytes(&used, sizeof used);
    const CpRailDeclaration *d = cp_rail_read(&e->rails, &used, port);
    cp_stress_merge_rail(trace, &used);
    int net = e->facts->supply_net[pin];
    bool needs = (bool)(d->choice == (unsigned)CP_RAIL_PULL_UP || net >= 0);
    *powered = true;
    if (needs && !driver_supply(e, trace, s, net, &supply, powered)) {
        return false;
    }
    if (!*powered) {
        return true;
    }
    *level = supply;
    if (d->choice == (unsigned)CP_RAIL_PULL_UP) {
        return true;
    }
    if (net < 0 && !cp_rail_states(&e->rails, port, CP_RAIL_VOH, s->point)) {
        cp_stress_block(trace, CP_STRESS_CODE_NET_LEVEL,
                        cp_stress_net_name(e, s->net));
        return false;
    }
    if (!stated_level(e, trace, s, port, supply, level)) {
        return false;
    }
    bool raised = (bool)(net >= 0 && s->nets != NULL && s->nets[net].stressed
                         && supply > *level);
    *level = raised ? supply : *level;
    return true;
}

bool cp_stress_signal_high(const CpStressEval *e, CpStressTrace *trace,
                           const CpStressSignal *signal, int64_t *high,
                           int *driver)
{
    const CpRailFacts *f = e->rails.facts;
    CpRailTrace used;
    bool good = true;
    *high = 0;
    *driver = CP_STRESS_NONE;
    cp_zero_bytes(&used, sizeof used);
    (void)cp_rail_read_net(&e->rails, &used, signal->net);
    cp_stress_merge_rail(trace, &used);
    for (size_t i = 0U; i < (size_t)f->graph.nets[signal->net].pin_count; ++i) {
        int pin = cp_circuit_net_pin(&f->graph, (size_t)signal->net, i);
        int port = pin < 0 ? CP_STRESS_NONE : f->pins[pin].port;
        if (port < 0 || !cp_stress_drives_high(&f->model.items[port])
            || (int)f->graph.pins[pin].component_index == signal->except
            || !cp_stress_fitted(e, (int)f->graph.pins[pin].component_index)) {
            continue;
        }
        int64_t level = 0;
        bool powered = false;
        if (!driver_level(e, trace, signal, pin, &level, &powered)) {
            good = false;
        } else if (powered && (*driver < 0 || level > *high)) {
            *high = level;
            *driver = pin;
        }
    }
    return good;
}

bool cp_stress_net_range(const CpStressEval *e, CpStressTrace *trace, int net, // NOLINT(bugprone-easily-swappable-parameters)
                         int point, CpStressRange *out)
{
    *out = (CpStressRange){0, 0};
    if (net < 0) {
        cp_stress_block(trace, CP_STRESS_CODE_OPEN_PIN, "net");
        return false;
    }
    const CpRailNet *role = &e->rails.facts->nets[net];
    if (role->rail >= 0) {
        return rail_range(e, trace, role->rail, point, out);
    }
    if (role->ret >= 0) {
        return true;
    }
    if (role->interface < 0) {
        cp_stress_block(trace, CP_STRESS_CODE_NET_LEVEL,
                        cp_stress_net_name(e, net));
        return false;
    }
    const CpStressSignal signal = {net, point, CP_STRESS_NONE, NULL};
    int driver = CP_STRESS_NONE;
    bool good = cp_stress_signal_high(e, trace, &signal, &out->high, &driver);
    if (good && driver < 0) {
        cp_stress_block(trace, CP_STRESS_CODE_NET_LEVEL,
                        cp_stress_net_name(e, net));
        return false;
    }
    return good;
}

/* Resistors */

/* value * (1 - ratio) and value * (1 + ratio). */
static bool widen(CpStressRange *range, int64_t ratio)
{
    return (bool)(ratio < (int64_t)MICRO
        && cp_rail_scale(range->low, (int64_t)MICRO - ratio, (int64_t)MICRO,
                         CP_ROUND_DOWN, &range->low)
        && cp_rail_scale(range->high, (int64_t)MICRO + ratio, (int64_t)MICRO,
                         CP_ROUND_UP, &range->high));
}

/* The largest change of the temperature from the reference. */
static bool temperature_change(const CpStressRange *ambient, int64_t reference,
                               int64_t *out)
{
    int64_t up = 0;
    int64_t down = 0;
    if (!cp_rail_subtract(ambient->high, reference, &up)
        || !cp_rail_subtract(reference, ambient->low, &down)) {
        return false;
    }
    *out = up > down ? up : down;
    *out = *out > 0 ? *out : 0;
    return true;
}

bool cp_stress_resistance(const CpStressEval *e, CpStressTrace *trace,
                          int component, int point, CpStressRange *out) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char *name = cp_stress_component_id(e, component);
    int index = e->facts->part_of[component];
    CpStressRange ambient = {0, 0};
    int64_t change = 0;
    int64_t drift = 0;
    *out = (CpStressRange){0, 0};
    if (index < 0 || !e->facts->model.items[index].resistor.stated) {
        cp_stress_block(trace, CP_STRESS_CODE_MISSING_RESISTANCE, name);
        return false;
    }
    const CpStressResistor *r = &cp_stress_read(e, trace, index)->resistor;
    if (r->evidence[0] == '\0') {
        cp_stress_block(trace, CP_STRESS_CODE_MISSING_EVIDENCE, name);
        return false;
    }
    if (e->facts->resistance_conflict[component]) {
        cp_stress_block(trace, CP_STRESS_CODE_RESISTANCE_CONFLICT, name);
        return false;
    }
    trace->assumptions |= (unsigned)CP_STRESS_ASSUME_SELF_HEATING;
    if (!cp_stress_ambient(e, trace, point, &ambient)) {
        return false;
    }
    *out = (CpStressRange){r->value, r->value};
    if (!temperature_change(&ambient, r->reference, &change)
        || !cp_rail_scale(change, r->drift, (int64_t)MICRO, CP_ROUND_UP,
                          &drift)
        || !widen(out, r->tolerance) || !widen(out, r->aging)
        || !widen(out, drift) || out->low <= 0) {
        cp_stress_block(trace, CP_STRESS_CODE_OVERFLOW, name);
        return false;
    }
    return true;
}
