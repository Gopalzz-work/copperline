#include "rail_eval.h"
#include "text.h"

/* The order and the time of the rails at power-up, the contacts of the
 * connectors, and the items of the circuit that no declaration covers. */

/* Sequences */

/* The rails from one rail to its start event. */
typedef struct {
    int rails[CP_RAIL_MAX_RAILS];
    size_t count;
} Chain;

/* Return false for a chain that comes back to a rail. */
static bool follow(const CpRailEval *e, CpRailTrace *trace, const char *name,
                   Chain *chain)
{
    const CpRailModel *m = &e->facts->model;
    const char *next = name;
    chain->count = 0U;
    while (next[0] != '\0') {
        int rail = cp_rail_find(m, CP_RAIL_DECL_RAIL, next);
        if (rail < 0 || chain->count >= (size_t)CP_RAIL_MAX_RAILS) {
            return false;
        }
        chain->rails[chain->count] = rail;
        chain->count++;
        next = cp_rail_read(e, trace, rail)->after;
    }
    return true;
}

/* Add the times of the rails before the position end. */
static bool sum_times(const CpRailEval *e, CpRailTrace *trace,
                      const Chain *chain, size_t end, int point, // NOLINT(bugprone-easily-swappable-parameters)
                      int64_t out[2])
{
    bool good = true;
    out[0] = 0;
    out[1] = 0;
    for (size_t i = 0U; i < end; ++i) {
        CpRailValue ready;
        good = (bool)(cp_rail_number(e, trace, chain->rails[i], CP_RAIL_READY,
                                     point, CP_RAIL_NEED_BOTH, &ready)
                      && cp_rail_add(out[0], ready.low, &out[0])
                      && cp_rail_add(out[1], ready.high, &out[1]) && good);
    }
    return good;
}

bool cp_rail_separation(const CpRailEval *e, CpRailTrace *trace, int sequence, // NOLINT(bugprone-easily-swappable-parameters)
                        int point, int64_t out[2])
{
    const CpRailDeclaration *d = &e->facts->model.items[sequence];
    Chain first;
    Chain second;
    bool good = follow(e, trace, d->net, &first);
    good = (bool)(follow(e, trace, d->other, &second) && good);
    size_t a = 0U;
    size_t b = 0U;
    bool common = false;
    for (size_t i = 0U; good && i < first.count && !common; ++i) {
        for (size_t k = 0U; k < second.count && !common; ++k) {
            common = (bool)(first.rails[i] == second.rails[k]);
            a = i;
            b = k;
        }
    }
    if (!common) {
        cp_rail_block_input(e, trace, CP_RAIL_CODE_NO_COMMON_START,
                            CP_RAIL_INPUT_DECLARATION, (size_t)sequence);
        return false;
    }
    int64_t early[2] = {0, 0};
    int64_t late[2] = {0, 0};
    good = sum_times(e, trace, &first, a, point, early);
    good = (bool)(sum_times(e, trace, &second, b, point, late) && good);
    good = (bool)(good && cp_rail_subtract(late[0], early[1], &out[0])
                  && cp_rail_subtract(late[1], early[0], &out[1]));
    if (!good && trace->blocker_count == 0U) {
        cp_rail_block_input(e, trace, CP_RAIL_CODE_OVERFLOW,
                            CP_RAIL_INPUT_DECLARATION, (size_t)sequence);
    }
    return good;
}

static void check_sequence(const CpRailEval *e, int index, int point)
{
    const CpRailDeclaration *d = &e->facts->model.items[index];
    const CpRailKey key = {"sequence", d->id, "", point, CP_RAIL_NONE};
    CpRailResult *r = cp_rail_begin(e, &key);
    if (r == NULL) {
        return;
    }
    CpRailValue delay;
    int64_t time[2] = {0, 0};
    int64_t low = 0;
    int64_t high = INT64_MAX;
    (void)cp_rail_read(e, &r->trace, index);
    r->requirements = index;
    cp_rail_place_net(d->other, &r->limiting);
    cp_rail_place_net(d->net, &r->counterpart);
    bool good = cp_rail_number(e, &r->trace, index, CP_RAIL_DELAY, point,
                               CP_RAIL_NEED_LOW, &delay);
    good = (bool)(cp_rail_separation(e, &r->trace, index, point, time) && good);
    if (good && (!cp_rail_subtract(time[0], delay.low, &low)
                 || (delay.has_high
                     && !cp_rail_subtract(delay.high, time[1], &high)))) {
        cp_rail_block(&r->trace, CP_RAIL_CODE_OVERFLOW, r->id);
    }
    bool minimum = (bool)(low <= high);
    const int64_t pair[2] = {minimum ? time[0] : time[1],
                             minimum ? delay.low : delay.high};
    cp_rail_compare(r, pair, minimum, CP_DIM_TIME,
                    minimum ? CP_RAIL_CODE_SEQUENCE_ORDER
                            : CP_RAIL_CODE_SEQUENCE_LATE);
}

