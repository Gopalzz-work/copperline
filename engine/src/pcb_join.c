#include "pcb.h"
#include "schem_text.h"
#include "text.h"

/* Join the names of the constraint model to the circuit, the rail model and
 * the requirements. Each net is in one class at most. */

static bool refuse(CpPcbRun *run, const char *reason, const CpPcbItem *item, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *name, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    char path[CP_PCB_ID_CAP] = {0};
    CpText text;
    cp_text_init(&text, path, sizeof path);
    cp_text_add(&text, cp_pcb_item_name(item->kind));
    cp_text_char(&text, ':');
    cp_text_add(&text, item->id);
    if (name[0] != '\0') {
        cp_text_char(&text, '/');
        cp_text_add(&text, name);
    }
    return cp_pcb_refuse(run, reason, path, message);
}

/* Classes */

static bool join_reference(CpPcbRun *run, const CpPcbItem *item,
                           const char *name)
{
    const CpRailFacts *f = &run->rail.facts;
    if (name[0] == '\0') {
        return true;
    }
    int net = cp_circuit_find_net(&f->graph, name);
    return net >= 0 && f->nets[net].ret >= 0
        ? true : refuse(run, "unknown_return", item, name,
            "The rail model does not declare this net as a return.");
}

/* What the nets of a class are. */
typedef struct {
    bool signals;
    bool returns;
} Members;

static bool join_class_net(CpPcbRun *run, size_t index, const char *name,
                           Members *members)
{
    const CpRailFacts *f = &run->rail.facts;
    const CpPcbItem *item = &run->model.items[run->model.classes[index].item];
    int net = cp_circuit_find_net(&f->graph, name);
    if (net < 0) {
        return refuse(run, "unknown_net", item, name,
                      "The circuit does not have a net with this name.");
    }
    if (run->check.class_of[net] >= 0) {
        return refuse(run, "duplicate_net", item, name,
                      "A net can be in one class only.");
    }
    run->check.class_of[net] = (int)index;
    if (f->nets[net].ret >= 0) {
        members->returns = true;
    } else if (f->nets[net].rail < 0) {
        members->signals = true;
    }
    return true;
}

static bool more_returns(const CpRailFacts *f)
{
    size_t count = 0U;
    for (size_t i = 0U; i < f->model.count; ++i) {
        count += f->model.items[i].kind == CP_RAIL_DECL_RETURN ? 1U : 0U;
    }
    return (bool)(count > 1U);
}

/* A voltage is for the signals of the class, or for its returns if the board
 * has more than one return. It cannot be for both. */
static bool join_numbers(CpPcbRun *run, const CpPcbClass *c,
                         const Members *members)
{
    const CpPcbItem *item = &run->model.items[c->item];
    const bool returns = (bool)(members->returns
                                && more_returns(&run->rail.facts));
    if (returns && members->signals) {
        return refuse(run, "conflicting_fields", item, "",
            "The board has more than one return, so a class cannot have a return and a signal.");
    }
    if (!members->signals && (c->current.stated || c->reference[0] != '\0')) {
        return refuse(run, "conflicting_fields", item, "",
            "All nets of the class are rails or returns, so their current and their return come from the rail check.");
    }
    return members->signals || returns || !c->voltage.stated
        ? true : refuse(run, "conflicting_fields", item, "",
            "All nets of the class are rails or the only return, so their voltage comes from the rail check.");
}

static bool join_class(CpPcbRun *run, size_t index)
{
    const CpPcbClass *c = &run->model.classes[index];
    const CpPcbItem *item = &run->model.items[c->item];
    Members members = {false, false};
    if (cp_schem_same_name(item->id, "Default")) {
        return refuse(run, "reserved_name", item, "",
            "KiCad uses the class name Default for each net without a class.");
    }
    for (size_t i = 0U; i < c->nets.count; ++i) {
        if (!join_class_net(run, index, run->model.nets[c->nets.start + i],
                            &members)) {
            return false;
        }
    }
    return (bool)(join_numbers(run, c, &members)
                  && join_reference(run, item, c->reference));
}

/* Tables */

static bool join_table(CpPcbRun *run, const char *name, CpPcbTableKind kind)
{
    const CpPcbModel *m = &run->model;
    const CpPcbItem *board = &m->items[m->environment.item];
    if (name[0] == '\0') {
        return true;
    }
    for (size_t i = 0U; i < m->table_count; ++i) {
        if (cp_text_is(m->items[m->tables[i].item].id, name)) {
            return m->tables[i].kind == kind
                ? true : refuse(run, "wrong_table_kind", board, name,
                                "The table gives another kind of distance.");
        }
    }
    return refuse(run, "unknown_table", board, name,
                  "The model does not have a table with this identifier.");
}

