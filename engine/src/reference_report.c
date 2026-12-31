#include "reference_report.h"
#include "json_write.h"
#include "text.h"

/* The shared writer keeps the output error until cp_json_write_finish. */

static const char *const NOT_CHECKED[] = {
    "identity_and_competence_of_the_reviewer",
    "content_of_the_cited_sources",
    "part_records_against_the_kicad_libraries",
    "part_values_against_the_part_records",
    "ratings_of_the_parts",
    "effects_between_instances_on_shared_nets",
    "placement_and_verification_items",
    "simulation"};

static void write_number(CpJsonWriter *w, const char *key,
                         const CpRefNumber *number, const CpRefUnit *unit,
                         bool up)
{
    char text[CP_REF_NUMBER_CAP];
    if (!cp_ref_number_format(number, unit, up, text)) {
        cp_json_write_null(w, key);
        return;
    }
    size_t length = 0U;
    while (text[length] != '\0') {
        length++;
    }
    cp_json_write_checked(w, key, text, length);
}

/* Lower bounds are rounded down and upper bounds up. */
static void write_range(CpJsonWriter *w, const CpRefValue *value,
                        const CpRefUnit *unit)
{
    if (value->known && unit != NULL) {
        write_number(w, "min", &value->range.lo, unit, false);
        write_number(w, "max", &value->range.hi, unit, true);
    } else {
        cp_json_write_null(w, "min");
        cp_json_write_null(w, "max");
    }
    cp_json_write_optional(w, "unit", unit == NULL ? "" : unit->name);
}

static void write_state(CpJsonWriter *w, const CpRefValue *value)
{
    cp_json_write_text(w, "state", cp_ref_state_name(value->state));
    cp_json_write_optional(w, "reason",
                           value->reason == NULL ? "" : value->reason);
}

static void write_bound(CpJsonWriter *w, const char *key, bool stated,
                        int64_t micro)
{
    if (stated) {
        cp_json_write_micro(w, key, micro);
    } else {
        cp_json_write_null(w, key);
    }
}

/* The bounds and the evidence of the reference circuit. They stay apart from
 * the values of the instance. */
static void write_reference(CpJsonWriter *w, const CpRefPattern *p,
                            const CpRefElement *element)
{
    if (element->source < 0) {
        cp_json_write_optional(w, "reference", "");
        return;
    }
    cp_json_write_object(w, "reference");
    if (element->unit != NULL && (element->has_min || element->has_max)) {
        write_bound(w, "min", element->has_min, element->bounds[0]);
        write_bound(w, "max", element->has_max, element->bounds[1]);
        cp_json_write_text(w, "unit", element->unit->name);
    }
    cp_json_write_text(w, "source", p->sources[element->source].id);
    cp_json_write_text(w, "place", element->place);
    cp_json_write_end(w);
}

static void write_place(CpJsonWriter *w, const char *list, size_t instance,
                        size_t position) // NOLINT(bugprone-easily-swappable-parameters)
{
    char text[CP_REF_PATH_CAP];
    CpText path;
    cp_text_init(&path, text, sizeof text);
    cp_text_add(&path, "instances[");
    cp_text_uint(&path, (unsigned long long)instance);
    cp_text_add(&path, "].");
    cp_text_add(&path, list);
    cp_text_char(&path, '[');
    cp_text_uint(&path, (unsigned long long)position);
    cp_text_char(&path, ']');
    cp_json_write_text(w, "place", text);
}

typedef struct {
    CpJsonWriter *w;
    const CpRefWork *work;
    const CpRefPattern *p;
    const CpRefInstance *instance;
    const CpRefResult *result;
    size_t index;
} View;

static void write_input(const View *v, size_t element)
{
    const CpRefInput *input = cp_ref_input_of(v->instance, (int)element);
    if (input == NULL) {
        cp_json_write_null(v->w, "input");
        return;
    }
    cp_json_write_object(v->w, "input");
    write_place(v->w, "parameters", v->index, input->position);
    cp_json_write_micro(v->w, "min", input->bounds[0]);
    cp_json_write_micro(v->w, "max", input->bounds[1]);
    cp_json_write_text(v->w, "unit", input->unit->name);
    cp_json_write_optional(v->w, "requirement", input->requirement < 0 ? ""
        : v->work->requirements.document.requirements
              .requirements[input->requirement].id);
    cp_json_write_optional(v->w, "condition", input->condition);
    cp_json_write_optional(v->w, "source", input->source);
    cp_json_write_end(v->w);
}