/* Connectors */

static bool drives(CpRailRole role)
{
    return (bool)(role != CP_RAIL_INPUT && role != CP_RAIL_PULL_UP);
}

static bool receives(CpRailRole role)
{
    return (bool)(role == CP_RAIL_INPUT || role == CP_RAIL_BIDIRECTIONAL
                  || role == CP_RAIL_OPEN_DRAIN_IO);
}

/* True when the port of the pin has the direction of a signal contact. A
 * contact without a port has no direction, and check_contact blocks it. */
static bool direction_agrees(const CpRailFacts *f, int pin, // NOLINT(bugprone-easily-swappable-parameters)
                             CpRailContactRole role)
{
    if (f->pins[pin].port < 0) {
        return true;
    }
    CpRailRole port = (CpRailRole)f->model.items[f->pins[pin].port].choice;
    return (bool)((role == CP_RAIL_CONTACT_SIGNAL_OUT || drives(port))
                  && (role == CP_RAIL_CONTACT_SIGNAL_IN || receives(port)));
}

/* Compare the role of a contact with the declarations of its net. */
static bool role_agrees(const CpRailFacts *f, int pin, CpRailContactRole role)
{
    int net = f->graph.pins[pin].net_index;
    bool rail = (bool)(net >= 0 && f->nets[net].rail >= 0);
    bool ret = (bool)(net >= 0 && f->nets[net].ret >= 0);
    switch (role) {
    case CP_RAIL_CONTACT_POWER_IN:
        return (bool)(rail && f->pins[pin].use == CP_RAIL_USE_OUTPUT);
    case CP_RAIL_CONTACT_POWER_OUT:
        return (bool)(rail && f->pins[pin].use == CP_RAIL_USE_LOAD);
    case CP_RAIL_CONTACT_RETURN:
        return ret;
    case CP_RAIL_CONTACT_SIGNAL_IN:
    case CP_RAIL_CONTACT_SIGNAL_OUT:
    case CP_RAIL_CONTACT_BIDIRECTIONAL:
        return (bool)(!rail && !ret && direction_agrees(f, pin, role));
    case CP_RAIL_CONTACT_OPEN:
    default:
        return true;
    }
}

static CpRailCode mate_code(CpRailContactRole role, CpRailContactRole mate)
{
    static const CpRailContactRole wanted[] = {
        CP_RAIL_CONTACT_OPEN, CP_RAIL_CONTACT_POWER_OUT,
        CP_RAIL_CONTACT_POWER_IN, CP_RAIL_CONTACT_RETURN,
        CP_RAIL_CONTACT_SIGNAL_OUT, CP_RAIL_CONTACT_SIGNAL_IN,
        CP_RAIL_CONTACT_BIDIRECTIONAL, CP_RAIL_CONTACT_OPEN};
    if (role == CP_RAIL_CONTACT_POWER_OUT
        && mate == CP_RAIL_CONTACT_POWER_OUT) {
        return CP_RAIL_CODE_SOURCE_AGAINST_SOURCE;
    }
    return role == CP_RAIL_CONTACT_OPEN || wanted[role] == mate
        ? CP_RAIL_CODE_NONE : CP_RAIL_CODE_MATE_ROLE;
}

static bool mate_repeated(const CpRailModel *m, const CpRailDeclaration *d,
                          const CpRailContact *contact)
{
    for (size_t i = 0U; i < d->contacts.count; ++i) {
        const CpRailContact *other = &m->contacts[d->contacts.start + i];
        if (other != contact && cp_text_is(other->mate_pin, contact->mate_pin)) {
            return true;
        }
    }
    return false;
}

