#include "rail.h"
#include "text.h"

/* Join the rail model to the circuit, the plan, the requirements and the part
 * records. A name that a source does not have is an error of the input. A
 * number or a review that is missing stops the results that need it. */

bool cp_rail_refuse(CpRailError *error, const char *reason, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *message)
{
    if (error->error.status == CP_STATUS_OK) {
        CpText text;
        cp_error_set(&error->error, CP_STATUS_INPUT, "invalid_input", reason,
                     message, "Correct the input and do the check again.");
        cp_text_init(&text, error->path, sizeof error->path);
        cp_text_add(&text, path);
    }
    return false;
}

/* Refuse a name in a declaration. */
static bool refuse_name(CpRailError *error, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                        const CpRailDeclaration *d, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *message)
{
    char path[CP_RAIL_ID_CAP] = {0};
    CpText text;
    cp_text_init(&text, path, sizeof path);
    cp_text_add(&text, cp_rail_kind_name(d->kind));
    cp_text_char(&text, ':');
    cp_text_add(&text, d->id);
    cp_text_add(&text, ": ");
    cp_text_add(&text, name);
    return cp_rail_refuse(error, reason, path, message);
}

int cp_rail_component(const CpRailFacts *facts, const char *id)
{
    return cp_circuit_find_component_id(&facts->graph, id);
}

int cp_rail_pin(const CpRailFacts *facts, int component, const char *number)
{
    for (size_t i = 0U; component >= 0 && i < facts->graph.pin_count; ++i) {
        const CpCircuitPin *pin = &facts->graph.pins[i];
        if (pin->component_index == (unsigned)component
            && cp_text_is(pin->number, number)) {
            return (int)i;
        }
    }
    return CP_RAIL_NONE;
}

int cp_rail_of_pin(const CpRailFacts *facts, int pin)
{
    int net = pin < 0 ? CP_RAIL_NONE : facts->graph.pins[pin].net_index;
    return net < 0 ? CP_RAIL_NONE : facts->nets[net].rail;
}

const char *cp_rail_name(const CpRailFacts *facts, const CpRailSpan *span,
                         size_t index)
{
    return index < span->count ? facts->model.names[span->start + index] : "";
}

/* Components and nets */

static bool bind_components(CpRailFacts *f, CpRailError *error)
{
    for (size_t i = 0U; i < f->plan.component_count; ++i) {
        const CpPlanComponent *planned = &f->plan.components[i];
        int index = cp_rail_component(f, planned->component);
        if (index < 0) {
            return cp_rail_refuse(error, "unknown_component",
                planned->component, "The circuit does not have a component of the plan.");
        }
        CpRailComponent *c = &f->components[index];
        c->part = cp_schem_plan_part(&f->plan, planned->part);
        if (c->part >= f->plan.part_count) {
            return cp_rail_refuse(error, "unknown_part", planned->part,
                                  "The plan does not have this part.");
        }
        c->planned = true;
        c->fitted = planned->fitted;
    }
    for (size_t i = 0U; i < f->graph.component_count; ++i) {
        if (!f->components[i].planned) {
            return cp_rail_refuse(error, "component_not_in_plan",
                f->graph.components[i].source_component_id,
                "The plan does not give a part for this component.");
        }
    }
    return true;
}

static bool set_net(CpRailFacts *f, size_t index, const char *name,
                    CpRailError *error)
{
    const CpRailDeclaration *d = &f->model.items[index];
    int net = cp_circuit_find_net(&f->graph, name);
    if (net < 0) {
        return refuse_name(error, "unknown_net", d, name,
                           "The circuit does not have this net.");
    }
    CpRailNet *item = &f->nets[net];
    if (item->rail >= 0 || item->ret >= 0 || item->interface >= 0
        || item->exclusion >= 0) {
        return refuse_name(error, "duplicate_net", d, name,
            "Another declaration already gives a role to this net.");
    }
    switch (d->kind) {
    case CP_RAIL_DECL_RAIL: item->rail = (int)index; break;
    case CP_RAIL_DECL_RETURN: item->ret = (int)index; break;
    case CP_RAIL_DECL_INTERFACE: item->interface = (int)index; break;
    case CP_RAIL_DECL_SOURCE:
    case CP_RAIL_DECL_LOAD:
    case CP_RAIL_DECL_PORT:
    case CP_RAIL_DECL_CONNECTOR:
    case CP_RAIL_DECL_SEQUENCE:
    case CP_RAIL_DECL_EXCLUSION:
    case CP_RAIL_DECL_COUNT:
    default: item->exclusion = (int)index; break;
    }
    return true;
}

