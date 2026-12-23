#include "stress.h"
#include "requirements_internal.h"
#include "schem_values.h"
#include "text.h"

/* Join the stress model to the circuit, the rail model and the part records. A
 * name that a source does not have is an error of the input. */

typedef struct {
    const CpRailFacts *rails;
    CpStressFacts *facts;
    CpRailError *error;
} Join;

static bool refuse(const Join *j, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                   const CpStressDeclaration *d, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *message)
{
    char path[CP_RAIL_ID_CAP] = {0};
    CpText text;
    cp_text_init(&text, path, sizeof path);
    cp_text_add(&text, cp_stress_kind_name(d->kind));
    cp_text_char(&text, ':');
    cp_text_add(&text, d->id);
    cp_text_add(&text, ": ");
    cp_text_add(&text, name);
    return cp_rail_refuse(j->error, reason, path, message);
}

static const char *name_at(const Join *j, const CpRailSpan *span, size_t index)
{
    return cp_stress_name(&j->facts->model, span, index);
}

static bool bind_pin(const Join *j, size_t index, int component, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *number)
{
    const CpStressDeclaration *d = &j->facts->model.items[index];
    int pin = cp_rail_pin(j->rails, component, number);
    if (pin < 0) {
        return refuse(j, "unknown_pin", d, number,
                      "A component of this declaration does not have this pin.");
    }
    if (d->kind != CP_STRESS_DECL_WITHSTAND) {
        return true;
    }
    if (j->facts->withstand_of[pin] >= 0) {
        return refuse(j, "duplicate_pin", d, number,
            "Another declaration already states what this pin survives.");
    }
    j->facts->withstand_of[pin] = (int)index;
    return true;
}

static bool bind_component(const Join *j, size_t index, const char *name)
{
    const CpStressDeclaration *d = &j->facts->model.items[index];
    int component = cp_rail_component(j->rails, name);
    if (component < 0) {
        return refuse(j, "unknown_component", d, name,
                      "The circuit does not have this component.");
    }
    if (d->kind == CP_STRESS_DECL_PART) {
        if (j->facts->part_of[component] >= 0) {
            return refuse(j, "duplicate_component", d, name,
                "Another declaration already states the stress of this component.");
        }
        j->facts->part_of[component] = (int)index;
    }
    for (size_t i = 0U; i < d->pins.count; ++i) {
        if (!bind_pin(j, index, component, name_at(j, &d->pins, i))) {
            return false;
        }
    }
    const CpStressQuantity *voltage = &d->quantities[CP_STRESS_VOLTAGE];
    return voltage->method != CP_STRESS_FROM_PINS
        || (bind_pin(j, index, component, voltage->pins[0])
            && bind_pin(j, index, component, voltage->pins[1]));
}

/* The policy has the same quantity, and the source is in the rail model. */
static bool bind_quantity(const Join *j, const CpStressDeclaration *d,
                          unsigned quantity)
{
    const CpStressQuantity *q = &d->quantities[quantity];
    if (q->policy[0] != '\0') {
        int policy = cp_stress_find(&j->facts->model, CP_STRESS_DECL_POLICY,
                                    q->policy);
        if (policy < 0) {
            return refuse(j, "unknown_policy", d, q->policy,
                          "The model does not have this policy.");
        }
        if (j->facts->model.items[policy].choice != quantity + 1U) {
            return refuse(j, "wrong_policy", d, q->policy,
                          "This policy is for another quantity.");
        }
    }
    if (q->method == CP_STRESS_FROM_SOURCE
        && cp_rail_find(&j->rails->model, CP_RAIL_DECL_SOURCE, q->source) < 0) {
        return refuse(j, "unknown_source", d, q->source,
                      "The rail model does not have this source.");
    }
    return true;
}

/* A reversed input needs a source outside the circuit. */
static bool bind_reverse(const Join *j, const CpStressDeclaration *d)
{
    int component = cp_rail_component(j->rails,
                                      name_at(j, &d->components, 0U));
    for (size_t i = 0U; i < d->pins.count; ++i) {
        int pin = cp_rail_pin(j->rails, component, name_at(j, &d->pins, i));
        int owner = j->rails->pins[pin].supply_owner;
        if (owner < 0 || j->rails->pins[pin].use != CP_RAIL_USE_OUTPUT
            || j->rails->model.items[owner].choice
                != (unsigned)CP_RAIL_EXTERNAL) {
            return refuse(j, "wrong_pin", d, name_at(j, &d->pins, i),
                "A reversed input needs a pin of an external source of the rail model.");
        }
    }
    return true;
}

