#include "stress_fault.h"
#include "text.h"

/* The results of a fault: each pin that it reaches against the voltage that the
 * pin survives, each part without a supply, and the protection parts. */

CpStressResult *cp_stress_fault_result(const CpStressFault *f,
                                       const CpStressKey *key)
{
    CpStressResult *r = cp_stress_begin(f->eval, key);
    if (r != NULL) {
        r->fault = f->index;
        r->trace.assumptions |= (unsigned)CP_STRESS_ASSUME_STATIC;
        cp_stress_merge(&r->trace, f->trace);
    }
    return r;
}

void cp_stress_set_path(const CpStressFault *f, int net, CpStressResult *r)
{
    int back[CP_CIRCUIT_MAX_NETS] = {0};
    bool seen[CP_CIRCUIT_MAX_NETS] = {false};
    size_t count = 0U;
    int at = net;
    /* Two nets can send to each other. */
    while (at >= 0 && !seen[at] && count < (size_t)CP_CIRCUIT_MAX_NETS) {
        seen[at] = true;
        back[count] = at;
        count++;
        at = f->nets[at].from;
    }
    r->hop_count = 0U;
    for (size_t i = 0U; i < count; ++i) {
        int step = back[count - 1U - i];
        if (r->hop_count + 2U > (size_t)CP_STRESS_MAX_HOPS) {
            r->path_cut = true;
            return;
        }
        if (i > 0U) {
            r->hops[r->hop_count] = f->nets[step].via;
            r->hop_count++;
        }
        r->hops[r->hop_count] = step;
        r->hop_count++;
    }
}

/* One pin of an affected net. */
typedef struct {
    const CpStressFault *fault;
    int pin;
    int net;
    int component;
    int withstand;
} Exposure;

static CpStressResult *begin(const Exposure *x, const char *kind)
{
    const CpStressEval *e = x->fault->eval;
    const CpStressKey key = {kind, x->fault->fault->id,
        cp_stress_component_id(e, x->component),
        e->rails.facts->graph.pins[x->pin].number, x->fault->point};
    CpStressResult *r = cp_stress_fault_result(x->fault, &key);
    if (r != NULL) {
        cp_rail_place_pin(e->rails.facts, x->pin, &r->limiting);
        r->protection = x->fault->nets[x->net].protection;
        cp_stress_merge(&r->trace, &x->fault->nets[x->net].trace);
        cp_stress_set_path(x->fault, x->net, r);
    }
    return r;
}

/* Voltages */

/* True when the pin has a rating for the same discharge test, and the
 * discharge reaches the pin directly. */
static bool discharge_rated(const Exposure *x, const CpStressDeclaration *d)
{
    const CpStressFault *f = x->fault;
    return (bool)(f->fault->choice == (unsigned)CP_STRESS_ESD
        && f->nets[x->net].struck && d->standard[0] != '\0'
        && cp_text_is(d->standard, f->fault->standard)
        && cp_stress_states(f->eval, x->withstand, CP_STRESS_SLOT_ESD_RATING,
                            f->point));
}

static void compare_discharge(const Exposure *x, CpStressResult *r)
{
    CpStressRange level = {0, 0};
    CpStressRange rating = {0, 0};
    const CpStressAsk ask = {x->withstand, CP_STRESS_SLOT_ESD_RATING,
                             x->fault->point, CP_RAIL_NEED_HIGH};
    bool good = cp_stress_fault_level(x->fault, &r->trace, &level);
    good = (bool)(cp_stress_number(x->fault->eval, &r->trace, &ask, &rating,
                                   &r->number) && good);
    if (!good) {
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return;
    }
    const int64_t pair[2] = {level.high, rating.high};
    cp_stress_compare(r, pair, false, CP_DIM_VOLTAGE, CP_STRESS_CODE_EXPOSED);
}

