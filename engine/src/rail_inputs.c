#include "rail_eval.h"
#include "text.h"

/* The inputs of a check. Each input has a stable identifier and a digest of
 * its content after the join. A result depends on the inputs that it reads, so
 * a later check can keep the result while their digests stay the same. */

static const uint64_t start_hash = 14695981039346656037ULL;

static void add_number(uint64_t *hash, int64_t value)
{
    unsigned char bytes[8];
    uint64_t left = (uint64_t)value;
    for (size_t i = 0U; i < sizeof bytes; ++i) {
        bytes[i] = (unsigned char)(left & 0xFFU);
        left >>= 8U;
    }
    cp_hash_fnv1a_update(hash, bytes, sizeof bytes);
}

/* The kind and the identifier of a declaration, or nothing. */
static void add_owner(uint64_t *hash, const CpRailFacts *f, int index)
{
    if (index < 0) {
        add_number(hash, CP_RAIL_NONE);
        return;
    }
    const CpRailDeclaration *d = &f->model.items[index];
    add_number(hash, (int64_t)d->kind);
    cp_part_digest_text(hash, d->id);
}

static void add_names(uint64_t *hash, const CpRailFacts *f,
                      const CpRailSpan *span)
{
    add_number(hash, (int64_t)span->count);
    for (size_t i = 0U; i < span->count; ++i) {
        cp_part_digest_text(hash, cp_rail_name(f, span, i));
    }
}

static void add_net(uint64_t *hash, const CpRailFacts *f, int net)
{
    cp_part_digest_text(hash, net < 0 ? "" : f->graph.nets[net].name);
    add_owner(hash, f, net < 0 ? CP_RAIL_NONE : f->nets[net].rail);
    add_owner(hash, f, net < 0 ? CP_RAIL_NONE : f->nets[net].ret);
}

/* The net and the role of each pin that a declaration names. */
static void add_pins(uint64_t *hash, const CpRailFacts *f, int component,
                     const CpRailSpan *span)
{
    for (size_t i = 0U; i < span->count; ++i) {
        int pin = cp_rail_pin(f, component, cp_rail_name(f, span, i));
        add_net(hash, f, pin < 0 ? CP_RAIL_NONE : f->graph.pins[pin].net_index);
    }
}

static void add_contacts(uint64_t *hash, const CpRailFacts *f,
                         const CpRailDeclaration *d)
{
    for (size_t i = 0U; i < d->contacts.count; ++i) {
        const CpRailContact *c = &f->model.contacts[d->contacts.start + i];
        cp_part_digest_text(hash, c->pin);
        cp_part_digest_text(hash, c->net);
        cp_part_digest_text(hash, c->mate_pin);
        add_number(hash, (int64_t)c->role);
        add_number(hash, (int64_t)c->mate_role);
        int pin = cp_rail_pin(f, cp_rail_component(f, d->id), c->pin);
        add_net(hash, f, pin < 0 ? CP_RAIL_NONE : f->graph.pins[pin].net_index);
        add_owner(hash, f, pin < 0 ? CP_RAIL_NONE : f->pins[pin].supply_owner);
        add_number(hash, pin < 0 ? 0 : (int64_t)f->pins[pin].use);
    }
}

/* The rails that use a return net. */
static void add_users(uint64_t *hash, const CpRailFacts *f,
                      const CpRailDeclaration *d)
{
    for (size_t i = 0U; d->kind == CP_RAIL_DECL_RETURN && i < f->model.count;
         ++i) {
        const CpRailDeclaration *rail = &f->model.items[i];
        int net = rail->kind == CP_RAIL_DECL_RAIL
            ? cp_circuit_find_net(&f->graph, rail->other) : CP_RAIL_NONE;
        if (net >= 0 && f->nets[net].ret >= 0
            && &f->model.items[f->nets[net].ret] == d) {
            cp_part_digest_text(hash, rail->id);
        }
    }
}

/* The structure of a declaration, without its numbers. Each number is an
 * input of its own. */
static uint64_t declaration_digest(const CpRailFacts *f,
                                   const CpRailDeclaration *d)
{
    uint64_t hash = start_hash;
    const char *const texts[] = {d->id, d->net, d->other, d->after, d->reason,
                                 d->evidence};
    const int64_t numbers[] = {(int64_t)d->kind, (int64_t)d->choice,
        (int64_t)d->review, d->record_incomplete ? 1 : 0,
        d->number_conflict ? 1 : 0, d->pin_conflict ? 1 : 0,
        d->open_pin ? 1 : 0, d->split ? 1 : 0, d->absolute_voltage ? 1 : 0};
    for (size_t i = 0U; i < sizeof texts / sizeof texts[0]; ++i) {
        cp_part_digest_text(&hash, texts[i]);
    }
    for (size_t i = 0U; i < sizeof numbers / sizeof numbers[0]; ++i) {
        add_number(&hash, numbers[i]);
    }
    add_names(&hash, f, &d->components);
    add_names(&hash, f, &d->pins);
    add_names(&hash, f, &d->inputs);
    add_names(&hash, f, &d->nets);
    add_names(&hash, f, &d->requirements);
    for (size_t i = 0U; i < d->components.count; ++i) {
        int at = cp_rail_component(f, cp_rail_name(f, &d->components, i));
        add_number(&hash, at >= 0 && f->components[at].fitted ? 1 : 0);
        add_pins(&hash, f, at, &d->pins);
        add_pins(&hash, f, at, &d->inputs);
        if (d->kind == CP_RAIL_DECL_PORT) {
            int pin = cp_rail_pin(f, at, d->other);
            add_net(&hash, f, pin < 0 ? CP_RAIL_NONE
                                      : f->graph.pins[pin].net_index);
        }
    }
    for (size_t i = 0U; i < d->statements.count; ++i) {
        const CpRailStatement *s = &f->model.statements[d->statements.start + i];
        add_number(&hash, (int64_t)s->slot);
        add_number(&hash, (int64_t)s->cases);
    }
    if (d->kind == CP_RAIL_DECL_RAIL) {
        add_net(&hash, f, cp_circuit_find_net(&f->graph, d->other));
    }
    add_contacts(&hash, f, d);
    add_users(&hash, f, d);
    return hash;
}