/* Only a net that the rail model excludes can need such an exclusion. On
 * another net, the check follows the faults. */
static bool bind_excluded_net(const Join *j, const CpStressDeclaration *d)
{
    int net = cp_circuit_find_net(&j->rails->graph, d->id);
    return net >= 0 && j->rails->nets[net].exclusion >= 0
        ? true : refuse(j, "unknown_net", d, d->id,
                        "The rail model does not exclude this net.");
}

/* The check examines a pin with a port or with another type, so a reason must
 * not replace this. */
static bool bind_excluded_pin(const Join *j, const CpStressDeclaration *d)
{
    const char *name = name_at(j, &d->pins, 0U);
    int pin = cp_rail_pin(j->rails, cp_rail_component(j->rails,
        name_at(j, &d->components, 0U)), name);
    return j->rails->pins[pin].type == CP_PIN_PASSIVE
            && j->rails->pins[pin].port < 0
        ? true : refuse(j, "wrong_pin", d, name,
                        "Only a passive pin without a port can have such an exclusion.");
}

static bool bind_declaration(const Join *j, size_t index)
{
    const CpStressDeclaration *d = &j->facts->model.items[index];
    if (d->kind == CP_STRESS_DECL_EXCLUSION
        && d->choice == (unsigned)CP_STRESS_EXCLUDED_NET) {
        return bind_excluded_net(j, d);
    }
    for (size_t i = 0U; i < d->components.count; ++i) {
        if (!bind_component(j, index, name_at(j, &d->components, i))) {
            return false;
        }
    }
    if (d->kind == CP_STRESS_DECL_EXCLUSION
        && d->choice == (unsigned)CP_STRESS_EXCLUDED_PIN) {
        return bind_excluded_pin(j, d);
    }
    for (unsigned i = 0U; i < (unsigned)CP_STRESS_QUANTITY_COUNT; ++i) {
        if (!bind_quantity(j, d, i)) {
            return false;
        }
    }
    return d->kind != CP_STRESS_DECL_FAULT
        || d->choice != (unsigned)CP_STRESS_REVERSE || bind_reverse(j, d);
}

bool cp_stress_bind(const CpRailFacts *rails, CpStressFacts *facts,
                    CpRailError *error)
{
    const Join join = {rails, facts, error};
    for (size_t i = 0U; i < (size_t)CP_CIRCUIT_MAX_COMPONENTS; ++i) {
        facts->part_of[i] = CP_STRESS_NONE;
        facts->resistance_conflict[i] = false;
    }
    for (size_t i = 0U; i < (size_t)CP_CIRCUIT_MAX_PINS; ++i) {
        facts->withstand_of[i] = CP_STRESS_NONE;
    }
    for (size_t i = 0U; i < facts->model.count; ++i) {
        if (!bind_declaration(&join, i)) {
            return false;
        }
    }
    return true;
}

/* Part records */

static bool rating_bound(bool stated, const CpQuantity *quantity,
                         CpDimension wanted, int64_t *out)
{
    CpDimension found = CP_DIM_NONE;
    return (bool)(stated && cp_unit_dimension(quantity->unit, &found)
                  && found == wanted && cp_quantity_canonical(quantity, out));
}

/* Take one bound of a rating. A bound that the model or another record already
 * states must be equal. */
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

static void take_rating(CpStressNumber *n, const CpPartRating *rating)
{
    CpDimension wanted = cp_stress_slot_dimension(n->slot);
    int64_t low = 0;
    int64_t high = 0;
    bool has_low = rating_bound(rating->has_min, &rating->min, wanted, &low);
    bool has_high = rating_bound(rating->has_max, &rating->max, wanted, &high);
    bool first = (bool)(n->rating_state == CP_RAIL_RATING_NONE && !n->has_low
                        && !n->has_high);
    bool agrees = (bool)((has_low || has_high)
        && take_bound(has_low, low, first, &n->has_low, &n->low)
        && take_bound(has_high, high, first, &n->has_high, &n->high));
    n->rating_state = agrees ? CP_RAIL_RATING_OK : CP_RAIL_RATING_CONFLICT;
    n->absolute = (bool)(n->absolute || n->list == CP_STRESS_LIST_ABSOLUTE);
    if (agrees && n->evidence[0] == '\0') {
        (void)cp_copy(n->evidence, sizeof n->evidence, rating->evidence);
    }
    if (agrees && n->conditions[0] == '\0') {
        (void)cp_copy(n->conditions, sizeof n->conditions, rating->conditions);
    }
}