/* Give the nets that one declaration names to it. */
static bool bind_net_names(CpRailFacts *f, size_t index, CpRailError *error)
{
    const CpRailDeclaration *d = &f->model.items[index];
    bool owner = (bool)(d->kind == CP_RAIL_DECL_RAIL
                        || d->kind == CP_RAIL_DECL_RETURN
                        || d->kind == CP_RAIL_DECL_INTERFACE);
    const char *name = owner ? d->id : d->net;
    if ((owner || (d->kind == CP_RAIL_DECL_EXCLUSION && name[0] != '\0'))
        && !set_net(f, index, name, error)) {
        return false;
    }
    for (size_t i = 0U; i < d->nets.count; ++i) {
        if (!set_net(f, index, cp_rail_name(f, &d->nets, i), error)) {
            return false;
        }
    }
    return true;
}

static bool bind_nets(CpRailFacts *f, CpRailError *error)
{
    for (size_t i = 0U; i < (size_t)CP_CIRCUIT_MAX_NETS; ++i) {
        f->nets[i] = (CpRailNet){CP_RAIL_NONE, CP_RAIL_NONE, CP_RAIL_NONE,
                                 CP_RAIL_NONE};
    }
    for (size_t i = 0U; i < f->model.count; ++i) {
        if (!bind_net_names(f, i, error)) {
            return false;
        }
    }
    return true;
}

/* Pins */

typedef struct {
    CpRailFacts *facts;
    CpRailError *error;
    size_t index; /* The declaration. */
    CpRailUse use;
} PinJob;

static bool own_pin(const PinJob *job, int component, const char *number)
{
    CpRailFacts *f = job->facts;
    const CpRailDeclaration *d = &f->model.items[job->index];
    int at = cp_rail_pin(f, component, number);
    if (at < 0) {
        return refuse_name(job->error, "unknown_pin", d, number,
            "A component of this declaration does not have this pin.");
    }
    CpRailPin *pin = &f->pins[at];
    int *owner = job->use == CP_RAIL_USE_NONE ? &pin->port
                                              : &pin->supply_owner;
    if (*owner >= 0) {
        return refuse_name(job->error, "duplicate_pin", d, number,
            "Another declaration already has this pin, so its load would count two times.");
    }
    *owner = (int)job->index;
    if (job->use != CP_RAIL_USE_NONE) {
        pin->use = job->use;
    }
    return true;
}

static bool own_component_pins(const PinJob *job, int component,
                               const CpRailSpan *pins)
{
    for (size_t i = 0U; i < pins->count; ++i) {
        if (!own_pin(job, component, cp_rail_name(job->facts, pins, i))) {
            return false;
        }
    }
    return true;
}

/* Give each pin of the span in each component to the declaration. */
static bool own_pins(const PinJob *job, const CpRailSpan *pins)
{
    CpRailFacts *f = job->facts;
    const CpRailDeclaration *d = &f->model.items[job->index];
    for (size_t c = 0U; c < d->components.count; ++c) {
        int component = cp_rail_component(f, cp_rail_name(f, &d->components, c));
        if (!own_component_pins(job, component, pins)) {
            return false;
        }
        if (d->kind == CP_RAIL_DECL_PORT && d->other[0] != '\0'
            && cp_rail_pin(f, component, d->other) < 0) {
            return refuse_name(job->error, "unknown_pin", d, d->other,
                "A component of this declaration does not have this supply pin.");
        }
    }
    return true;
}

