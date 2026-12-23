#include "stress_eval.h"
#include "text.h"

/* A part or a fault that the model does not have must not look like a pass. */

int cp_stress_exclusion_of(const CpStressEval *e, int component,
                           unsigned choice, const char *pin)
{
    const CpStressModel *m = &e->facts->model;
    for (size_t i = 0U; i < m->count; ++i) {
        const CpStressDeclaration *d = &m->items[i];
        if (d->kind == CP_STRESS_DECL_EXCLUSION && d->choice == choice
            && cp_stress_component(e, d, 0U) == component
            && (pin == NULL || cp_text_is(cp_stress_name(m, &d->pins, 0U),
                                          pin))) {
            return (int)i;
        }
    }
    return CP_STRESS_NONE;
}

static int net_exclusion(const CpStressEval *e, const char *net)
{
    const CpStressModel *m = &e->facts->model;
    for (size_t i = 0U; i < m->count; ++i) {
        if (m->items[i].kind == CP_STRESS_DECL_EXCLUSION
            && m->items[i].choice == (unsigned)CP_STRESS_EXCLUDED_NET
            && cp_text_is(m->items[i].id, net)) {
            return (int)i;
        }
    }
    return CP_STRESS_NONE;
}

/* A result for one gap. subject is empty when an exclusion explains it. */
static void report_gap(const CpStressEval *e, const CpStressKey *key,
                       int exclusion, CpStressCode code, const char *subject) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpStressResult *r = cp_stress_begin(e, key);
    if (r == NULL) {
        return;
    }
    if (exclusion >= 0) {
        (void)cp_stress_read(e, &r->trace, exclusion);
        cp_stress_not_applicable(r, CP_STRESS_CODE_EXCLUDED);
        return;
    }
    cp_stress_block(&r->trace, code, subject);
    cp_stress_finish(r, CP_STRESS_CODE_NONE);
}

static void check_component(const CpStressEval *e, int component)
{
    const char *id = cp_stress_component_id(e, component);
    const CpStressKey key = {"scope", "component", id, "", CP_STRESS_NONE};
    int exclusion = cp_stress_exclusion_of(e, component, 0U, NULL);
    if (e->facts->part_of[component] < 0) {
        report_gap(e, &key, exclusion, CP_STRESS_CODE_UNDECLARED_PART, id);
    }
}

/* True when the net connects two fitted pins, also of one part. */
static bool joins_pins(const CpStressEval *e, int net)
{
    const CpCircuitGraph *g = &e->rails.facts->graph;
    size_t count = 0U;
    for (size_t i = 0U; i < (size_t)g->nets[net].pin_count; ++i) {
        int pin = cp_circuit_net_pin(g, (size_t)net, i);
        int part = pin < 0 ? CP_STRESS_NONE
                           : (int)g->pins[pin].component_index;
        count += cp_stress_fitted(e, part) ? 1U : 0U;
    }
    return (bool)(count > 1U);
}

/* A pin on a net that the rail model excludes has no port, so nothing says
 * what it gives or takes during a fault. The check has a model only for the tap
 * of a feedback network. */
static void check_excluded_net(const CpStressEval *e, int net)
{
    const char *name = cp_stress_net_name(e, net);
    const CpStressKey key = {"scope", "net", name, "", CP_STRESS_NONE};
    int exclusion = net_exclusion(e, name);
    if (exclusion >= 0 || (e->rails.facts->nets[net].exclusion >= 0
                           && joins_pins(e, net)
                           && !cp_stress_feedback_tap(e, net))) {
        report_gap(e, &key, exclusion, CP_STRESS_CODE_EXCLUDED_NET, name);
    }
}

static bool names_pin(const CpStressModel *m, const CpStressDeclaration *d,
                      const char *pin)
{
    for (size_t i = 0U; i < d->pins.count; ++i) {
        if (cp_text_is(cp_stress_name(m, &d->pins, i), pin)) {
            return true;
        }
    }
    return false;
}

/* The fault names a pin of the list. */
static bool names_one(const CpStressEval *e, const CpStressDeclaration *d,
                      const CpRailSpan *pins)
{
    for (size_t i = 0U; i < pins->count; ++i) {
        if (names_pin(&e->facts->model, d,
                      cp_rail_name(e->rails.facts, pins, i))) {
            return true;
        }
    }
    return false;
}

/* What a fault must have so that it covers an item. */
typedef enum {
    NEED_PIN = 0,     /* The pin. */
    NEED_OUTPUT = 1,  /* An output pin of the source. */
    NEED_THROUGH = 2, /* An input and an output pin. */
    NEED_SERIES = 3,  /* An input or an output pin. */
    NEED_RETURN = 4   /* A pin of the component on a return. */
} NeedKind;