static bool list_has(const CpPartRatings *ratings, const CpStressNumber *n)
{
    CpDimension wanted = cp_stress_slot_dimension(n->slot);
    for (size_t i = 0U; i < ratings->count; ++i) {
        const CpPartRating *rating = &ratings->items[i];
        int64_t value = 0;
        if (n->has_high && rating_bound(rating->has_max, &rating->max, wanted,
                                        &value) && value == n->high) {
            return true;
        }
    }
    return false;
}

/* Find the rating that the number names. Without a name, a limit that is equal
 * to an absolute maximum counts as an absolute maximum. */
static void resolve(CpStressNumber *n, const CpPartRecord *record)
{
    bool limit = (bool)(n->slot >= CP_STRESS_SLOT_LIMIT
                        && n->slot < CP_STRESS_SLOT_CURVE);
    if (n->list == CP_STRESS_LIST_NONE) {
        n->absolute = (bool)(n->absolute
            || (limit && list_has(&record->absolute_maximum, n)
                && !list_has(&record->recommended, n)));
        return;
    }
    if (n->rating_state != CP_RAIL_RATING_NONE
        && n->rating_state != CP_RAIL_RATING_OK) {
        return;
    }
    const CpPartRatings *ratings = n->list == CP_STRESS_LIST_ABSOLUTE
        ? &record->absolute_maximum : &record->recommended;
    for (size_t i = 0U; i < ratings->count; ++i) {
        if (cp_text_is(ratings->items[i].parameter, n->rating)
            && cp_text_is(ratings->items[i].conditions,
                          n->rating_conditions)) {
            take_rating(n, &ratings->items[i]);
            return;
        }
    }
    n->rating_state = CP_RAIL_RATING_MISSING;
}

static void digest_value(uint64_t *hash, int64_t value)
{
    unsigned char bytes[8];
    uint64_t left = (uint64_t)value;
    for (size_t i = 0U; i < sizeof bytes; ++i) {
        bytes[i] = (unsigned char)(left & 0xFFU);
        left >>= 8U;
    }
    cp_hash_fnv1a_update(hash, bytes, sizeof bytes);
}

static void digest_number(uint64_t *hash, const CpStressNumber *n)
{
    digest_value(hash, (int64_t)n->rating_state);
    digest_value(hash, n->has_low ? 1 : 0);
    digest_value(hash, n->has_low ? n->low : 0);
    digest_value(hash, n->has_high ? 1 : 0);
    digest_value(hash, n->has_high ? n->high : 0);
    cp_part_digest_text(hash, n->conditions);
    cp_part_digest_text(hash, n->evidence);
}

static bool uses_part(const Join *j, const CpStressDeclaration *d, size_t part)
{
    for (size_t i = 0U; i < d->components.count; ++i) {
        int at = cp_rail_component(j->rails, name_at(j, &d->components, i));
        if (at >= 0 && j->rails->components[at].part == part) {
            return true;
        }
    }
    return false;
}

static void read_ratings(CpStressModel *m, CpStressDeclaration *d,
                         const CpPartRecord *record)
{
    for (size_t i = 0U; i < d->numbers.count; ++i) {
        CpStressNumber *n = &m->numbers[d->numbers.start + i];
        resolve(n, record);
        if (n->list != CP_STRESS_LIST_NONE) {
            digest_number(&d->hash, n);
        }
    }
}

/* The digest of a declaration covers the document of each part that it uses
 * and each rating that it names. */
void cp_stress_apply_record(const CpRailFacts *rails, CpStressFacts *facts,
                            const CpPartRecord *record, size_t part)
{
    const Join join = {rails, facts, NULL};
    CpStressModel *m = &facts->model;
    for (size_t i = 0U; i < m->count; ++i) {
        CpStressDeclaration *d = &m->items[i];
        if (!uses_part(&join, d, part)) {
            continue;
        }
        cp_part_digest_text(&d->hash, record->manufacturer);
        cp_part_digest_text(&d->hash, record->orderable_id);
        cp_part_digest_text(&d->hash, record->source_revision);
        cp_part_digest_text(&d->hash, record->source_sha256);
        read_ratings(m, d, record);
    }
}

/* Agreement with the circuit */