static bool bind_contacts(CpRailFacts *f, const CpRailDeclaration *d,
                          CpRailError *error)
{
    for (size_t i = 0U; i < d->contacts.count; ++i) {
        const CpRailContact *c = &f->model.contacts[d->contacts.start + i];
        int pin = cp_rail_pin(f, cp_rail_component(f, d->id), c->pin);
        if (pin < 0) {
            return refuse_name(error, "unknown_pin", d, c->pin,
                               "The connector does not have this pin.");
        }
        f->pins[pin].signal_contact =
            (bool)(c->role == CP_RAIL_CONTACT_SIGNAL_IN
                   || c->role == CP_RAIL_CONTACT_SIGNAL_OUT
                   || c->role == CP_RAIL_CONTACT_BIDIRECTIONAL);
    }
    return true;
}

static bool bind_pins(CpRailFacts *f, size_t index, CpRailError *error)
{
    const CpRailDeclaration *d = &f->model.items[index];
    for (size_t i = 0U; i < d->components.count; ++i) {
        const char *name = cp_rail_name(f, &d->components, i);
        if (cp_rail_component(f, name) < 0) {
            return refuse_name(error, "unknown_component", d, name,
                               "The circuit does not have this component.");
        }
    }
    PinJob job = {f, error, index, CP_RAIL_USE_NONE};
    if (d->kind == CP_RAIL_DECL_LOAD) {
        job.use = CP_RAIL_USE_LOAD;
    } else if (d->kind == CP_RAIL_DECL_SOURCE) {
        job.use = CP_RAIL_USE_OUTPUT;
    } else if (d->kind == CP_RAIL_DECL_CONNECTOR) {
        return bind_contacts(f, d, error);
    }
    if (!own_pins(&job, &d->pins)) {
        return false;
    }
    job.use = CP_RAIL_USE_INPUT;
    return own_pins(&job, &d->inputs);
}

/* Names of rails and requirements */

static bool rail_known(const CpRailFacts *f, const CpRailDeclaration *d,
                       const char *name, CpRailError *error)
{
    return name[0] == '\0'
            || cp_rail_find(&f->model, CP_RAIL_DECL_RAIL, name) >= 0
        ? true
        : refuse_name(error, "unknown_rail", d, name,
                      "The model does not declare this rail.");
}

static bool bind_names(const CpRailFacts *f, const CpRailDeclaration *d,
                       CpRailError *error)
{
    if (d->kind == CP_RAIL_DECL_RAIL) {
        if (cp_circuit_find_net(&f->graph, d->other) < 0) {
            return refuse_name(error, "unknown_net", d, d->other,
                               "The circuit does not have this net.");
        }
        return rail_known(f, d, d->after, error);
    }
    if (d->kind == CP_RAIL_DECL_SEQUENCE) {
        return (bool)(rail_known(f, d, d->net, error)
                      && rail_known(f, d, d->other, error));
    }
    return true;
}

static int requirement_index(const CpRailFacts *f, const char *id)
{
    const CpRequirementSet *set = &f->requirements.requirements;
    for (size_t i = 0U; i < set->requirement_count; ++i) {
        if (cp_text_is(set->requirements[i].id, id)) {
            return (int)i;
        }
    }
    return CP_RAIL_NONE;
}

static bool own_requirement(CpRailFacts *f, size_t index, const char *id,
                            CpRailError *error)
{
    const CpRailDeclaration *d = &f->model.items[index];
    int at = requirement_index(f, id);
    if (at < 0) {
        return refuse_name(error, "unknown_requirement", d, id,
            "The requirements file does not have this requirement.");
    }
    if (f->requirement_owner[at] >= 0 || f->requirement_exclusion[at] >= 0) {
        return refuse_name(error, "duplicate_requirement", d, id,
            "Another declaration already names this requirement.");
    }
    int *owner = d->kind == CP_RAIL_DECL_EXCLUSION
        ? &f->requirement_exclusion[at] : &f->requirement_owner[at];
    *owner = (int)index;
    return true;
}