static void write_part(const View *v, size_t element)
{
    const CpRefElement *part = &v->p->elements[element];
    const CpRefPartUse *use = cp_ref_use_of(v->instance, (int)element);
    const CpRefPartResult *facts = &v->result->parts[element];
    cp_json_write_bool(v->w, "mandatory", part->mandatory);
    cp_json_write_bool(v->w, "fitted", (bool)(use != NULL && use->fitted));
    if (use == NULL) {
        return;
    }
    cp_json_write_optional(v->w, "not_fitted_reason", use->reason);
    cp_json_write_optional(v->w, "manufacturer", facts->manufacturer);
    cp_json_write_optional(v->w, "orderable_id", facts->orderable_id);
    cp_json_write_object(v->w, "input");
    write_place(v->w, "parts", v->index, use->position);
    cp_json_write_optional(v->w, "record", use->record);
    cp_json_write_optional(v->w, "record_hash", facts->hash);
    if (use->has_value) {
        cp_json_write_micro(v->w, "value", use->value);
        cp_json_write_text(v->w, "unit", use->unit->name);
        cp_json_write_micro(v->w, "tolerance_percent", use->tolerance);
    }
    cp_json_write_end(v->w);
}

static void write_names(const View *v, const char *key,
                        const CpRefElement *element)
{
    cp_json_write_array(v->w, key);
    for (size_t i = 0U; i < v->p->element_count; ++i) {
        if (cp_ref_set_has(&element->needs, i)) {
            cp_json_write_text(v->w, NULL, v->p->elements[i].id);
        }
    }
    cp_json_write_end(v->w);
}

static void write_details(const View *v, size_t index)
{
    const CpRefElement *element = &v->p->elements[index];
    char net[CP_REF_NAME_CAP * 2];
    switch (element->kind) {
    case CP_REF_PORT:
    case CP_REF_NET:
        cp_json_write_optional(v->w, "net",
            cp_ref_net_name(v->p, v->instance, (int)index, net, sizeof net)
                ? net : "");
        break;
    case CP_REF_PART:
        write_part(v, index);
        break;
    case CP_REF_PARAMETER:
        write_input(v, index);
        break;
    case CP_REF_CALCULATION:
        cp_json_write_text(v->w, "op", cp_ref_op_name(element->op));
        cp_json_write_text(v->w, "a", v->p->elements[element->a].id);
        cp_json_write_text(v->w, "b", v->p->elements[element->b].id);
        break;
    case CP_REF_LIMIT:
        cp_json_write_text(v->w, "value", v->p->elements[element->a].id);
        break;
    case CP_REF_PLACEMENT:
        write_names(v, "parts", element);
        break;
    case CP_REF_CHECK:
        cp_json_write_text(v->w, "method", element->method);
        cp_json_write_text(v->w, "required_at", element->stage);
        write_names(v, "covers", element);
        break;
    case CP_REF_CONSTANT:
    case CP_REF_KIND_COUNT:
    default:
        break;
    }
}

static void write_elements(const View *v, CpRefKind kind, const char *key)
{
    cp_json_write_array(v->w, key);
    for (size_t i = 0U; i < v->p->element_count; ++i) {
        const CpRefElement *element = &v->p->elements[i];
        const CpRefValue *value = &v->result->values[i];
        if (element->kind != kind) {
            continue;
        }
        cp_json_write_object(v->w, NULL);
        cp_json_write_text(v->w, "id", element->id);
        write_state(v->w, value);
        cp_json_write_text(v->w, "meaning", element->meaning);
        if (kind == CP_REF_LIMIT) {
            write_range(v->w, &v->result->values[element->a], element->unit);
        } else if (element->unit != NULL) {
            write_range(v->w, value, element->unit);
        }
        write_details(v, i);
        write_reference(v->w, v->p, element);
        cp_json_write_end(v->w);
    }
    cp_json_write_end(v->w);
}