static void compare_voltage(const Exposure *x, CpStressResult *r)
{
    static const CpStressCode reasons[2] = {CP_STRESS_CODE_EXPOSED,
                                            CP_STRESS_CODE_EXPOSED};
    const CpStressFault *f = x->fault;
    const CpStressRange value = {f->nets[x->net].low, f->nets[x->net].high};
    CpStressRange survives = {0, 0};
    const CpStressAsk ask = {x->withstand, CP_STRESS_SLOT_SURVIVES, f->point,
                             CP_RAIL_NEED_BOTH};
    if (!cp_stress_number(f->eval, &r->trace, &ask, &survives, &r->number)) {
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return;
    }
    /* A range without negative voltages has its stress at the high end. */
    if (value.low >= 0 && survives.low <= value.low) {
        const int64_t pair[2] = {value.high, survives.high};
        cp_stress_compare(r, pair, false, CP_DIM_VOLTAGE, reasons[1]);
        return;
    }
    cp_stress_compare_range(r, &value, &survives, CP_DIM_VOLTAGE, reasons);
}

static void check_exposure(const Exposure *x)
{
    const CpStressEval *e = x->fault->eval;
    CpStressResult *r = begin(x, "fault");
    if (r == NULL) {
        return;
    }
    if (x->withstand < 0) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_NO_WITHSTAND, r->id);
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return;
    }
    const CpStressDeclaration *d = cp_stress_read(e, &r->trace, x->withstand);
    if (d->reason[0] != '\0') {
        if (d->evidence[0] == '\0') {
            cp_stress_block(&r->trace, CP_STRESS_CODE_MISSING_EVIDENCE, r->id);
        }
        cp_stress_not_applicable(r, CP_STRESS_CODE_NOT_EXPOSED);
        return;
    }
    bool survives = cp_stress_states(e, x->withstand, CP_STRESS_SLOT_SURVIVES,
                                     x->fault->point);
    bool clamped = (bool)(x->fault->nets[x->net].protection >= 0);
    if (discharge_rated(x, d) && !(clamped && survives)) {
        compare_discharge(x, r);
    } else if (survives) {
        compare_voltage(x, r);
    } else {
        cp_stress_block(&r->trace, CP_STRESS_CODE_STANDARD, r->id);
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
    }
}

/* Parts without a supply */

static bool pin_lost(const CpStressFault *f, int component, int net,
                     const char *pin)
{
    return (bool)((net >= 0 && f->nets[net].lost)
                  || cp_stress_opened(f, component, pin));
}

/* True when a supply pin of the component has no supply. */
static bool load_lost(const CpStressFault *f, int component)
{
    const CpRailFacts *r = f->eval->rails.facts;
    for (size_t i = 0U; i < r->graph.pin_count; ++i) {
        const CpCircuitPin *pin = &r->graph.pins[i];
        if ((int)pin->component_index == component
            && cp_stress_supplies(r, i)
            && pin_lost(f, component, pin->net_index, pin->number)) {
            return true;
        }
    }
    return false;
}

/* A connector contact can have a voltage from outside the board. */
static bool is_connector(const CpRailFacts *r, int component)
{
    for (size_t i = 0U; i < r->model.count; ++i) {
        const CpRailDeclaration *d = &r->model.items[i];
        if (d->kind == CP_RAIL_DECL_CONNECTOR
            && cp_rail_component(r, d->id) == component) {
            return true;
        }
    }
    return false;
}

/* True when the part can give the net a voltage: from another net that keeps
 * its supply, while a part with its own supply keeps that supply. */
static bool part_feeds(const CpStressFault *f, int part, int net) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRailFacts *r = f->eval->rails.facts;
    if (is_connector(r, part)) {
        return true;
    }
    for (size_t i = 0U; i < r->graph.pin_count; ++i) {
        const CpCircuitPin *pin = &r->graph.pins[i];
        int other = pin->net_index;
        if ((int)pin->component_index == part && other >= 0 && other != net
            && !f->nets[other].lost && !f->nets[other].shorted
            && !cp_stress_is_return(f->eval, other)
            && !cp_stress_opened(f, part, pin->number)) {
            return !load_lost(f, part);
        }
    }
    return false;
}

static bool net_fed(const Exposure *x)
{
    const CpStressFault *f = x->fault;
    const CpCircuitGraph *g = &f->eval->rails.facts->graph;
    for (size_t i = 0U; i < g->pin_count; ++i) {
        const CpCircuitPin *pin = &g->pins[i];
        int part = (int)pin->component_index;
        if (pin->net_index == x->net && part != x->component
            && cp_stress_fitted(f->eval, part)
            && !cp_stress_opened(f, part, pin->number)
            && part_feeds(f, part, x->net)) {
            return true;
        }
    }
    return false;
}