static bool bind_requirements(CpRailFacts *f, size_t index, CpRailError *error)
{
    const CpRailDeclaration *d = &f->model.items[index];
    for (size_t i = 0U; i < d->requirements.count; ++i) {
        if (!own_requirement(f, index, cp_rail_name(f, &d->requirements, i),
                             error)) {
            return false;
        }
    }
    return d->kind != CP_RAIL_DECL_EXCLUSION || d->other[0] == '\0'
        || own_requirement(f, index, d->other, error);
}

bool cp_rail_bind(CpRailFacts *facts, CpRailError *error)
{
    for (size_t i = 0U; i < (size_t)CP_CIRCUIT_MAX_PINS; ++i) {
        facts->pins[i].supply_owner = CP_RAIL_NONE;
        facts->pins[i].port = CP_RAIL_NONE;
    }
    for (size_t i = 0U; i < (size_t)CP_REQ_MAX_REQUIREMENTS; ++i) {
        facts->requirement_owner[i] = CP_RAIL_NONE;
        facts->requirement_exclusion[i] = CP_RAIL_NONE;
    }
    if (!bind_components(facts, error) || !bind_nets(facts, error)) {
        return false;
    }
    for (size_t i = 0U; i < facts->model.count; ++i) {
        if (!bind_pins(facts, i, error)
            || !bind_names(facts, &facts->model.items[i], error)
            || !bind_requirements(facts, i, error)) {
            return false;
        }
    }
    return true;
}

/* Part records */

static size_t record_pin(const CpPartRecord *record, const char *number)
{
    for (size_t i = 0U; i < record->pin_count; ++i) {
        if (cp_text_is(record->pins[i].number, number)) {
            return i;
        }
    }
    return record->pin_count;
}

bool cp_rail_apply_pins(CpRailFacts *facts, const CpPartRecord *record,
                        size_t part, CpRailError *error)
{
    size_t found = 0U;
    size_t components = 0U;
    for (size_t i = 0U; i < facts->graph.component_count; ++i) {
        components += facts->components[i].part == part ? 1U : 0U;
    }
    for (size_t i = 0U; i < facts->graph.pin_count; ++i) {
        const CpCircuitPin *pin = &facts->graph.pins[i];
        if (facts->components[pin->component_index].part != part) {
            continue;
        }
        size_t at = record_pin(record, pin->number);
        if (at >= record->pin_count) {
            return cp_rail_refuse(error, "unknown_pin", pin->source_port_id,
                "The part record does not have this pin of the circuit.");
        }
        facts->pins[i].type = record->pins[at].type;
        found++;
    }
    return found == components * record->pin_count
        ? true
        : cp_rail_refuse(error, "missing_pin", record->orderable_id,
            "The circuit does not have each pin of the part record.");
}

/* Compare two texts. Ignore the case and the spaces at both ends. */
static bool same_words(const char *left, const char *right)
{
    size_t ends[2] = {0U, 0U};
    size_t starts[2] = {0U, 0U};
    const char *const texts[2] = {left, right};
    for (size_t t = 0U; t < 2U; ++t) {
        for (size_t i = 0U; texts[t][i] != '\0'; ++i) {
            ends[t] = texts[t][i] == ' ' ? ends[t] : i + 1U;
            starts[t] = ends[t] == 0U ? i + 1U : starts[t];
        }
    }
    if (ends[0] - starts[0] != ends[1] - starts[1]) {
        return false;
    }
    for (size_t i = starts[0]; i < ends[0]; ++i) {
        unsigned char a = (unsigned char)left[i];
        unsigned char b = (unsigned char)right[starts[1] + i - starts[0]];
        a = a >= 'A' && a <= 'Z' ? (unsigned char)(a + 32U) : a;
        b = b >= 'A' && b <= 'Z' ? (unsigned char)(b + 32U) : b;
        if (a != b) {
            return false;
        }
    }
    return true;
}