/* Obligations */

static bool join_nets(CpPcbRun *run, const CpPcbItem *item,
                      const CpRailSpan *span)
{
    for (size_t i = 0U; i < span->count; ++i) {
        const char *name = run->model.nets[span->start + i];
        if (cp_circuit_find_net(&run->rail.facts.graph, name) < 0) {
            return refuse(run, "unknown_net", item, name,
                          "The circuit does not have a net with this name.");
        }
    }
    return true;
}

static bool join_pins(CpPcbRun *run, const CpPcbItem *item,
                      const CpRailSpan *span)
{
    const CpRailFacts *f = &run->rail.facts;
    for (size_t i = 0U; i < span->count; ++i) {
        const CpPcbPin *pin = &run->model.pins[span->start + i];
        int component = cp_rail_component(f, pin->component);
        if (component < 0) {
            return refuse(run, "unknown_component", item, pin->component,
                "The circuit does not have a component with this identifier.");
        }
        if (cp_rail_pin(f, component, pin->pin) < 0) {
            return refuse(run, "unknown_pin", item, pin->pin,
                          "The component does not have a pin with this number.");
        }
    }
    return true;
}

static bool join_requirement(CpPcbRun *run, const CpPcbItem *item,
                             const char *name)
{
    const CpRequirementSet *set =
        &run->rail.facts.requirements.requirements;
    if (name[0] == '\0') {
        return true;
    }
    for (size_t i = 0U; i < set->requirement_count; ++i) {
        if (cp_text_is(set->requirements[i].id, name)) {
            return true;
        }
    }
    return refuse(run, "unknown_requirement", item, name,
        "The requirements do not have a requirement with this identifier.");
}

/* The cases of an obligation are cases of the rail model. */
static bool join_cases(CpPcbRun *run, const CpPcbItem *item, unsigned cases)
{
    return (cases & ~run->rail.facts.model.cases) == 0U
        ? true : refuse(run, "unknown_case", item, "cases",
            "The rail model does not have this operating case.");
}

static bool span_has(const CpPcbModel *m, const CpRailSpan *span,
                     const char *name)
{
    for (size_t i = 0U; i < span->count; ++i) {
        if (cp_text_is(m->nets[span->start + i], name)) {
            return true;
        }
    }
    return false;
}

static bool shares_net(const CpPcbModel *m, const CpRailSpan *left, // NOLINT(bugprone-easily-swappable-parameters)
                       const CpRailSpan *right)
{
    for (size_t i = 0U; i < left->count; ++i) {
        if (span_has(m, right, m->nets[left->start + i])) {
            return true;
        }
    }
    return false;
}

/* KiCad uses one rule for each net, so two groups with a common net would
 * remove that net from the first group. */
static bool one_skew_group(CpPcbRun *run, size_t index)
{
    const CpPcbModel *m = &run->model;
    const CpPcbObligation *o = &m->obligations[index];
    for (size_t i = 0U; i < index && o->limits[CP_PCB_MAX_SKEW].stated; ++i) {
        const CpPcbObligation *other = &m->obligations[i];
        if (other->limits[CP_PCB_MAX_SKEW].stated
            && shares_net(m, &o->nets, &other->nets)) {
            return refuse(run, "overlapping_group", &m->items[o->item],
                          m->items[other->item].id,
                          "A net can be in one group with a skew limit only.");
        }
    }
    return true;
}

static bool join_obligation(CpPcbRun *run, size_t index)
{
    const CpPcbObligation *o = &run->model.obligations[index];
    const CpPcbItem *item = &run->model.items[o->item];
    return (bool)(join_nets(run, item, &o->nets)
                  && join_nets(run, item, &o->away)
                  && join_pins(run, item, &o->pins)
                  && join_reference(run, item, o->reference)
                  && join_requirement(run, item, o->requirement)
                  && join_cases(run, item, o->cases)
                  && one_skew_group(run, index));
}

bool cp_pcb_bind(CpPcbRun *run)
{
    if (run == NULL) {
        return false;
    }
    const CpPcbModel *m = &run->model;
    for (size_t i = 0U; i < (size_t)CP_CIRCUIT_MAX_NETS; ++i) {
        run->check.class_of[i] = CP_PCB_NONE;
    }
    for (size_t i = 0U; i < m->class_count; ++i) {
        if (!join_class(run, i)) {
            return false;
        }
    }
    for (size_t i = 0U; i < m->obligation_count; ++i) {
        if (!join_obligation(run, i)) {
            return false;
        }
    }
    return (bool)(join_table(run, m->environment.clearance,
                             CP_PCB_TABLE_CLEARANCE)
                  && join_table(run, m->environment.creepage,
                                CP_PCB_TABLE_CREEPAGE));
}
