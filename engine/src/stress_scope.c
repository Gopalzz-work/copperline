#include "stress_eval.h"
#include "text.h"

/* A part or a fault that the model does not have must not look like a pass. */

static int exclusion_of(const CpStressEval *e, int component, unsigned kind)
{
    const CpStressModel *m = &e->facts->model;
    for (size_t i = 0U; i < m->count; ++i) {
        const CpStressDeclaration *d = &m->items[i];
        if (d->kind == CP_STRESS_DECL_EXCLUSION && d->choice == kind
            && cp_stress_component(e, d, 0U) == component) {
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
    int exclusion = exclusion_of(e, component, 0U);
    if (e->facts->part_of[component] < 0) {
        report_gap(e, &key, exclusion, CP_STRESS_CODE_UNDECLARED_PART, id);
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

/* With a pin, the fault must name it. */
static bool has_fault(const CpStressEval *e, int component, unsigned kind, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *pin)
{
    const CpStressModel *m = &e->facts->model;
    for (size_t i = 0U; i < m->count; ++i) {
        const CpStressDeclaration *d = &m->items[i];
        if (d->kind == CP_STRESS_DECL_FAULT && d->choice == kind
            && cp_stress_component(e, d, 0U) == component
            && (pin == NULL || names_pin(m, d, pin))) {
            return true;
        }
    }
    return false;
}

static void need_fault(const CpStressEval *e, int component, unsigned kind, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *pin)
{
    char subject[CP_RAIL_ID_CAP] = {0};
    CpText text;
    const CpStressKey key = {"scope", cp_stress_fault_name(kind),
        cp_stress_component_id(e, component), pin == NULL ? "" : pin,
        CP_STRESS_NONE};
    if (has_fault(e, component, kind, pin)) {
        return;
    }
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, key.item);
    if (pin != NULL) {
        cp_text_char(&text, '.');
        cp_text_add(&text, pin);
    }
    report_gap(e, &key, exclusion_of(e, component, kind),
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
            need_fault(e, component, (unsigned)CP_STRESS_ESD, pin->number);
        }
    }
}

static void check_source(const CpStressEval *e, int component, bool external)
{
    if (external) {
        need_fault(e, component, (unsigned)CP_STRESS_REVERSE, NULL);
        need_fault(e, component, (unsigned)CP_STRESS_SURGE, NULL);
        return;
    }
    need_fault(e, component, (unsigned)CP_STRESS_OPEN, NULL);
    need_fault(e, component, (unsigned)CP_STRESS_SHORT, NULL);
}

void cp_stress_check_scope(const CpStressEval *e)
{
    const CpRailFacts *f = e->rails.facts;
    for (size_t i = 0U; i < f->graph.component_count; ++i) {
        if (cp_stress_fitted(e, (int)i)) {
            check_component(e, (int)i);
        }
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
            check_source(e, component,
                         (bool)(d->choice == (unsigned)CP_RAIL_EXTERNAL));
        }
    }
}