typedef struct {
    int component;
    CpStressFaultKind fault;
    NeedKind kind;
    const char *pin; /* The pin, or the first output pin of the source. */
    const CpRailDeclaration *source;
} Need;

/* With d the fault names a pin on a return. Without d the component has one. */
static bool on_return(const CpStressEval *e, int component,
                      const CpStressDeclaration *d)
{
    const CpRailFacts *f = e->rails.facts;
    for (size_t i = 0U; i < f->graph.pin_count; ++i) {
        const CpCircuitPin *pin = &f->graph.pins[i];
        if ((int)pin->component_index == component && pin->net_index >= 0
            && f->nets[pin->net_index].ret >= 0
            && (d == NULL || names_pin(&e->facts->model, d, pin->number))) {
            return true;
        }
    }
    return false;
}

static bool covers(const CpStressEval *e, const Need *need,
                   const CpStressDeclaration *d)
{
    const CpRailDeclaration *s = need->source;
    switch (need->kind) {
    case NEED_PIN: return names_pin(&e->facts->model, d, need->pin);
    case NEED_OUTPUT: return names_one(e, d, &s->pins);
    case NEED_THROUGH:
        return (bool)(names_one(e, d, &s->pins)
                      && names_one(e, d, &s->inputs));
    case NEED_SERIES:
        return (bool)(names_one(e, d, &s->pins)
                      || names_one(e, d, &s->inputs));
    case NEED_RETURN: return on_return(e, need->component, d);
    default: return false;
    }
}

static void need_fault(const CpStressEval *e, const Need *need)
{
    const CpStressModel *m = &e->facts->model;
    char subject[CP_RAIL_ID_CAP] = {0};
    CpText text;
    const CpStressKey key = {"scope",
        cp_stress_fault_name((unsigned)need->fault),
        cp_stress_component_id(e, need->component), need->pin,
        CP_STRESS_NONE};
    for (size_t i = 0U; i < m->count; ++i) {
        const CpStressDeclaration *d = &m->items[i];
        if (d->kind == CP_STRESS_DECL_FAULT
            && d->choice == (unsigned)need->fault
            && cp_stress_component(e, d, 0U) == need->component
            && covers(e, need, d)) {
            return;
        }
    }
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, key.item);
    cp_text_char(&text, '.');
    cp_text_add(&text, need->pin);
    report_gap(e, &key,
               cp_stress_exclusion_of(e, need->component,
                                      (unsigned)need->fault, NULL),
               CP_STRESS_CODE_UNDECLARED_FAULT, subject);
}

/* A person can touch each contact of a connector. A pin on a return is not in
 * this group. */
static void check_connector(const CpStressEval *e, int component)
{
    const CpRailFacts *f = e->rails.facts;
    for (size_t i = 0U; i < f->graph.pin_count; ++i) {
        const CpCircuitPin *pin = &f->graph.pins[i];
        if ((int)pin->component_index == component && pin->net_index >= 0
            && f->nets[pin->net_index].ret < 0) {
            const Need need = {component, CP_STRESS_ESD, NEED_PIN,
                               pin->number, NULL};
            need_fault(e, &need);
        }
    }
}

/* Networks */

/* A resistor between two nets. */
static bool resistor_between(const CpStressEval *e, int from, int to, // NOLINT(bugprone-easily-swappable-parameters)
                             bool to_return)
{
    const CpRailFacts *f = e->rails.facts;
    for (size_t i = 0U; i < f->graph.component_count; ++i) {
        int nets[2] = {CP_STRESS_NONE, CP_STRESS_NONE};
        const CpCircuitComponent *c = &f->graph.components[i];
        int part = e->facts->part_of[i];
        bool resistor = (bool)(part >= 0
            && e->facts->model.items[part].resistor.stated);
        for (size_t k = 0U; k < c->statement_count; ++k) {
            CpCircuitField field =
                f->graph.statements[c->statement_start + k].field;
            resistor = (bool)(resistor || field == CP_FIELD_RESISTANCE
                              || field == CP_FIELD_DISPLAY_RESISTANCE);
        }
        if (!resistor || !cp_stress_fitted(e, (int)i)
            || !cp_stress_two_nets(e, (int)i, nets)
            || (nets[0] != from && nets[1] != from)) {
            continue;
        }
        int other = nets[0] == from ? nets[1] : nets[0];
        if (to_return ? (bool)(f->nets[other].ret >= 0)
                      : (bool)(other == to)) {
            return true;
        }
    }
    return false;
}

/* The next converter of the rail model in the component from an index, or
 * CP_STRESS_NONE. */