/* The exact physical pin map of the instance. */
static void write_pins(const View *v)
{
    char net[CP_REF_NAME_CAP * 2];
    cp_json_write_array(v->w, "pins");
    for (size_t e = 0U; e < v->p->element_count; ++e) {
        const CpRefElement *part = &v->p->elements[e];
        const CpRefPartUse *use = cp_ref_use_of(v->instance, (int)e);
        for (size_t i = 0U; use != NULL && use->fitted && i < part->count;
             ++i) {
            const CpRefPin *pin = &v->p->pins[part->first + i];
            const CpRefPinResult *found = &v->result->pins[part->first + i];
            cp_json_write_object(v->w, NULL);
            cp_json_write_text(v->w, "part", part->id);
            cp_json_write_text(v->w, "number", pin->number);
            cp_json_write_text(v->w, "function", pin->function);
            cp_json_write_optional(v->w, "type", found->matched
                ? cp_pin_type_name(found->type) : "");
            cp_json_write_optional(v->w, "net",
                cp_ref_net_name(v->p, v->instance, found->node, net,
                                sizeof net) ? net : "");
            cp_json_write_optional(v->w, "reference_node", pin->node < 0 ? ""
                : v->p->elements[pin->node].id);
            cp_json_write_bool(v->w, "matched", found->matched);
            cp_json_write_bool(v->w, "edited", found->edited);
            cp_json_write_end(v->w);
        }
    }
    cp_json_write_end(v->w);
}

static void write_edits(const View *v)
{
    cp_json_write_array(v->w, "edits");
    for (size_t i = 0U; i < v->instance->edit_count; ++i) {
        const CpRefEdit *edit = &v->instance->edits[i];
        cp_json_write_object(v->w, NULL);
        cp_json_write_text(v->w, "part", v->p->elements[edit->element].id);
        cp_json_write_text(v->w, "pin", v->p->pins[edit->pin].number);
        cp_json_write_optional(v->w, "net", edit->node < 0 ? ""
            : v->p->elements[edit->node].id);
        cp_json_write_text(v->w, "reason", edit->reason);
        cp_json_write_end(v->w);
    }
    cp_json_write_end(v->w);
}

static void write_links(const View *v)
{
    cp_json_write_array(v->w, "requirements");
    for (size_t i = 0U; i < v->instance->link_count; ++i) {
        const CpRefLink *link = &v->instance->links[i];
        const CpRequirement *requirement = &v->work->requirements.document
            .requirements.requirements[link->requirement];
        const CpRefElement checks = {.needs = link->checks};
        cp_json_write_object(v->w, NULL);
        cp_json_write_text(v->w, "id", requirement->id);
        write_state(v->w, &v->result->links[i]);
        write_place(v->w, "requirements", v->index, link->position);
        cp_json_write_optional(v->w, "calculation", link->calculation < 0 ? ""
            : v->p->elements[link->calculation].id);
        write_names(v, "verification", &checks);
        cp_json_write_end(v->w);
    }
    cp_json_write_end(v->w);
}

static void write_instance(CpJsonWriter *w, const CpRefWork *work, size_t index)
{
    const CpRefInstance *instance = &work->design.instances[index];
    const View v = {w, work, &work->patterns[instance->pattern], instance,
                    &work->results[index], index};
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "id", instance->id);
    cp_json_write_text(w, "circuit", v.p->id);
    cp_json_write_text(w, "revision", v.p->revision);
    cp_json_write_bool(w, "accepted", (bool)(v.result->blockers == 0U));
    write_elements(&v, CP_REF_PARAMETER, "parameters");
    write_elements(&v, CP_REF_CONSTANT, "constants");
    write_elements(&v, CP_REF_PART, "parts");
    write_elements(&v, CP_REF_PORT, "ports");
    write_elements(&v, CP_REF_NET, "nets");
    write_pins(&v);
    write_edits(&v);
    write_elements(&v, CP_REF_CALCULATION, "calculations");
    write_elements(&v, CP_REF_LIMIT, "limits");
    write_links(&v);
    write_elements(&v, CP_REF_PLACEMENT, "placement");
    write_elements(&v, CP_REF_CHECK, "verification");
    cp_json_write_end(w);
}