static bool bound_value(bool stated, const CpQuantity *quantity,
                        CpDimension wanted, int64_t *out)
{
    CpDimension found = CP_DIM_NONE;
    return (bool)(stated && cp_unit_dimension(quantity->unit, &found)
                  && found == wanted && cp_quantity_canonical(quantity, out));
}

/* Take one bound of a rating, or compare it with the stated bound. */
static bool take_bound(bool rated, int64_t value, bool first, bool *has,
                       int64_t *out)
{
    if (*has) {
        return (bool)(rated && *out == value);
    }
    if (rated && !first) {
        return false;
    }
    *has = rated;
    *out = rated ? value : *out;
    return true;
}

static void take_rating(CpRailStatement *s, const CpPartRating *rating,
                        bool literal)
{
    CpDimension wanted = cp_rail_slot_dimension(s->slot);
    int64_t low = 0;
    int64_t high = 0;
    bool has_low = bound_value(rating->has_min, &rating->min, wanted, &low);
    bool has_high = bound_value(rating->has_max, &rating->max, wanted, &high);
    bool first = (bool)(s->rating_state == CP_RAIL_RATING_NONE && !literal);
    bool agrees = (bool)(has_low == rating->has_min
        && has_high == rating->has_max && (has_low || has_high)
        && take_bound(has_low, low, first, &s->has_low, &s->low)
        && take_bound(has_high, high, first, &s->has_high, &s->high));
    if (!agrees) {
        s->rating_state = CP_RAIL_RATING_CONFLICT;
        return;
    }
    s->rating_state = CP_RAIL_RATING_OK;
    if (s->evidence[0] == '\0') {
        (void)cp_copy(s->evidence, sizeof s->evidence, rating->evidence);
    }
    if (s->conditions[0] == '\0') {
        (void)cp_copy(s->conditions, sizeof s->conditions, rating->conditions);
    }
}

/* A statement that names a rating of the record. */
static void resolve_named(CpRailStatement *s, const CpPartRecord *record)
{
    if (s->rating_state != CP_RAIL_RATING_NONE
        && s->rating_state != CP_RAIL_RATING_OK) {
        return;
    }
    bool literal = (bool)(s->rating_state == CP_RAIL_RATING_NONE
                          && (s->has_low || s->has_high));
    for (size_t i = 0U; i < record->recommended.count; ++i) {
        const CpPartRating *rating = &record->recommended.items[i];
        if (same_words(rating->parameter, s->rating)
            && same_words(rating->conditions, s->rating_conditions)) {
            take_rating(s, rating, literal);
            return;
        }
    }
    s->rating_state = CP_RAIL_RATING_MISSING;
    for (size_t i = 0U; i < record->absolute_maximum.count; ++i) {
        if (same_words(record->absolute_maximum.items[i].parameter,
                       s->rating)) {
            s->rating_state = CP_RAIL_RATING_ABSOLUTE;
        }
    }
}

typedef enum {
    BOUND_EQUAL = 0, /* The rating has this bound. */
    BOUND_INSIDE,    /* The bound is not beyond the rating. */
    BOUND_BEYOND
} BoundRelation;

/* One bound of a statement for a comparison with the ratings of a record. */
typedef struct {
    CpDimension dimension;
    bool upper;
    int64_t value;
} StatedBound;

/* True when a rating of the list has this relation to the bound. */
static bool list_has(const CpPartRatings *ratings, const StatedBound *bound,
                     BoundRelation relation)
{
    for (size_t i = 0U; i < ratings->count; ++i) {
        const CpPartRating *rating = &ratings->items[i];
        int64_t value = 0;
        if (!bound_value(bound->upper ? rating->has_max : rating->has_min,
                         bound->upper ? &rating->max : &rating->min,
                         bound->dimension, &value)) {
            continue;
        }
        bool beyond = (bool)(bound->upper ? bound->value > value
                                          : bound->value < value);
        if (relation == BOUND_EQUAL ? value == bound->value
                                    : beyond == (relation == BOUND_BEYOND)) {
            return true;
        }
    }
    return false;
}