static uint64_t statement_digest(const CpRailStatement *s)
{
    uint64_t hash = start_hash;
    const int64_t numbers[] = {(int64_t)s->slot, (int64_t)s->cases,
        s->has_low ? 1 : 0, s->has_low ? s->low : 0, s->has_high ? 1 : 0,
        s->has_high ? s->high : 0, s->scaled ? 1 : 0, s->of_supply,
        (int64_t)s->rating_state};
    for (size_t i = 0U; i < sizeof numbers / sizeof numbers[0]; ++i) {
        add_number(&hash, numbers[i]);
    }
    cp_part_digest_text(&hash, s->conditions);
    cp_part_digest_text(&hash, s->evidence);
    return hash;
}

static uint64_t net_digest(const CpRailFacts *f, size_t index)
{
    const CpCircuitNet *net = &f->graph.nets[index];
    uint64_t hash = start_hash;
    add_net(&hash, f, (int)index);
    add_owner(&hash, f, f->nets[index].interface);
    add_owner(&hash, f, f->nets[index].exclusion);
    for (size_t i = 0U; i < (size_t)net->pin_count; ++i) {
        int at = cp_circuit_net_pin(&f->graph, index, i);
        if (at < 0) {
            continue;
        }
        const CpCircuitPin *pin = &f->graph.pins[at];
        const CpRailPin *role = &f->pins[at];
        cp_part_digest_text(&hash, f->graph.components[pin->component_index]
                                       .source_component_id);
        cp_part_digest_text(&hash, pin->number);
        add_number(&hash, f->components[pin->component_index].fitted ? 1 : 0);
        add_number(&hash, (int64_t)role->type);
        add_number(&hash, (int64_t)role->use);
        add_number(&hash, role->first ? 1 : 0);
        add_owner(&hash, f, role->supply_owner);
        add_owner(&hash, f, role->port);
        add_number(&hash, role->signal_contact ? 1 : 0);
    }
    return hash;
}

static void add_quantity(uint64_t *hash, bool stated, const CpQuantity *value)
{
    add_number(hash, stated ? 1 : 0);
    add_number(hash, stated ? value->value_micro : 0);
    add_number(hash, stated ? (int64_t)value->unit : 0);
}

static uint64_t requirement_digest(const CpRailFacts *f, size_t index)
{
    const CpRequirement *r = &f->requirements.requirements.requirements[index];
    uint64_t hash = start_hash;
    cp_part_digest_text(&hash, r->id);
    cp_part_digest_text(&hash, r->subject);
    add_number(&hash, (int64_t)r->measurement);
    add_quantity(&hash, r->limits.has_min, &r->limits.min);
    add_quantity(&hash, r->limits.has_max, &r->limits.max);
    for (size_t i = 0U; i < r->case_count; ++i) {
        const CpOperatingCase *c = &r->cases[i];
        add_number(&hash, (int64_t)c->point);
        for (size_t k = 0U; k < c->condition_count; ++k) {
            const CpCondition *condition = &c->conditions[k];
            cp_part_digest_text(&hash, condition->name);
            add_number(&hash, (int64_t)condition->kind);
            add_number(&hash, (int64_t)condition->load_mode);
            add_quantity(&hash, true, &condition->min);
            add_quantity(&hash, true, &condition->max);
        }
    }
    add_number(&hash, (int64_t)f->model.cases);
    add_owner(&hash, f, f->requirement_owner[index]);
    add_owner(&hash, f, f->requirement_exclusion[index]);
    return hash;
}

static uint64_t component_digest(const CpRailFacts *f, size_t index)
{
    const CpRailComponent *c = &f->components[index];
    uint64_t hash = start_hash;
    cp_part_digest_text(&hash, f->graph.components[index].source_component_id);
    cp_part_digest_text(&hash, c->part < f->plan.part_count
                                   ? f->plan.parts[c->part].id : "");
    add_number(&hash, c->fitted ? 1 : 0);
    add_number(&hash, c->record_incomplete ? 1 : 0);
    add_number(&hash, c->number_conflict ? 1 : 0);
    return hash;
}