static const CpRailContact *find_contact(const CpRailModel *m,
                                         const CpRailDeclaration *d,
                                         const char *pin)
{
    for (size_t i = 0U; i < d->contacts.count; ++i) {
        const CpRailContact *c = &m->contacts[d->contacts.start + i];
        if (cp_text_is(c->pin, pin)) {
            return c;
        }
    }
    return NULL;
}

static CpRailCode contact_code(const CpRailFacts *f, const CpRailDeclaration *d,
                               const CpRailContact *contact, int pin)
{
    int net = f->graph.pins[pin].net_index;
    if (!cp_text_is(contact->net, net < 0 ? "" : f->graph.nets[net].name)) {
        return CP_RAIL_CODE_WRONG_NET;
    }
    if (!role_agrees(f, pin, contact->role)) {
        return CP_RAIL_CODE_WRONG_CONTACT_ROLE;
    }
    if (mate_repeated(&f->model, d, contact)) {
        return CP_RAIL_CODE_DUPLICATE_MATE_PIN;
    }
    return mate_code(contact->role, contact->mate_role);
}

/* A signal of the mating part without a port was compared with nothing. Only a
 * reviewed statement that excludes its net replaces the port. */
static void block_contact(const CpRailEval *e, CpRailTrace *trace, int pin)
{
    const CpRailFacts *f = e->facts;
    int exclusion = f->nets[f->graph.pins[pin].net_index].exclusion;
    if (exclusion >= 0) {
        (void)cp_rail_read(e, trace, exclusion);
    } else {
        cp_rail_block_pin(f, trace, CP_RAIL_CODE_UNDECLARED_PORT, pin);
    }
}

static void check_contact(const CpRailEval *e, int index, int pin) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRailFacts *f = e->facts;
    const CpRailDeclaration *d = &f->model.items[index];
    const CpCircuitPin *p = &f->graph.pins[pin];
    const CpRailContact *contact = find_contact(&f->model, d, p->number);
    const CpRailKey key = {"connector", d->id, p->number, CP_RAIL_NONE,
                           CP_RAIL_NONE};
    if (contact == NULL && p->net_index < 0) {
        return;
    }
    CpRailResult *r = cp_rail_begin(e, &key);
    if (r == NULL) {
        return;
    }
    (void)cp_rail_read(e, &r->trace, index);
    cp_rail_place_pin(f, pin, &r->limiting);
    if (p->net_index >= 0) {
        (void)cp_rail_read_net(e, &r->trace, p->net_index);
    }
    if (f->pins[pin].port >= 0) {
        (void)cp_rail_read(e, &r->trace, f->pins[pin].port);
    }
    if (contact == NULL) {
        cp_rail_block(&r->trace, CP_RAIL_CODE_UNDECLARED_CONTACT, r->id);
        cp_rail_finish(r, CP_RAIL_CODE_NONE);
        return;
    }
    r->trace.assumptions |= (unsigned)CP_RAIL_ASSUME_MATE;
    (void)cp_copy(r->counterpart.component, sizeof r->counterpart.component,
                  "mating part");
    (void)cp_copy(r->counterpart.pin, sizeof r->counterpart.pin,
                  contact->mate_pin);
    CpRailCode code = contact_code(f, d, contact, pin);
    if (code == CP_RAIL_CODE_NONE && f->pins[pin].signal_contact
        && f->pins[pin].port < 0) {
        block_contact(e, &r->trace, pin);
    }
    cp_rail_finish(r, code);
}

static void check_connector(const CpRailEval *e, int index)
{
    const CpRailFacts *f = e->facts;
    int component = cp_rail_component(f, f->model.items[index].id);
    if (!f->components[component].fitted) {
        return;
    }
    for (size_t i = 0U; i < f->graph.pin_count; ++i) {
        if (f->graph.pins[i].component_index == (unsigned)component) {
            check_contact(e, index, (int)i);
        }
    }
}

static void check_sequence_cases(const CpRailEval *e, int index)
{
    for (int point = 0; point < CP_OPERATING_COUNT; ++point) {
        if (cp_rail_case_used(e, point)) {
            check_sequence(e, index, point);
        }
    }
}