/* The rail model can exclude a net, for example the tap of a divider. Its pins
 * then have no port, so no number says what they take without a supply. */
static void check_no_port(const Exposure *x)
{
    const CpStressFault *f = x->fault;
    const CpRailPin *pin = &f->eval->rails.facts->pins[x->pin];
    if (!cp_rail_signal_type(pin->type) || f->nets[x->net].lost
        || f->nets[x->net].shorted || cp_stress_is_return(f->eval, x->net)
        || !load_lost(f, x->component) || !net_fed(x)) {
        return;
    }
    CpStressResult *r = begin(x, "back_power");
    if (r != NULL) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_SUPPLY_PIN, r->id);
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
    }
}

/* A powered driver must not feed a part that has lost its supply. */
static void check_back_power(const Exposure *x)
{
    const CpStressFault *f = x->fault;
    const CpRailFacts *rails = f->eval->rails.facts;
    int port = rails->pins[x->pin].port;
    const CpRailDeclaration *d = &rails->model.items[port];
    if (d->choice == (unsigned)CP_RAIL_PULL_UP
        || f->nets[x->net].shorted) {
        return;
    }
    bool named = (bool)(d->other[0] != '\0');
    bool lost = named
        ? pin_lost(f, x->component, f->eval->facts->supply_net[x->pin],
                   d->other)
        : load_lost(f, x->component);
    if (!lost) {
        return;
    }
    CpStressTrace trace;
    CpRailTrace used;
    CpRailValue limit;
    int64_t high = 0;
    int driver = CP_STRESS_NONE;
    const CpStressSignal signal = {x->net, f->point, x->component, f->nets};
    cp_zero_bytes(&trace, sizeof trace);
    cp_zero_bytes(&used, sizeof used);
    bool good = cp_stress_signal_high(f->eval, &trace, &signal, &high, &driver);
    CpStressResult *r = good && driver < 0 ? NULL : begin(x, "back_power");
    if (r == NULL) {
        return;
    }
    cp_stress_merge(&r->trace, &trace);
    if (!named) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_SUPPLY_PIN, r->id);
    }
    (void)cp_rail_read(&f->eval->rails, &used, port);
    good = (bool)(cp_rail_number(&f->eval->rails, &used, port,
                                 CP_RAIL_UNPOWERED_MAX, f->point,
                                 CP_RAIL_NEED_HIGH, &limit) && good);
    cp_stress_merge_rail(&r->trace, &used);
    if (!good) {
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
        return;
    }
    const int64_t pair[2] = {high, limit.high};
    cp_stress_compare(r, pair, false, CP_DIM_VOLTAGE,
                      CP_STRESS_CODE_BACK_POWER);
}

/* A lost net has no voltage, so its loads stop and nothing stresses them. */
static void check_lost(const Exposure *x)
{
    const CpRailFacts *rails = x->fault->eval->rails.facts;
    const CpRailPin *pin = &rails->pins[x->pin];
    bool supply = cp_stress_supplies(rails, (size_t)x->pin);
    CpStressResult *r = supply || pin->port >= 0 ? begin(x, "fault") : NULL;
    if (r != NULL) {
        cp_stress_not_applicable(r, supply ? CP_STRESS_CODE_SUPPLY_LOST
                                           : CP_STRESS_CODE_SIGNAL_LOST);
    }
}

/* A shorted part has failed. A part with an open pin or with a surge or a
 * discharge on its pin must survive. A clamp has its own result. */
static bool examined(const Exposure *x)
{
    const CpStressFault *f = x->fault;
    int guard = f->nets[x->net].stressed
        ? cp_stress_protection_of(f, x->component,
                                  (unsigned)CP_STRESS_CLAMP)
        : CP_STRESS_NONE;
    bool clamp = (bool)(guard >= 0
                        && cp_stress_clamp_on(f, x->component, x->net));
    bool failed = (bool)(x->component == f->component
                         && f->fault->choice == (unsigned)CP_STRESS_SHORT);
    return (bool)(!failed && !clamp
                  && cp_stress_fitted(f->eval, x->component));
}