/* Sets of the model */

unsigned cp_rail_stated_cases(const CpRailFacts *facts)
{
    const CpRequirementSet *set = &facts->requirements.requirements;
    unsigned cases = 0U;
    for (size_t i = 0U; i < facts->model.statement_count; ++i) {
        cases |= facts->model.statements[i].cases;
    }
    for (size_t i = 0U; i < set->requirement_count; ++i) {
        const CpRequirement *r = &set->requirements[i];
        for (size_t k = 0U; facts->requirement_exclusion[i] < 0
                            && k < r->case_count; ++k) {
            cases |= 1U << (unsigned)r->cases[k].point;
        }
    }
    return cases;
}

static uint64_t cases_digest(const CpRailFacts *f)
{
    uint64_t hash = start_hash;
    add_number(&hash, (int64_t)f->model.cases);
    add_number(&hash, (int64_t)cp_rail_stated_cases(f));
    return hash;
}

/* The rails, the pairs of the sequences and the exclusions of a check. */
static uint64_t sequences_digest(const CpRailFacts *f)
{
    uint64_t hash = start_hash;
    for (size_t i = 0U; i < f->model.count; ++i) {
        const CpRailDeclaration *d = &f->model.items[i];
        if (d->kind == CP_RAIL_DECL_RAIL || d->kind == CP_RAIL_DECL_SEQUENCE
            || (d->kind == CP_RAIL_DECL_EXCLUSION && d->after[0] != '\0')) {
            add_owner(&hash, f, (int)i);
            cp_part_digest_text(&hash, d->net);
            cp_part_digest_text(&hash,
                d->kind == CP_RAIL_DECL_SEQUENCE ? d->other : "");
        }
    }
    return hash;
}

/* Identifiers */

static void add_input(CpRailCheck *check, const char *kind, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                      uint64_t digest)
{
    CpRailInput *input = &check->inputs[check->input_count];
    CpText text;
    cp_text_init(&text, input->id, sizeof input->id);
    cp_text_add(&text, kind);
    cp_text_char(&text, ':');
    cp_text_add(&text, name);
    input->digest = digest;
    check->input_count++;
}

/* A number has the identifier of its declaration, the name of the number and
 * its position among the numbers with that name. */
static void add_statements(const CpRailFacts *f, const CpRailDeclaration *d,
                           CpRailCheck *check)
{
    size_t ordinals[CP_RAIL_SLOT_COUNT] = {0};
    for (size_t i = 0U; i < d->statements.count; ++i) {
        const CpRailStatement *s = &f->model.statements[d->statements.start + i];
        CpRailInput *input = &check->inputs[check->input_count];
        CpText text;
        add_input(check, cp_rail_kind_name(d->kind), d->id,
                  statement_digest(s));
        cp_text_init(&text, input->id, sizeof input->id);
        cp_text_add(&text, cp_rail_kind_name(d->kind));
        cp_text_char(&text, ':');
        cp_text_add(&text, d->id);
        cp_text_char(&text, '/');
        cp_text_add(&text, cp_rail_slot_name(s->slot));
        cp_text_char(&text, '[');
        cp_text_uint(&text, (unsigned long long)ordinals[s->slot]);
        cp_text_char(&text, ']');
        ordinals[s->slot]++;
    }
}

void cp_rail_inputs_build(const CpRailFacts *facts, CpRailCheck *check)
{
    const CpRailModel *m = &facts->model;
    check->input_count = 0U;
    check->input_start[CP_RAIL_INPUT_DECLARATION] = 0U;
    for (size_t i = 0U; i < m->count; ++i) {
        add_input(check, cp_rail_kind_name(m->items[i].kind), m->items[i].id,
                  declaration_digest(facts, &m->items[i]));
    }
    check->input_start[CP_RAIL_INPUT_STATEMENT] = check->input_count;
    for (size_t i = 0U; i < m->count; ++i) {
        add_statements(facts, &m->items[i], check);
    }
    check->input_start[CP_RAIL_INPUT_NET] = check->input_count;
    for (size_t i = 0U; i < facts->graph.net_count; ++i) {
        add_input(check, "net", facts->graph.nets[i].name,
                  net_digest(facts, i));
    }
    check->input_start[CP_RAIL_INPUT_REQUIREMENT] = check->input_count;
    for (size_t i = 0U;
         i < facts->requirements.requirements.requirement_count; ++i) {
        add_input(check, "requirement",
                  facts->requirements.requirements.requirements[i].id,
                  requirement_digest(facts, i));
    }
    check->input_start[CP_RAIL_INPUT_COMPONENT] = check->input_count;
    for (size_t i = 0U; i < facts->graph.component_count; ++i) {
        add_input(check, "component",
                  facts->graph.components[i].source_component_id,
                  component_digest(facts, i));
    }
    /* The order is that of CpRailModelInput. */
    check->input_start[CP_RAIL_INPUT_MODEL] = check->input_count;
    add_input(check, "model", "cases", cases_digest(facts));
    add_input(check, "model", "sequences", sequences_digest(facts));
}