void cp_rail_check_order(const CpRailEval *e)
{
    const CpRailModel *m = &e->facts->model;
    for (size_t i = 0U; i < m->count; ++i) {
        if (m->items[i].kind == CP_RAIL_DECL_SEQUENCE) {
            check_sequence_cases(e, (int)i);
        } else if (m->items[i].kind == CP_RAIL_DECL_CONNECTOR) {
            check_connector(e, (int)i);
        }
    }
}

/* Scope */

static CpRailResult *begin_scope(const CpRailEval *e, const char *subject,
                                 const char *item)
{
    const CpRailKey key = {"scope", subject, item, CP_RAIL_NONE, CP_RAIL_NONE};
    return cp_rail_begin(e, &key);
}

static bool is_power(CpPinType type)
{
    return (bool)(type == CP_PIN_POWER_IN || type == CP_PIN_POWER_OUT);
}

/* True for a pin that can connect a part to a net. */
static bool is_connected(CpPinType type)
{
    return (bool)(type != CP_PIN_FREE && type != CP_PIN_NO_CONNECT);
}

/* True for a pin that must not be on a rail or on a return without a port. A
 * load or the input of a source states a current, but not the limits of the
 * pin. An output on such a net is a failure of the result drive, and so is the
 * output of a source on a return. A rail names an unconnected pin in its
 * budget, but a return has no budget of its pins. */
static bool needs_port(const CpRailFacts *f, int pin)
{
    const CpRailPin *p = &f->pins[pin];
    bool ret = (bool)(f->nets[f->graph.pins[pin].net_index].ret >= 0);
    if (p->port >= 0 || p->use == CP_RAIL_USE_OUTPUT) {
        return false;
    }
    return (bool)((ret && (p->type == CP_PIN_POWER_OUT
                           || p->type == CP_PIN_NO_CONNECT))
                  || (p->type != CP_PIN_OUTPUT
                      && cp_rail_signal_type(p->type)));
}

/* The code for a net that needs a declaration and has none. */
static CpRailCode net_code(const CpRailFacts *f, size_t index)
{
    const CpRailNet *net = &f->nets[index];
    bool tied = (bool)(net->rail >= 0 || net->ret >= 0);
    bool connected = false;
    bool port = false;
    for (size_t i = 0U; i < (size_t)f->graph.nets[index].pin_count; ++i) {
        int pin = cp_circuit_net_pin(&f->graph, index, i);
        if (pin < 0
            || !f->components[f->graph.pins[pin].component_index].fitted) {
            continue;
        }
        if (tied) {
            port = (bool)(port || needs_port(f, pin));
            continue;
        }
        if (is_power(f->pins[pin].type)) {
            return CP_RAIL_CODE_UNDECLARED_RAIL;
        }
        connected = (bool)(connected || is_connected(f->pins[pin].type));
        port = (bool)(port || f->pins[pin].port >= 0);
    }
    if (tied) {
        return port ? CP_RAIL_CODE_UNDECLARED_PORT : CP_RAIL_CODE_NONE;
    }
    return connected && !port && net->interface < 0
        ? CP_RAIL_CODE_UNDECLARED_INTERFACE : CP_RAIL_CODE_NONE;
}

/* Name each pin of a rail or a return that needs a port. */
static void block_pins(const CpRailFacts *f, CpRailTrace *trace, size_t index)
{
    for (size_t i = 0U; i < (size_t)f->graph.nets[index].pin_count; ++i) {
        int pin = cp_circuit_net_pin(&f->graph, index, i);
        if (pin >= 0
            && f->components[f->graph.pins[pin].component_index].fitted
            && needs_port(f, pin)) {
            cp_rail_block_pin(f, trace, CP_RAIL_CODE_UNDECLARED_PORT, pin);
        }
    }
}

static void check_net(const CpRailEval *e, size_t index)
{
    const CpRailFacts *f = e->facts;
    CpRailCode code = net_code(f, index);
    int exclusion = f->nets[index].exclusion;
    if (code == CP_RAIL_CODE_NONE && exclusion < 0) {
        return;
    }
    const char *name = f->graph.nets[index].name;
    CpRailResult *r = begin_scope(e, "net", name);
    if (r == NULL) {
        return;
    }
    (void)cp_rail_read_net(e, &r->trace, (int)index);
    cp_rail_place_net(name, &r->limiting);
    if (exclusion >= 0) {
        (void)cp_rail_read(e, &r->trace, exclusion);
        cp_rail_not_applicable(r, CP_RAIL_CODE_OUT_OF_SCOPE);
        return;
    }
    if (code == CP_RAIL_CODE_UNDECLARED_PORT) {
        block_pins(f, &r->trace, index);
    } else {
        cp_rail_block_input(e, &r->trace, code, CP_RAIL_INPUT_NET, index);
    }
    cp_rail_finish(r, CP_RAIL_CODE_NONE);
}