static void check_pin(const Exposure *x)
{
    const CpStressFault *f = x->fault;
    const CpRailFacts *rails = f->eval->rails.facts;
    if (x->net < 0 || !cp_stress_fitted(f->eval, x->component)) {
        return;
    }
    if (cp_stress_opened(f, x->component, rails->graph.pins[x->pin].number)) {
        /* The net of an open load pin keeps its supply. */
        if (rails->pins[x->pin].use == CP_RAIL_USE_LOAD) {
            check_lost(x);
        }
        return;
    }
    if (rails->pins[x->pin].port < 0) {
        check_no_port(x);
    } else {
        check_back_power(x);
    }
    if (!examined(x)) {
        return;
    }
    if (f->nets[x->net].stressed) {
        check_exposure(x);
    } else if (f->nets[x->net].lost) {
        check_lost(x);
    }
}

static void check_pins(const CpStressFault *f)
{
    const CpCircuitGraph *g = &f->eval->rails.facts->graph;
    for (size_t i = 0U; i < g->pin_count; ++i) {
        const Exposure x = {f, (int)i, g->pins[i].net_index,
            (int)g->pins[i].component_index,
            f->eval->facts->withstand_of[i]};
        check_pin(&x);
    }
}

/* Faults */

/* A pin on a return, or a fault that reaches nothing. */
static void check_nothing(const CpStressFault *f, bool known)
{
    const CpStressKey key = {"fault", f->fault->id, "", "", f->point};
    bool grounded = (bool)(f->fault->pins.count > 0U);
    for (size_t i = 0U; i < f->fault->pins.count; ++i) {
        const char *pin = cp_stress_name(&f->eval->facts->model,
                                         &f->fault->pins, i);
        grounded = (bool)(grounded && cp_stress_is_return(f->eval,
            cp_stress_net_of(f->eval, f->component, pin)));
    }
    CpStressResult *r = cp_stress_fault_result(f, &key);
    if (r == NULL) {
        return;
    }
    if (known && grounded) {
        cp_stress_not_applicable(r, CP_STRESS_CODE_RETURN);
        return;
    }
    cp_stress_block(&r->trace, CP_STRESS_CODE_NO_EFFECT_MODEL, f->fault->id);
    cp_stress_finish(r, CP_STRESS_CODE_NONE);
}

static void check_fault(const CpStressEval *e, size_t index, int point)
{
    const CpStressDeclaration *d = &e->facts->model.items[index];
    if (d->kind != CP_STRESS_DECL_FAULT || !cp_stress_case_used(e, point)) {
        return;
    }
    CpStressTrace trace;
    CpStressNet *nets = e->check->nets;
    cp_zero_bytes(&trace, sizeof trace);
    cp_zero_bytes(nets, sizeof e->check->nets);
    for (size_t i = 0U; i < (size_t)CP_CIRCUIT_MAX_NETS; ++i) {
        nets[i].from = CP_STRESS_NONE;
        nets[i].via = CP_STRESS_NONE;
        nets[i].protection = CP_STRESS_NONE;
    }
    const CpStressFault f = {e, d, (int)index, cp_stress_component(e, d, 0U),
                             point, nets, &trace};
    size_t before = e->check->result_count;
    (void)cp_stress_read(e, &trace, (int)index);
    bool known = (bool)(cp_stress_fitted(e, f.component)
                        && cp_stress_seed(&f));
    if (known && !cp_stress_spread(&f)) {
        cp_stress_block(&trace, CP_STRESS_CODE_NO_EFFECT_MODEL, d->id);
    }
    if (known) {
        cp_stress_report_guards(&f);
        cp_stress_report_short(&f);
        check_pins(&f);
    }
    if (!known || e->check->result_count == before) {
        check_nothing(&f, known);
    }
}

void cp_stress_check_faults(const CpStressEval *e)
{
    const CpStressModel *m = &e->facts->model;
    for (size_t i = 0U; i < m->count; ++i) {
        for (int point = 0; point < CP_OPERATING_COUNT; ++point) {
            check_fault(e, i, point);
        }
    }
}