static void write_pattern(CpJsonWriter *w, const CpRefPattern *p)
{
    cp_json_write_object(w, NULL);
    cp_json_write_optional(w, "file", p->file);
    cp_json_write_text(w, "id", p->id);
    cp_json_write_text(w, "title", p->title);
    cp_json_write_text(w, "revision", p->revision);
    cp_json_write_text(w, "function", p->function);
    cp_json_write_text(w, "digest", p->digest);
    cp_json_write_object(w, "review");
    cp_json_write_text(w, "status", cp_ref_review_status(p));
    cp_json_write_optional(w, "reviewer", p->review.reviewer);
    cp_json_write_optional(w, "date", p->review.date);
    cp_json_write_optional(w, "statement", p->review.statement);
    cp_json_write_optional(w, "digest", p->review.digest);
    cp_json_write_end(w);
    cp_json_write_array(w, "sources");
    for (size_t i = 0U; i < p->source_count; ++i) {
        const CpRefSource *source = &p->sources[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", source->id);
        cp_json_write_text(w, "title", source->title);
        cp_json_write_text(w, "revision", source->revision);
        cp_json_write_text(w, "locator", source->locator);
        cp_json_write_optional(w, "sha256", source->sha256);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

/* Look at the first count connections of the instance. */
static bool uses_net(const CpRefInstance *instance, size_t count,
                     const char *net)
{
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(instance->connections[i].net, net)) {
            return true;
        }
    }
    return false;
}

static size_t count_users(const CpRefDesign *design, size_t from,
                          const char *net)
{
    size_t users = 0U;
    for (size_t i = from; i < design->instance_count; ++i) {
        const CpRefInstance *instance = &design->instances[i];
        users += uses_net(instance, instance->connection_count, net) ? 1U : 0U;
    }
    return users;
}

static void write_shared_net(CpJsonWriter *w, const CpRefDesign *design,
                             const char *net)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "net", net);
    cp_json_write_array(w, "instances");
    for (size_t i = 0U; i < design->instance_count; ++i) {
        const CpRefInstance *instance = &design->instances[i];
        if (uses_net(instance, instance->connection_count, net)) {
            cp_json_write_text(w, NULL, instance->id);
        }
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

/* Write the shared nets that no earlier instance uses. */
static void write_new_shared(CpJsonWriter *w, const CpRefDesign *design,
                             size_t index)
{
    const CpRefInstance *instance = &design->instances[index];
    for (size_t i = 0U; i < instance->connection_count; ++i) {
        const char *net = instance->connections[i].net;
        size_t users = count_users(design, index, net);
        if (users > 1U && users == count_users(design, 0U, net)
            && !uses_net(instance, i, net)) {
            write_shared_net(w, design, net);
        }
    }
}

/* The nets that join instances. A change of one instance can have an effect on
 * the others only through these nets. */
static void write_shared(CpJsonWriter *w, const CpRefDesign *design)
{
    cp_json_write_array(w, "shared_nets");
    for (size_t i = 0U; i < design->instance_count; ++i) {
        write_new_shared(w, design, i);
    }
    cp_json_write_end(w);
}

static void write_blockers(CpJsonWriter *w, const CpRefWork *work)
{
    cp_json_write_array(w, "blockers");
    for (size_t i = 0U; i < work->blockers.stored; ++i) {
        const CpRefBlocker *blocker = &work->blockers.items[i];
        cp_json_write_object(w, NULL);
        cp_json_write_optional(w, "instance", blocker->instance < 0 ? ""
            : work->design.instances[blocker->instance].id);
        cp_json_write_text(w, "code", blocker->code);
        cp_json_write_text(w, "item", blocker->item);
        cp_json_write_text(w, "kind", blocker->failed ? "failed" : "missing");
        cp_json_write_text(w, "message", blocker->message);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_uint(w, "blocker_count",
                       (unsigned long long)work->blockers.count);
}

/* origin tells which file has the change: the circuit or the instance. */
static void write_change(CpJsonWriter *w, const CpRefBoundInstance *bound,
                         const CpRefItem *item, const char *change)
{
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "instance", bound->id);
    cp_json_write_text(w, "item", item->name);
    cp_json_write_text(w, "change", change);
    cp_json_write_array(w, "origin");
    if (item->reference_changed) {
        cp_json_write_text(w, NULL, "reference");
    }
    if (item->instance_changed) {
        cp_json_write_text(w, NULL, "instance");
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "causes");
    for (size_t i = 0U; i < bound->item_count; ++i) {
        if (cp_ref_set_has(&item->causes, i)) {
            cp_json_write_text(w, NULL, bound->items[i].name);
        }
    }
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static const char *change_name(const CpRefItem *item)
{
    if (!item->present) {
        return "added";
    }
    return item->reference_changed || item->instance_changed ? "changed"
                                                             : "affected";
}

static void write_open_items(CpJsonWriter *w, const CpRefBoundInstance *bound,
                             bool removed)
{
    for (size_t i = 0U; i < bound->item_count; ++i) {
        const CpRefItem *item = &bound->items[i];
        if (removed ? !item->present : cp_ref_item_open(item)) {
            write_change(w, bound, item,
                         removed ? "removed" : change_name(item));
        }
    }
}

static void write_open(CpJsonWriter *w, const CpRefBinding *binding,
                       bool removed)
{
    for (size_t i = 0U; i < binding->instance_count; ++i) {
        if (binding->instances[i].present) {
            write_open_items(w, &binding->instances[i], removed);
        }
    }
}

static void write_unmatched(CpJsonWriter *w, const char *key,
                            const CpRefBinding *binding)
{
    cp_json_write_array(w, key);
    for (size_t i = 0U; i < binding->instance_count; ++i) {
        if (!binding->instances[i].present) {
            cp_json_write_text(w, NULL, binding->instances[i].id);
        }
    }
    cp_json_write_end(w);
}

static void write_review(CpJsonWriter *w, const CpRefWork *work)
{
    if (work->review == CP_REF_REVIEW_NONE) {
        cp_json_write_null(w, "review");
        return;
    }
    cp_json_write_object(w, "review");
    cp_json_write_text(w, "status", work->review == CP_REF_REVIEW_CURRENT
                                        ? "current" : "stale");
    cp_json_write_text(w, "reviewed_checker", work->reviewed.checker);
    cp_json_write_text(w, "reviewed_design", work->reviewed.design);
    cp_json_write_bool(w, "checker_changed",
        (bool)!cp_text_is(work->reviewed.checker, work->binding.checker));
    cp_json_write_bool(w, "design_changed",
        (bool)!cp_text_is(work->reviewed.design, work->binding.design));
    cp_json_write_uint(w, "open_count", (unsigned long long)work->open_reviews);
    write_unmatched(w, "added_instances", &work->binding);
    write_unmatched(w, "removed_instances", &work->reviewed);
    cp_json_write_array(w, "needs_review");
    write_open(w, &work->binding, false);
    write_open(w, &work->reviewed, true);
    cp_json_write_end(w);
    cp_json_write_end(w);
}

static void write_digest(CpJsonWriter *w, const char *key, uint64_t digest)
{
    char text[32];
    if (digest != 0U && cp_hash_format(text, digest)) {
        cp_json_write_text(w, key, text);
    }
}

/* Only an accepted check gives a binding. */
static void write_binding(CpJsonWriter *w, const CpRefWork *work)
{
    const CpRefBinding *binding = &work->binding;
    if (!work->has_design || work->blockers.count > 0U) {
        cp_json_write_null(w, "binding");
        return;
    }
    cp_json_write_object(w, "binding");
    cp_json_write_text(w, "schema", cp_ref_binding_schema());
    cp_json_write_text(w, "checker", binding->checker);
    cp_json_write_text(w, "design", binding->design);
    cp_json_write_array(w, "instances");
    for (size_t i = 0U; i < binding->instance_count; ++i) {
        const CpRefBoundInstance *bound = &binding->instances[i];
        cp_json_write_object(w, NULL);
        cp_json_write_text(w, "id", bound->id);
        cp_json_write_text(w, "circuit", bound->circuit);
        cp_json_write_text(w, "revision", bound->revision);
        cp_json_write_array(w, "items");
        for (size_t k = 0U; k < bound->item_count; ++k) {
            cp_json_write_object(w, NULL);
            cp_json_write_text(w, "item", bound->items[k].name);
            write_digest(w, "reference", bound->items[k].reference);
            write_digest(w, "instance", bound->items[k].instance);
            cp_json_write_end(w);
        }
        cp_json_write_end(w);
        cp_json_write_end(w);
    }
    cp_json_write_end(w);
    cp_json_write_text(w, "digest", binding->digest);
    cp_json_write_end(w);
}

static void write_error(CpJsonWriter *w, const CpRefWork *work)
{
    cp_json_write_object(w, "error");
    cp_json_write_text(w, "category", work->error.category);
    cp_json_write_text(w, "reason", work->error.reason);
    cp_json_write_text(w, "message", work->error.message);
    cp_json_write_text(w, "recovery", work->error.recovery);
    cp_json_write_optional(w, "file", work->place.file);
    cp_json_write_optional(w, "path", work->place.path);
    cp_json_write_end(w);
}

static const char *summary(const CpRefWork *work, CpStatus status)
{
    if (status == CP_STATUS_GATE) {
        return work->blockers.failed > 0U
                   ? "The check failed. See blockers."
                   : "The check is not complete. See blockers.";
    }
    if (status != CP_STATUS_OK) {
        return "The check did not run.";
    }
    return work->has_design
               ? "Each instance is within the limits of its reviewed circuit."
               : "The reference circuit has a current review.";
}

static bool compares(const CpRefInstance *instance, size_t requirement)
{
    for (size_t i = 0U; i < instance->link_count; ++i) {
        if (instance->links[i].calculation >= 0
            && instance->links[i].requirement == (int)requirement) {
            return true;
        }
    }
    return false;
}

static bool is_compared(const CpRefDesign *design, size_t requirement)
{
    for (size_t i = 0U; i < design->instance_count; ++i) {
        if (compares(&design->instances[i], requirement)) {
            return true;
        }
    }
    return false;
}

/* No result covers these requirements. */
static void write_not_compared(CpJsonWriter *w, const CpRefWork *work)
{
    const CpRequirementSet *all = &work->requirements.document.requirements;
    cp_json_write_array(w, "requirements_not_compared");
    for (size_t i = 0U; i < all->requirement_count; ++i) {
        if (!is_compared(&work->design, i)) {
            cp_json_write_text(w, NULL, all->requirements[i].id);
        }
    }
    cp_json_write_end(w);
}

static void write_content(CpJsonWriter *w, const CpRefWork *work)
{
    cp_json_write_optional(w, "design",
                           work->has_design ? work->design.id : "");
    cp_json_write_optional(w, "requirements", work->design.requirements);
    cp_json_write_array(w, "circuits");
    for (size_t i = 0U; i < work->pattern_count; ++i) {
        write_pattern(w, &work->patterns[i]);
    }
    cp_json_write_end(w);
    cp_json_write_array(w, "instances");
    for (size_t i = 0U; i < work->design.instance_count; ++i) {
        write_instance(w, work, i);
    }
    cp_json_write_end(w);
    write_shared(w, &work->design);
    write_blockers(w, work);
    write_review(w, work);
    write_binding(w, work);
    write_not_compared(w, work);
    cp_json_write_array(w, "not_checked");
    for (size_t i = 0U; i < sizeof NOT_CHECKED / sizeof NOT_CHECKED[0]; ++i) {
        cp_json_write_text(w, NULL, NOT_CHECKED[i]);
    }
    cp_json_write_end(w);
}

bool cp_ref_report_write(const CpRefWork *work, CpStatus status, FILE *out)
{
    if (work == NULL || out == NULL) {
        return false;
    }
    bool ran = (bool)(status == CP_STATUS_OK || status == CP_STATUS_GATE);
    CpJsonWriter writer;
    CpJsonWriter *w = &writer;
    cp_json_write_init(w, out);
    cp_json_write_object(w, NULL);
    cp_json_write_text(w, "schema", "copperline.reference-check.v1");
    cp_json_write_text(w, "operation", "check_reference");
    cp_json_write_text(w, "checker", cp_ref_checker_id());
    cp_json_write_bool(w, "ok", (bool)(status == CP_STATUS_OK));
    cp_json_write_bool(w, "complete",
        (bool)(ran && work->blockers.count == work->blockers.failed));
    cp_json_write_bool(w, "changed", false);
    cp_json_write_bool(w, "design_verified", false);
    cp_json_write_text(w, "summary", summary(work, status));
    if (ran) {
        write_content(w, work);
        cp_json_write_null(w, "error");
    } else {
        write_error(w, work);
    }
    cp_json_write_end(w);
    return cp_json_write_finish(w);
}