/* True when the bound is that of an absolute maximum and of no recommended
 * rating, or when it is beyond an absolute maximum and beyond each recommended
 * rating. */
static bool only_absolute(const CpPartRecord *record, const StatedBound *bound)
{
    return (bool)((list_has(&record->absolute_maximum, bound, BOUND_EQUAL)
                   && !list_has(&record->recommended, bound, BOUND_EQUAL))
                  || (list_has(&record->absolute_maximum, bound, BOUND_BEYOND)
                      && !list_has(&record->recommended, bound,
                                   BOUND_INSIDE)));
}

/* A limit that only the absolute maximum of the record supports is not an
 * operating limit. The capacity of a source is its low bound, and the record
 * has it as a maximum. */
static void resolve_statement(const CpRailDeclaration *d, CpRailStatement *s,
                              const CpPartRecord *record)
{
    bool capacity = (bool)(d->kind == CP_RAIL_DECL_SOURCE
                           && s->slot <= CP_RAIL_PEAK);
    bool range = (bool)(s->slot == CP_RAIL_SUPPLY
                        || s->slot == CP_RAIL_INPUT_MAX
                        || s->slot == CP_RAIL_UNPOWERED_MAX);
    CpDimension dimension = cp_rail_slot_dimension(s->slot);
    const StatedBound low = {dimension, capacity, s->low};
    const StatedBound high = {dimension, true, s->high};
    if (s->rating[0] != '\0') {
        resolve_named(s, record);
        return;
    }
    if ((capacity || range) && !s->scaled
        && ((s->has_low && only_absolute(record, &low))
            || (range && s->has_high && only_absolute(record, &high)))) {
        s->rating_state = CP_RAIL_RATING_ABSOLUTE;
    }
}

static bool has_absolute_voltage(const CpPartRecord *record)
{
    for (size_t i = 0U; i < record->absolute_maximum.count; ++i) {
        const CpPartRating *rating = &record->absolute_maximum.items[i];
        int64_t value = 0;
        if (bound_value(rating->has_max, &rating->max, CP_DIM_VOLTAGE,
                        &value)) {
            return true;
        }
    }
    return false;
}

static void digest_number(uint64_t *hash, int64_t value)
{
    unsigned char bytes[8];
    uint64_t left = (uint64_t)value;
    for (size_t i = 0U; i < sizeof bytes; ++i) {
        bytes[i] = (unsigned char)(left & 0xFFU);
        left >>= 8U;
    }
    cp_hash_fnv1a_update(hash, bytes, sizeof bytes);
}

/* The content of one number after the join. */
static void digest_statement(uint64_t *hash, const CpRailStatement *s)
{
    digest_number(hash, (int64_t)s->slot);
    digest_number(hash, (int64_t)s->cases);
    digest_number(hash, s->has_low ? 1 : 0);
    digest_number(hash, s->has_low ? s->low : 0);
    digest_number(hash, s->has_high ? 1 : 0);
    digest_number(hash, s->has_high ? s->high : 0);
    digest_number(hash, s->scaled ? 1 : 0);
    digest_number(hash, s->of_supply);
    digest_number(hash, (int64_t)s->rating_state);
    cp_part_digest_text(hash, s->conditions);
    cp_part_digest_text(hash, s->evidence);
}

static bool uses_part(const CpRailFacts *f, const CpRailDeclaration *d,
                      size_t part)
{
    for (size_t i = 0U; i < d->components.count; ++i) {
        int at = cp_rail_component(f, cp_rail_name(f, &d->components, i));
        if (at >= 0 && f->components[at].part == part) {
            return true;
        }
    }
    return false;
}

static bool number_overridden(const CpRailFacts *f, const char *component)
{
    size_t at = cp_schem_plan_component(&f->plan, component);
    if (at >= f->plan.component_count) {
        return false;
    }
    const CpPlanComponent *planned = &f->plan.components[at];
    for (size_t i = 0U; i < planned->override_count; ++i) {
        if (f->plan.overrides[planned->override_start + i].field
            == CP_FIELD_PART_NUMBER) {
            return true;
        }
    }
    return false;
}