static int converter_from(const CpStressEval *e, int component, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRailFacts *f = e->rails.facts;
    for (size_t i = index; i < f->model.count; ++i) {
        const CpRailDeclaration *d = &f->model.items[i];
        if (d->kind == CP_RAIL_DECL_SOURCE
            && (d->choice == (unsigned)CP_RAIL_LINEAR
                || d->choice == (unsigned)CP_RAIL_SWITCHING)
            && cp_rail_component(f, cp_rail_name(f, &d->components, 0U))
                == component) {
            return (int)i;
        }
    }
    return CP_STRESS_NONE;
}

/* A resistor between the net and an output of a converter in the component. */
static bool below_output(const CpStressEval *e, int component, int net) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRailFacts *f = e->rails.facts;
    int source = converter_from(e, component, 0U);
    while (source >= 0) {
        int out = cp_stress_net_of(e, component,
            cp_rail_name(f, &f->model.items[source].pins, 0U));
        if (out >= 0 && out != net && resistor_between(e, net, out, false)) {
            return true;
        }
        source = converter_from(e, component, (size_t)source + 1U);
    }
    return false;
}

/* A resistor from an output to a pin of the converter, and one from there to
 * a return, set the output voltage. The pin has one result, also when the part
 * has several converters. */
static void check_feedback(const CpStressEval *e, int component)
{
    const CpRailFacts *f = e->rails.facts;
    for (size_t i = 0U; i < f->graph.pin_count; ++i) {
        const CpCircuitPin *pin = &f->graph.pins[i];
        int net = pin->net_index;
        if ((int)pin->component_index != component || net < 0
            || f->nets[net].ret >= 0 || f->nets[net].rail >= 0
            || cp_stress_feedback_of(e, CP_STRESS_NONE, net) >= 0
            || !below_output(e, component, net)
            || !resistor_between(e, net, CP_STRESS_NONE, true)) {
            continue;
        }
        const char *id = cp_stress_component_id(e, component);
        const CpStressKey key = {"scope", "network", id, pin->number,
                                 CP_STRESS_NONE};
        report_gap(e, &key, CP_STRESS_NONE,
                   CP_STRESS_CODE_UNDECLARED_NETWORK, id);
    }
}

/* Sources */

/* Each source needs its own faults, also when one part has several. */
static void check_source(const CpStressEval *e, int component, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRailFacts *f = e->rails.facts;
    const CpRailDeclaration *d = &f->model.items[index];
    const char *pin = cp_rail_name(f, &d->pins, 0U);
    if (d->choice == (unsigned)CP_RAIL_EXTERNAL) {
        const Need reverse = {component, CP_STRESS_REVERSE, NEED_OUTPUT, pin,
                              d};
        const Need surge = {component, CP_STRESS_SURGE, NEED_OUTPUT, pin, d};
        need_fault(e, &reverse);
        need_fault(e, &surge);
        return;
    }
    bool converter = (bool)(d->choice == (unsigned)CP_RAIL_LINEAR
                            || d->choice == (unsigned)CP_RAIL_SWITCHING);
    bool grounded = (bool)(converter && on_return(e, component, NULL));
    const Need open = {component, CP_STRESS_OPEN,
                       grounded ? NEED_RETURN : NEED_SERIES, pin, d};
    const Need through = {component, CP_STRESS_SHORT, NEED_THROUGH, pin, d};
    need_fault(e, &open);
    need_fault(e, &through);
    if (converter && converter_from(e, component, 0U) == (int)index) {
        check_feedback(e, component);
    }
}

void cp_stress_check_scope(const CpStressEval *e)
{
    const CpRailFacts *f = e->rails.facts;
    for (size_t i = 0U; i < f->graph.component_count; ++i) {
        if (cp_stress_fitted(e, (int)i)) {
            check_component(e, (int)i);
        }
    }
    for (size_t i = 0U; i < f->graph.net_count; ++i) {
        check_excluded_net(e, (int)i);
    }
    for (size_t i = 0U; i < f->model.count; ++i) {
        const CpRailDeclaration *d = &f->model.items[i];
        int component = d->kind == CP_RAIL_DECL_CONNECTOR
            ? cp_rail_component(f, d->id)
            : d->kind == CP_RAIL_DECL_SOURCE
                ? cp_rail_component(f, cp_rail_name(f, &d->components, 0U))
                : CP_STRESS_NONE;
        if (!cp_stress_fitted(e, component)) {
            continue;
        }
        if (d->kind == CP_RAIL_DECL_CONNECTOR) {
            check_connector(e, component);
        } else {
            check_source(e, component, i);
        }
    }
}