/* The value of the plan applies in place of an overridden statement. */
static bool overridden(const CpRailFacts *f, const CpPlanComponent *planned, // NOLINT(bugprone-easily-swappable-parameters)
                       CpCircuitField field)
{
    for (size_t i = 0U; planned != NULL && i < planned->override_count; ++i) {
        if (f->plan.overrides[planned->override_start + i].field == field) {
            return true;
        }
    }
    return false;
}

/* False for another number or another unit, such as a farad. */
static bool same_amount(const CpAmount *found, const CpAmount *stated)
{
    return (bool)((found->unit == CP_AMOUNT_ANY || found->unit == CP_AMOUNT_OHM)
                  && cp_amount_same(found, stated));
}

/* Read the amount at the start of a text. The text after it, for example a
 * tolerance or a rating, is not compared. The document says so. */
static bool read_amount(const char *text, CpAmount *found)
{
    size_t rest = 0U;
    return cp_amount_from_text(text, found, &rest);
}

static bool has_digit(const char *text)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (text[i] >= '0' && text[i] <= '9') {
            return true;
        }
    }
    return false;
}

/* True when a statement of the circuit is another resistance, or a number that
 * the check cannot read. A display value without a number says nothing. */
static bool statement_differs(const CpCircuitStatement *s,
                              const CpAmount *stated)
{
    CpAmount found;
    if (s->field == CP_FIELD_RESISTANCE) {
        return (bool)(!cp_amount_from_number(s->text, CP_AMOUNT_OHM, &found)
                      || !same_amount(&found, stated));
    }
    if (s->field != CP_FIELD_DISPLAY_RESISTANCE
        && (s->field != CP_FIELD_DISPLAY_VALUE || !has_digit(s->text))) {
        return false;
    }
    return (bool)(!read_amount(s->text, &found)
                  || !same_amount(&found, stated));
}

/* The circuit or the plan states another resistance than the stress model. */
static bool resistance_differs(const CpRailFacts *f, size_t component, // NOLINT(bugprone-easily-swappable-parameters)
                               int64_t value)
{
    const CpCircuitComponent *c = &f->graph.components[component];
    size_t at = cp_schem_plan_component(&f->plan, c->source_component_id);
    const CpPlanComponent *planned = at < f->plan.component_count
        ? &f->plan.components[at] : NULL;
    char text[CP_RAIL_VALUE_CAP] = {0};
    CpAmount stated;
    CpAmount found;
    if (!cp_stress_format(value, CP_DIM_RESISTANCE, text)
        || !read_amount(text, &stated)) {
        return true;
    }
    if (planned != NULL && planned->value[0] != '\0'
        && (!read_amount(planned->value, &found)
            || !same_amount(&found, &stated))) {
        return true;
    }
    for (size_t i = 0U; i < c->statement_count; ++i) {
        const CpCircuitStatement *s =
            &f->graph.statements[c->statement_start + i];
        if (!overridden(f, planned, s->field)
            && statement_differs(s, &stated)) {
            return true;
        }
    }
    return false;
}

/* The connections that the fault rules follow */

/* Find the two nets of a component with two pins. */
static bool two_ends(const CpCircuitGraph *g, size_t component, int nets[2])
{
    size_t found = 0U;
    for (size_t i = 0U; i < g->pin_count; ++i) {
        if ((size_t)g->pins[i].component_index == component) {
            nets[found < 2U ? found : 1U] = g->pins[i].net_index;
            found++;
        }
    }
    return (bool)(found == 2U && nets[0] >= 0 && nets[1] >= 0
                  && nets[0] != nets[1]);
}

static void bind_ends(const CpRailFacts *f, CpStressFacts *facts)
{
    for (size_t i = 0U; i < (size_t)CP_CIRCUIT_MAX_COMPONENTS; ++i) {
        facts->ends[i][0] = CP_STRESS_NONE;
        facts->ends[i][1] = CP_STRESS_NONE;
        facts->coupled[i] = true;
    }
    for (size_t i = 0U; i < f->graph.component_count; ++i) {
        int nets[2] = {CP_STRESS_NONE, CP_STRESS_NONE};
        if (two_ends(&f->graph, i, nets)) {
            facts->ends[i][0] = nets[0];
            facts->ends[i][1] = nets[1];
            facts->coupled[i] = (bool)(f->nets[nets[0]].ret < 0
                                       && f->nets[nets[1]].ret < 0);
        }
    }
}