/* The circuit states another part number, and the plan has no override. */
static bool number_differs(const CpRailFacts *f, size_t index,
                           const CpPartRecord *record)
{
    const CpCircuitComponent *c = &f->graph.components[index];
    if (number_overridden(f, c->source_component_id)) {
        return false;
    }
    for (size_t i = 0U; i < c->statement_count; ++i) {
        const CpCircuitStatement *s =
            &f->graph.statements[c->statement_start + i];
        if (s->field == CP_FIELD_PART_NUMBER
            && !cp_text_is(s->text, record->orderable_id)) {
            return true;
        }
    }
    return false;
}

/* The digest of a declaration covers the ratings that it names. */
static void apply_ratings(CpRailModel *m, CpRailDeclaration *d,
                          const CpPartRecord *record)
{
    for (size_t i = 0U; i < d->statements.count; ++i) {
        CpRailStatement *s = &m->statements[d->statements.start + i];
        resolve_statement(d, s, record);
        if (s->rating[0] != '\0') {
            digest_statement(&d->hash, s);
        }
    }
}

void cp_rail_apply_record(CpRailFacts *facts, const CpPartRecord *record,
                          bool incomplete, size_t part)
{
    CpRailModel *m = &facts->model;
    for (size_t i = 0U; i < facts->graph.component_count; ++i) {
        if (facts->components[i].part == part) {
            facts->components[i].record_incomplete = incomplete;
            facts->components[i].number_conflict =
                number_differs(facts, i, record);
        }
    }
    for (size_t i = 0U; i < m->count; ++i) {
        CpRailDeclaration *d = &m->items[i];
        if (!uses_part(facts, d, part)) {
            continue;
        }
        cp_part_digest_text(&d->hash, record->manufacturer);
        cp_part_digest_text(&d->hash, record->orderable_id);
        cp_part_digest_text(&d->hash, record->source_revision);
        cp_part_digest_text(&d->hash, record->source_sha256);
        d->absolute_voltage = (bool)(d->absolute_voltage
                                     || has_absolute_voltage(record));
        apply_ratings(m, d, record);
    }
}

/* Agreement of the pins */

#define TYPE(type) (1U << (unsigned)(type))
#define NOT_A_SIGNAL (TYPE(CP_PIN_POWER_IN) | TYPE(CP_PIN_NO_CONNECT) \
                      | TYPE(CP_PIN_FREE))
#define ONE_SIDED (TYPE(CP_PIN_OPEN_COLLECTOR) | TYPE(CP_PIN_OPEN_EMITTER))
#define ALWAYS_ON (TYPE(CP_PIN_OUTPUT) | TYPE(CP_PIN_POWER_OUT))

/* The types that contradict a role. A role must not hide that the pin can
 * drive a level, or that it always drives. Other types are not a conflict, but
 * the role is then an assumption of the result. */
static bool role_conflict(CpRailRole role, CpPinType type)
{
    static const unsigned conflicts[] = {0U,
        [CP_RAIL_INPUT] = NOT_A_SIGNAL | ALWAYS_ON | ONE_SIDED
            | TYPE(CP_PIN_TRI_STATE),
        [CP_RAIL_OUTPUT] = NOT_A_SIGNAL | ONE_SIDED | TYPE(CP_PIN_INPUT),
        [CP_RAIL_OPEN_DRAIN] = NOT_A_SIGNAL | ALWAYS_ON | TYPE(CP_PIN_INPUT)
            | TYPE(CP_PIN_TRI_STATE) | TYPE(CP_PIN_OPEN_EMITTER),
        [CP_RAIL_TRI_STATE] = NOT_A_SIGNAL | ALWAYS_ON | ONE_SIDED
            | TYPE(CP_PIN_INPUT),
        [CP_RAIL_BIDIRECTIONAL] = NOT_A_SIGNAL | ALWAYS_ON | ONE_SIDED
            | TYPE(CP_PIN_INPUT),
        [CP_RAIL_PULL_UP] = ~(TYPE(CP_PIN_TYPE_NONE) | TYPE(CP_PIN_PASSIVE)),
        [CP_RAIL_OPEN_DRAIN_IO] = NOT_A_SIGNAL | ALWAYS_ON | TYPE(CP_PIN_INPUT)
            | TYPE(CP_PIN_TRI_STATE) | TYPE(CP_PIN_OPEN_EMITTER)};
    return (bool)((size_t)role < sizeof conflicts / sizeof conflicts[0]
                  && (conflicts[role] & TYPE(type)) != 0U);
}