static bool has_connector(const CpRailFacts *f, const CpRailDeclaration *source)
{
    return (bool)(cp_rail_find(&f->model, CP_RAIL_DECL_CONNECTOR,
                               cp_rail_name(f, &source->components, 0U)) >= 0);
}

static void check_component(const CpRailEval *e, size_t index)
{
    const CpRailComponent *c = &e->facts->components[index];
    if (!c->fitted || (!c->record_incomplete && !c->number_conflict)) {
        return;
    }
    const char *name = e->facts->graph.components[index].source_component_id;
    CpRailResult *r = begin_scope(e, "component", name);
    if (r == NULL) {
        return;
    }
    cp_rail_mark(e, &r->trace, CP_RAIL_INPUT_COMPONENT, index);
    (void)cp_copy(r->limiting.component, sizeof r->limiting.component, name);
    cp_rail_block_input(e, &r->trace, c->record_incomplete
                            ? CP_RAIL_CODE_INCOMPLETE_RECORD
                            : CP_RAIL_CODE_PART_NUMBER,
                        CP_RAIL_INPUT_COMPONENT, index);
    cp_rail_finish(r, CP_RAIL_CODE_NONE);
}

/* Give one group to all rails that the sequences connect. */
static void group_rails(const CpRailEval *e, size_t groups[CP_RAIL_MAX_RAILS])
{
    const CpRailModel *m = &e->facts->model;
    for (size_t i = 0U; i < e->check->rail_count; ++i) {
        groups[i] = i;
    }
    for (size_t i = 0U; i < m->count; ++i) {
        const CpRailDeclaration *d = &m->items[i];
        if (d->kind != CP_RAIL_DECL_SEQUENCE) {
            continue;
        }
        size_t from = groups[cp_rail_position(
            e, cp_rail_find(m, CP_RAIL_DECL_RAIL, d->net))];
        size_t to = groups[cp_rail_position(
            e, cp_rail_find(m, CP_RAIL_DECL_RAIL, d->other))];
        for (size_t k = 0U; k < e->check->rail_count; ++k) {
            groups[k] = groups[k] == from ? to : groups[k];
        }
    }
}

/* The sequences must connect all rails, or a reviewed statement says that no
 * other order is necessary. One sequence says nothing about a third rail. */
static void check_sequences_stated(const CpRailEval *e)
{
    const CpRailModel *m = &e->facts->model;
    size_t groups[CP_RAIL_MAX_RAILS] = {0U};
    int exclusion = cp_rail_find(m, CP_RAIL_DECL_EXCLUSION, "sequence");
    bool excluded = (bool)(exclusion >= 0
                           && m->items[exclusion].after[0] != '\0');
    bool open = false;
    group_rails(e, groups);
    for (size_t i = 1U; i < e->check->rail_count; ++i) {
        open = (bool)(open || groups[i] != groups[0]);
    }
    CpRailResult *r = open || excluded ? begin_scope(e, "sequence", "") : NULL;
    if (r == NULL) {
        return;
    }
    cp_rail_mark(e, &r->trace, CP_RAIL_INPUT_MODEL,
                 (size_t)CP_RAIL_MODEL_SEQUENCES);
    if (excluded) {
        (void)cp_rail_read(e, &r->trace, exclusion);
        cp_rail_not_applicable(r, CP_RAIL_CODE_OUT_OF_SCOPE);
        return;
    }
    for (size_t i = 1U; i < e->check->rail_count; ++i) {
        if (groups[i] != groups[0]) {
            cp_rail_block_input(e, &r->trace, CP_RAIL_CODE_SEQUENCE_NOT_STATED,
                CP_RAIL_INPUT_DECLARATION,
                (size_t)cp_rail_find(m, CP_RAIL_DECL_RAIL, e->check->rails[i]));
        }
    }
    cp_rail_finish(r, CP_RAIL_CODE_NONE);
}