/* A source and a pull-up have their own rules. */
static void bind_roles(const CpRailFacts *f, CpStressFacts *facts)
{
    for (size_t i = 0U; i < f->model.count; ++i) {
        const CpRailDeclaration *d = &f->model.items[i];
        int component = d->kind == CP_RAIL_DECL_SOURCE
            ? cp_rail_component(f, cp_rail_name(f, &d->components, 0U))
            : CP_STRESS_NONE;
        if (component >= 0) {
            facts->coupled[component] = false;
        }
    }
    for (size_t i = 0U; i < (size_t)CP_CIRCUIT_MAX_PINS; ++i) {
        facts->supply_net[i] = CP_STRESS_NONE;
    }
    for (size_t i = 0U; i < f->graph.pin_count; ++i) {
        const CpRailDeclaration *port = f->pins[i].port < 0
            ? NULL : &f->model.items[f->pins[i].port];
        if (port == NULL) {
            continue;
        }
        size_t component = (size_t)f->graph.pins[i].component_index;
        if (port->choice == (unsigned)CP_RAIL_PULL_UP) {
            facts->coupled[component] = false;
        }
        int supply = port->other[0] == '\0'
            ? CP_STRESS_NONE : cp_rail_pin(f, (int)component, port->other);
        facts->supply_net[i] = supply < 0 ? CP_STRESS_NONE
                                          : f->graph.pins[supply].net_index;
    }
}

/* The net of an exclusion for a net or a pin, or CP_STRESS_NONE. */
static int excluded_net(const Join *j, const CpStressDeclaration *d)
{
    if (d->kind != CP_STRESS_DECL_EXCLUSION) {
        return CP_STRESS_NONE;
    }
    if (d->choice == (unsigned)CP_STRESS_EXCLUDED_NET) {
        return cp_circuit_find_net(&j->rails->graph, d->id);
    }
    if (d->choice != (unsigned)CP_STRESS_EXCLUDED_PIN) {
        return CP_STRESS_NONE;
    }
    int pin = cp_rail_pin(j->rails, cp_rail_component(j->rails,
        name_at(j, &d->components, 0U)), name_at(j, &d->pins, 0U));
    return pin < 0 ? CP_STRESS_NONE : j->rails->graph.pins[pin].net_index;
}

/* The reviewer examined each fitted pin on the net, so the digest covers them.
 * The sum does not depend on the order of the pins in the circuit file. */
static void digest_net(const Join *j, CpStressDeclaration *d)
{
    const CpCircuitGraph *g = &j->rails->graph;
    int net = excluded_net(j, d);
    uint64_t sum = 0U;
    if (net < 0) {
        return;
    }
    for (size_t i = 0U; i < (size_t)g->nets[net].pin_count; ++i) {
        int pin = cp_circuit_net_pin(g, (size_t)net, i);
        uint64_t hash = 14695981039346656037ULL;
        if (pin < 0
            || !j->rails->components[g->pins[pin].component_index].fitted) {
            continue;
        }
        cp_part_digest_text(&hash, g->components[
            g->pins[pin].component_index].source_component_id);
        cp_part_digest_text(&hash, g->pins[pin].number);
        sum += hash;
    }
    digest_value(&d->hash, (int64_t)(sum >> 1U));
}

static void check_review(CpStressDeclaration *d)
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

static void finish_components(const Join *j, CpStressDeclaration *d)
{
    for (size_t i = 0U; i < d->components.count; ++i) {
        int at = cp_rail_component(j->rails, name_at(j, &d->components, i));
        if (at < 0) {
            continue;
        }
        const CpRailComponent *c = &j->rails->components[at];
        d->record_incomplete = (bool)(d->record_incomplete
                                      || c->record_incomplete);
        d->number_conflict = (bool)(d->number_conflict || c->number_conflict);
        if (d->resistor.stated) {
            j->facts->resistance_conflict[at] =
                resistance_differs(j->rails, (size_t)at, d->resistor.value);
        }
    }
}

void cp_stress_bind_finish(const CpRailFacts *rails, CpStressFacts *facts)
{
    const Join join = {rails, facts, NULL};
    bind_ends(rails, facts);
    bind_roles(rails, facts);
    for (size_t i = 0U; i < facts->model.count; ++i) {
        CpStressDeclaration *d = &facts->model.items[i];
        finish_components(&join, d);
        digest_net(&join, d);
        check_review(d);
    }
}