/* A pin that can drive and that takes a supply current needs a port too, so
 * that the driver stays visible. */
static bool use_conflict(const CpRailPin *pin)
{
    const unsigned drivers = ONE_SIDED | TYPE(CP_PIN_TRI_STATE)
        | TYPE(CP_PIN_BIDIRECTIONAL);
    unsigned type = TYPE(pin->type);
    if (pin->use == CP_RAIL_USE_NONE) {
        return false;
    }
    if (pin->use == CP_RAIL_USE_OUTPUT) {
        return (bool)((type & (NOT_A_SIGNAL | TYPE(CP_PIN_INPUT)
                               | TYPE(CP_PIN_OPEN_COLLECTOR))) != 0U);
    }
    return (bool)((type & ALWAYS_ON) != 0U
                  || (pin->port < 0 && (type & drivers) != 0U));
}

typedef struct {
    CpRailFacts *facts;
    CpRailDeclaration *d;
    bool port;
} Group;

/* Check the pins of one span in one component. All of them are one node. */
static void check_group(const Group *g, int component, const CpRailSpan *pins)
{
    CpRailFacts *f = g->facts;
    int net = CP_RAIL_NONE;
    for (size_t i = 0U; i < pins->count; ++i) {
        int at = cp_rail_pin(f, component, cp_rail_name(f, pins, i));
        CpRailPin *pin = &f->pins[at];
        int here = f->graph.pins[at].net_index;
        if (g->port ? role_conflict((CpRailRole)g->d->choice, pin->type)
                    : use_conflict(pin)) {
            g->d->pin_conflict = true;
        }
        if (here < 0) {
            g->d->open_pin = true;
        } else if (g->port) {
            continue;
        } else if (net < 0) {
            net = here;
            pin->first = true;
        } else if (net != here) {
            g->d->split = true;
        }
    }
}

static void check_agreement(CpRailFacts *f, CpRailDeclaration *d)
{
    const Group group = {f, d, (bool)(d->kind == CP_RAIL_DECL_PORT)};
    for (size_t i = 0U; i < d->components.count; ++i) {
        int at = cp_rail_component(f, cp_rail_name(f, &d->components, i));
        const CpRailComponent *c = &f->components[at];
        d->record_incomplete = (bool)(d->record_incomplete
                                      || c->record_incomplete);
        d->number_conflict = (bool)(d->number_conflict || c->number_conflict);
        if (c->fitted) {
            check_group(&group, at, &d->pins);
            check_group(&group, at, &d->inputs);
        }
    }
}

static void check_review(CpRailDeclaration *d)
{
    if (!cp_hash_format(d->digest, d->hash)) {
        d->digest[0] = '\0';
    }
    if (d->reviewer[0] == '\0' || d->date[0] == '\0'
        || d->stated_digest[0] == '\0') {
        d->review = CP_RAIL_REVIEW_MISSING;
    } else {
        d->review = d->digest[0] != '\0'
                && cp_text_is(d->stated_digest, d->digest)
            ? CP_RAIL_REVIEW_CURRENT : CP_RAIL_REVIEW_STALE;
    }
}

void cp_rail_bind_finish(CpRailFacts *facts)
{
    for (size_t i = 0U; i < facts->model.count; ++i) {
        check_agreement(facts, &facts->model.items[i]);
        check_review(&facts->model.items[i]);
    }
}