/* A case that a number or a requirement has and that the model does not list
 * is a case that nothing checks. */
static void check_cases_listed(const CpRailEval *e)
{
    unsigned open = cp_rail_stated_cases(e->facts) & ~e->facts->model.cases;
    for (int point = 0; point < (int)CP_OPERATING_COUNT; ++point) {
        const CpRailKey key = {"scope", "case", "", point, CP_RAIL_NONE};
        CpRailResult *r = (open & (1U << (unsigned)point)) != 0U
            ? cp_rail_begin(e, &key) : NULL;
        if (r != NULL) {
            cp_rail_mark(e, &r->trace, CP_RAIL_INPUT_MODEL,
                         (size_t)CP_RAIL_MODEL_CASES);
            cp_rail_block_input(e, &r->trace, CP_RAIL_CODE_CASE_NOT_STATED,
                                CP_RAIL_INPUT_MODEL,
                                (size_t)CP_RAIL_MODEL_CASES);
            cp_rail_finish(r, CP_RAIL_CODE_NONE);
        }
    }
}

/* A declaration of parts that are not fitted has nothing to state. */
static bool is_present(const CpRailFacts *f, const CpRailDeclaration *d)
{
    for (size_t i = 0U; i < d->components.count; ++i) {
        int at = cp_rail_component(f, cp_rail_name(f, &d->components, i));
        if (at >= 0 && f->components[at].fitted) {
            return true;
        }
    }
    return (bool)(d->components.count == 0U);
}

/* The results show the review and the numbers of the declarations that they
 * use. Each other declaration has a result here. Call this last. */
static void check_declarations_used(const CpRailEval *e)
{
    const CpRailFacts *f = e->facts;
    CpRailTrace all;
    cp_zero_bytes(&all, sizeof all);
    for (size_t i = 0U; i < e->check->result_count; ++i) {
        for (size_t k = 0U; k < (size_t)CP_RAIL_INPUT_WORDS; ++k) {
            all.used[k] |= e->check->results[i].trace.used[k];
        }
    }
    /* A declaration has the same index in the model and in the inputs. */
    for (size_t i = 0U; i < f->model.count; ++i) {
        if ((all.used[i / 32U] & (1U << (unsigned)(i % 32U))) != 0U
            || !is_present(f, &f->model.items[i])) {
            continue;
        }
        CpRailResult *r = begin_scope(e, "declaration", e->check->inputs[i].id);
        if (r != NULL) {
            (void)cp_rail_read(e, &r->trace, (int)i);
            cp_rail_block_input(e, &r->trace, CP_RAIL_CODE_UNUSED_DECLARATION,
                                CP_RAIL_INPUT_DECLARATION, i);
            cp_rail_finish(r, CP_RAIL_CODE_NONE);
        }
    }
}

/* An external source comes through a connector. */
static void check_source_connector(const CpRailEval *e, size_t index)
{
    const CpRailFacts *f = e->facts;
    const CpRailDeclaration *d = &f->model.items[index];
    if (d->kind != CP_RAIL_DECL_SOURCE
        || d->choice != (unsigned)CP_RAIL_EXTERNAL || has_connector(f, d)) {
        return;
    }
    CpRailResult *r = begin_scope(e, "connector", d->id);
    if (r != NULL) {
        (void)cp_rail_read(e, &r->trace, (int)index);
        cp_rail_block_input(e, &r->trace, CP_RAIL_CODE_UNDECLARED_CONNECTOR,
                            CP_RAIL_INPUT_DECLARATION, index);
        cp_rail_finish(r, CP_RAIL_CODE_NONE);
    }
}

void cp_rail_check_scope(const CpRailEval *e)
{
    const CpRailFacts *f = e->facts;
    for (size_t i = 0U; i < f->graph.net_count; ++i) {
        check_net(e, i);
    }
    for (size_t i = 0U; i < f->graph.component_count; ++i) {
        check_component(e, i);
    }
    for (size_t i = 0U; i < f->model.count; ++i) {
        check_source_connector(e, i);
    }
    check_sequences_stated(e);
    check_cases_listed(e);
    check_declarations_used(e);
}
