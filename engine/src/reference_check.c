#include "reference_check.h"
#include "status.h"
#include "text.h"

typedef struct {
    const char *code;
    const char *message;
    bool failed;
} Problem;

/* A requirement can be the origin of more than one value. Report it once. */
static bool is_stored(const CpRefBlockers *blockers,
                      const CpRefBlocker *blocker)
{
    for (size_t i = 0U; i < blockers->stored; ++i) {
        const CpRefBlocker *item = &blockers->items[i];
        if (item->instance == blocker->instance
            && cp_text_is(item->code, blocker->code)
            && cp_text_is(item->item, blocker->item)) {
            return true;
        }
    }
    return false;
}

void cp_ref_block(CpRefBlockers *blockers, const CpRefBlocker *blocker)
{
    if (is_stored(blockers, blocker)) {
        return;
    }
    blockers->count++;
    if (blocker->failed) {
        blockers->failed++;
    }
    if (blockers->stored < (size_t)CP_REF_MAX_BLOCKERS) {
        blockers->items[blockers->stored] = *blocker;
        blockers->stored++;
    }
}

/* detail is a second part of the item name, for example a pin number. */
static void block(const CpRefSubject *s, const Problem *problem,
                  const char *item, const char *detail) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpRefBlocker blocker;
    cp_zero_bytes(&blocker, sizeof blocker);
    blocker.instance = s->index;
    blocker.failed = problem->failed;
    blocker.code = problem->code;
    blocker.message = problem->message;
    CpText text;
    cp_text_init(&text, blocker.item, sizeof blocker.item);
    cp_text_add(&text, item);
    if (detail[0] != '\0') {
        cp_text_char(&text, '.');
        cp_text_add(&text, detail);
    }
    s->result->blockers++;
    cp_ref_block(s->blockers, &blocker);
}

const CpRefInput *cp_ref_input_of(const CpRefInstance *instance, int element)
{
    for (size_t i = 0U; i < instance->input_count; ++i) {
        if (instance->inputs[i].element == element) {
            return &instance->inputs[i];
        }
    }
    return NULL;
}

const CpRefPartUse *cp_ref_use_of(const CpRefInstance *instance, int element)
{
    for (size_t i = 0U; i < instance->part_count; ++i) {
        if (instance->parts[i].element == element) {
            return &instance->parts[i];
        }
    }
    return NULL;
}

const CpRefConnection *cp_ref_connection_of(const CpRefInstance *instance,
                                            int element)
{
    for (size_t i = 0U; i < instance->connection_count; ++i) {
        if (instance->connections[i].element == element) {
            return &instance->connections[i];
        }
    }
    return NULL;
}

bool cp_ref_net_name(const CpRefPattern *pattern, const CpRefInstance *instance,
                     int node, char *out, size_t cap)
{
    CpText text;
    cp_text_init(&text, out, cap);
    if (node < 0) {
        return false;
    }
    if (pattern->elements[node].kind == CP_REF_PORT) {
        const CpRefConnection *found = cp_ref_connection_of(instance, node);
        cp_text_add(&text, found == NULL ? "" : found->net);
        return (bool)(found != NULL && !text.failed);
    }
    cp_text_add(&text, instance->id);
    cp_text_char(&text, '/');
    cp_text_add(&text, pattern->elements[node].id);
    return (bool)!text.failed;
}

const char *cp_ref_state_name(CpRefState state)
{
    if (state == CP_REF_PASS) {
        return "pass";
    }
    return state == CP_REF_FAIL ? "fail" : "not_checked";
}

void cp_ref_check_start(const CpRefSubject *subject)
{
    const CpRefPattern *p = subject->pattern;
    for (size_t i = 0U; i < p->pin_count; ++i) {
        subject->result->pins[i].node = p->pins[i].node;
    }
    for (size_t i = 0U; i < subject->instance->edit_count; ++i) {
        const CpRefEdit *edit = &subject->instance->edits[i];
        subject->result->pins[edit->pin].node = edit->node;
        subject->result->pins[edit->pin].edited = true;
    }
}

static const CpPartPin *find_pin(const CpPartRecord *record, const char *number)
{
    for (size_t i = 0U; i < record->pin_count; ++i) {
        if (cp_text_is(record->pins[i].number, number)) {
            return &record->pins[i];
        }
    }
    return NULL;
}

static void check_pin(const CpRefSubject *s, const CpRefElement *part,
                      size_t index, const CpPartRecord *record)
{
    static const Problem missing = {"pin_missing",
        "The part record does not have this pin of the circuit.", true};
    static const Problem differs = {"pin_function_differs",
        "The part record gives this pin another function.", true};
    static const Problem open = {"no_connect_conflict",
        "The part record says that nothing may connect to this pin.", true};
    const CpRefPin *pin = &s->pattern->pins[index];
    CpRefPinResult *result = &s->result->pins[index];
    const CpPartPin *actual = find_pin(record, pin->number);
    if (actual == NULL) {
        block(s, &missing, part->id, pin->number);
        return;
    }
    result->unit = actual->unit;
    result->type = actual->type;
    if (!cp_text_is(actual->function, pin->function)) {
        block(s, &differs, part->id, pin->number);
        return;
    }
    if (actual->no_connect && result->node >= 0) {
        block(s, &open, part->id, pin->number);
        return;
    }
    result->matched = true;
}

static bool pattern_has(const CpRefSubject *s, const CpRefElement *part,
                        const char *number)
{
    for (size_t i = 0U; i < part->count; ++i) {
        if (cp_text_is(s->pattern->pins[part->first + i].number, number)) {
            return true;
        }
    }
    return false;
}

static bool is_named(const CpRefPattern *pattern, const CpRefNames *names,
                     const char *text)
{
    for (size_t i = 0U; i < names->count; ++i) {
        if (cp_text_is(pattern->names[names->first + i], text)) {
            return true;
        }
    }
    return false;
}

/* The evidence of the circuit covers exact parts, or parts of one kind. */
static bool is_covered(const CpRefSubject *s, const CpRefElement *part,
                       const CpPartRecord *record)
{
    static const Problem other = {"part_not_covered",
        "The evidence of the circuit does not cover this orderable part.",
        true};
    static const Problem kind = {"part_kind_differs",
        "The part record names no generic symbol that the circuit accepts here.",
        true};
    bool exact = (bool)(
        part->orderable.count == 0U
        || (is_named(s->pattern, &part->orderable, record->orderable_id)
            && cp_text_is(part->manufacturer, record->manufacturer)));
    if (!exact) {
        block(s, &other, part->id, "");
    }
    bool same = (bool)(part->symbols.count == 0U);
    for (size_t i = 0U; i < record->generic_count; ++i) {
        same = (bool)(same || is_named(s->pattern, &part->symbols,
                                       record->generic[i]));
    }
    if (!same) {
        block(s, &kind, part->id, "");
    }
    return (bool)(exact && same);
}

void cp_ref_check_record(const CpRefSubject *subject, const CpRefPartUse *use,
                         const CpPartRecord *record, const CpPartIssues *issues)
{
    static const Problem incomplete = {"incomplete_record",
        "The part record has missing or conflicting statements. See check part.",
        false};
    static const Problem extra = {"pin_unexpected",
        "The circuit does not state a connection for this pin of the part.",
        true};
    const CpRefElement *part = &subject->pattern->elements[use->element];
    CpRefPartResult *result = &subject->result->parts[use->element];
    result->loaded = true;
    bool copied = (bool)(cp_copy(result->manufacturer,
                                 sizeof result->manufacturer,
                                 record->manufacturer)
                         && cp_copy(result->orderable_id,
                                    sizeof result->orderable_id,
                                    record->orderable_id)
                         && cp_copy(result->hash, sizeof result->hash,
                                    record->hash));
    if (!copied || issues->count > 0U) {
        block(subject, &incomplete, part->id, "");
    }
    result->covered = is_covered(subject, part, record);
    for (size_t i = 0U; i < part->count; ++i) {
        check_pin(subject, part, part->first + i, record);
    }
    for (size_t i = 0U; i < record->pin_count; ++i) {
        if (!pattern_has(subject, part, record->pins[i].number)) {
            block(subject, &extra, part->id, record->pins[i].number);
        }
    }
}

static void check_review(const CpRefSubject *s)
{
    static const Problem unreviewed = {"unreviewed_reference",
        "Nobody has recorded a review of this reference circuit.", false};
    static const Problem stale = {"stale_reference_review",
        "The reference circuit changed after its recorded review.", false};
    static const Problem edited = {"local_edit",
        "The instance differs from the reviewed connections at this pin.",
        false};
    const char *status = cp_ref_review_status(s->pattern);
    if (cp_text_is(status, "unreviewed")) {
        block(s, &unreviewed, s->pattern->id, "");
    } else if (cp_text_is(status, "stale")) {
        block(s, &stale, s->pattern->id, "");
    }
    for (size_t i = 0U; i < s->instance->edit_count; ++i) {
        const CpRefEdit *edit = &s->instance->edits[i];
        block(s, &edited, s->pattern->elements[edit->element].id,
              s->pattern->pins[edit->pin].number);
    }
}

static void set_state(CpRefValue *value, CpRefState state, const char *reason)
{
    value->state = state;
    value->reason = reason;
}

static void check_port(const CpRefSubject *s, int element, CpRefValue *value)
{
    static const Problem open = {"unconnected_port",
        "The instance does not connect this port.", false};
    static const Problem joined = {"ports_joined",
        "Two ports of the instance are on the same net.", true};
    const char *id = s->pattern->elements[element].id;
    const CpRefConnection *own = cp_ref_connection_of(s->instance, element);
    if (own == NULL) {
        block(s, &open, id, "");
        set_state(value, CP_REF_NOT_CHECKED, "missing_input");
        return;
    }
    set_state(value, CP_REF_PASS, "");
    for (size_t i = 0U; i < s->instance->connection_count; ++i) {
        const CpRefConnection *other = &s->instance->connections[i];
        if (other->element < element && cp_text_is(other->net, own->net)) {
            block(s, &joined, id, "");
            set_state(value, CP_REF_FAIL, "ports_joined");
        }
    }
}

/* The range of the value of a part, with its tolerance. */
static void part_range(const CpRefSubject *s, int element,
                       const CpRefPartUse *use, CpRefValue *value)
{
    static const Problem size = {"number_range",
        "The value has more digits than the check can use.", false};
    const int64_t bounds[2] = {use->value, use->value};
    value->known = (bool)(
        cp_ref_range_make(bounds, use->unit, (size_t)element, &value->range)
        && cp_ref_range_tolerance(&value->range, use->tolerance,
                                  (size_t)element));
    if (!value->known) {
        block(s, &size, s->pattern->elements[element].id, "");
        set_state(value, CP_REF_NOT_CHECKED, "number_range");
    }
}

static bool pins_matched(const CpRefSubject *s, const CpRefElement *part)
{
    for (size_t i = 0U; i < part->count; ++i) {
        if (!s->result->pins[part->first + i].matched) {
            return false;
        }
    }
    return true;
}

static void check_part(const CpRefSubject *s, int element, CpRefValue *value)
{
    static const Problem missing = {"missing_part",
        "The circuit needs this part. The instance does not fit it.", true};
    static const Problem silent = {"part_not_stated",
        "State the part, or state that it is not fitted and why.", false};
    static const Problem empty = {"missing_value",
        "The instance does not give the value of this part.", false};
    const CpRefElement *part = &s->pattern->elements[element];
    const CpRefPartUse *use = cp_ref_use_of(s->instance, element);
    set_state(value, CP_REF_NOT_CHECKED, "missing_input");
    if (use == NULL || !use->fitted) {
        if (part->mandatory) {
            block(s, &missing, part->id, "");
            set_state(value, CP_REF_FAIL, "missing_part");
        } else if (use == NULL) {
            block(s, &silent, part->id, "");
        } else {
            set_state(value, CP_REF_PASS, "");
        }
        return;
    }
    bool same = (bool)(pins_matched(s, part)
                       && s->result->parts[element].covered);
    set_state(value, same ? CP_REF_PASS : CP_REF_FAIL,
              same ? "" : "part_differs");
    if (part->unit == NULL) {
        return;
    }
    if (!use->has_value) {
        block(s, &empty, part->id, "");
        set_state(value, CP_REF_NOT_CHECKED, "missing_input");
        return;
    }
    part_range(s, element, use, value);
}

/* Compare a range with bounds. A NULL bound does not exist. When the bounds of
 * the range can be too wide, a failure needs a range that is fully outside. */
static void judge(const CpRefRange *range, const CpRefNumber *min, // NOLINT(bugprone-easily-swappable-parameters)
                  const CpRefNumber *max, CpRefValue *value)
{
    bool below = (bool)(min != NULL
                        && cp_ref_number_compare(&range->lo, min) < 0);
    bool above = (bool)(max != NULL
                        && cp_ref_number_compare(&range->hi, max) > 0);
    if (!below && !above) {
        set_state(value, CP_REF_PASS, "");
        return;
    }
    bool outside = (bool)(
        (min != NULL && cp_ref_number_compare(&range->hi, min) < 0)
        || (max != NULL && cp_ref_number_compare(&range->lo, max) > 0));
    if (cp_ref_range_wide(range) && !outside) {
        set_state(value, CP_REF_NOT_CHECKED, "conservative_bounds");
        return;
    }
    set_state(value, CP_REF_FAIL, below ? "below_min" : "above_max");
}

/* A requirement with an open question about its load mode gives no value. */
static bool is_ambiguous(const CpRefSubject *s, int index)
{
    static const Problem unclear = {"ambiguous_requirement",
        "Resolve the load mode of the requirement first.", false};
    if (index < 0) {
        return false;
    }
    const CpRequirement *requirement =
        &s->requirements->document.requirements.requirements[index];
    for (size_t i = 0U; i < requirement->case_count; ++i) {
        if (cp_requirement_case_is_load_ambiguous(&requirement->cases[i])) {
            block(s, &unclear, requirement->id, "");
            return true;
        }
    }
    return false;
}

/* A range must cover each number of the requirement, for each of its cases. */
static bool covers_requirement(const CpRequirement *requirement,
                               const char *condition, const CpRefRange *range)
{
    CpRefPoints points;
    cp_ref_requirement_points(requirement, condition, &points);
    if (!points.complete) {
        return false;
    }
    for (size_t i = 0U; i < points.count; ++i) {
        CpRefNumber number;
        const CpQuantity *point = &points.items[i];
        if (!cp_ref_number_make(point->value_micro,
                                cp_ref_unit_find(cp_unit_name(point->unit)),
                                &number)
            || cp_ref_number_compare(&number, &range->lo) < 0
            || cp_ref_number_compare(&number, &range->hi) > 0) {
            return false;
        }
    }
    return true;
}

static void check_parameter(const CpRefSubject *s, int element,
                            CpRefValue *value)
{
    static const Problem missing = {"missing_parameter",
        "The instance does not give this operating condition.", false};
    static const Problem outside = {"out_of_range",
        "The operating condition is outside the range of the circuit.", true};
    static const Problem narrow = {"requirement_not_covered",
        "The operating condition does not include each number of the requirement.",
        true};
    const CpRefElement *parameter = &s->pattern->elements[element];
    const CpRefInput *input = cp_ref_input_of(s->instance, element);
    CpRefRange allowed;
    if (input == NULL) {
        block(s, &missing, parameter->id, "");
        set_state(value, CP_REF_NOT_CHECKED, "missing_input");
        return;
    }
    if (!cp_ref_range_make(input->bounds, input->unit, (size_t)element,
                           &value->range)
        || !cp_ref_range_make(parameter->bounds, parameter->unit,
                              (size_t)element, &allowed)
        || cp_ref_number_compare(&value->range.lo, &allowed.lo) < 0
        || cp_ref_number_compare(&value->range.hi, &allowed.hi) > 0) {
        block(s, &outside, parameter->id, "");
        set_state(value, CP_REF_FAIL, "out_of_range");
        return;
    }
    if (is_ambiguous(s, input->requirement)) {
        set_state(value, CP_REF_NOT_CHECKED, "ambiguous_requirement");
        return;
    }
    if (input->requirement >= 0
        && !covers_requirement(&s->requirements->document.requirements
                                    .requirements[input->requirement],
                               input->condition, &value->range)) {
        block(s, &narrow, parameter->id, "");
        set_state(value, CP_REF_FAIL, "requirement_not_covered");
        return;
    }
    value->known = true;
    set_state(value, CP_REF_PASS, "");
}

/* A calculation uses only accepted values. */
static void calculate(const CpRefSubject *s, const CpRefElement *element,
                      CpRefValue *value)
{
    static const Problem open = {"calculation_not_checked",
        "The check cannot calculate this value. See its reason.", false};
    const CpRefValue *a = &s->result->values[element->a];
    const CpRefValue *b = &s->result->values[element->b];
    set_state(value, CP_REF_NOT_CHECKED, "missing_input");
    if (!a->known || !b->known) {
        return;
    }
    CpRefMath status = cp_ref_range_apply(element->op, &a->range, &b->range,
                                          &value->range);
    if (status == CP_REF_MATH_OK) {
        value->known = true;
        set_state(value, CP_REF_PASS, "");
    } else {
        value->reason = status == CP_REF_MATH_ZERO ? "division_by_zero"
                                                   : "number_range";
        block(s, &open, element->id, "");
    }
}

static void check_limit(const CpRefSubject *s, const CpRefElement *limit,
                        CpRefValue *value)
{
    static const Problem failed = {"limit_failed",
        "The value can be outside this limit of the circuit.", true};
    static const Problem open = {"limit_not_checked",
        "The check cannot decide this limit. See its reason.", false};
    const CpRefValue *actual = &s->result->values[limit->a];
    CpRefNumber min = {0, 0};
    CpRefNumber max = {0, 0};
    set_state(value, CP_REF_NOT_CHECKED, "missing_input");
    if (actual->known
        && cp_ref_number_make(limit->bounds[0], limit->unit, &min)
        && cp_ref_number_make(limit->bounds[1], limit->unit, &max)) {
        judge(&actual->range, limit->has_min ? &min : NULL,
              limit->has_max ? &max : NULL, value);
    }
    if (value->state != CP_REF_PASS) {
        block(s, value->state == CP_REF_FAIL ? &failed : &open, limit->id, "");
    }
}

static void check_element(const CpRefSubject *s, int element)
{
    const CpRefElement *item = &s->pattern->elements[element];
    CpRefValue *value = &s->result->values[element];
    switch (item->kind) {
    case CP_REF_PORT:
        check_port(s, element, value);
        break;
    case CP_REF_PART:
        check_part(s, element, value);
        break;
    case CP_REF_PARAMETER:
        check_parameter(s, element, value);
        break;
    case CP_REF_CONSTANT:
        value->known = cp_ref_range_make(item->bounds, item->unit,
                                         (size_t)element, &value->range);
        set_state(value, value->known ? CP_REF_PASS : CP_REF_NOT_CHECKED,
                  value->known ? "" : "number_range");
        break;
    case CP_REF_CALCULATION:
        calculate(s, item, value);
        break;
    case CP_REF_LIMIT:
        check_limit(s, item, value);
        break;
    case CP_REF_NET:
        set_state(value, CP_REF_PASS, "");
        break;
    case CP_REF_PLACEMENT:
    case CP_REF_CHECK:
    case CP_REF_KIND_COUNT:
    default:
        set_state(value, CP_REF_NOT_CHECKED, "open_item");
        break;
    }
}

static bool bound_number(bool stated, const CpQuantity *bound, CpRefNumber *out)
{
    return (bool)(!stated
                  || cp_ref_number_make(
                      bound->value_micro,
                      cp_ref_unit_find(cp_unit_name(bound->unit)), out));
}

int cp_ref_cover_of(const CpRefInstance *instance, const CpRefLink *link,
                    const char *condition)
{
    for (size_t i = 0U; i < link->cover_count; ++i) {
        if (cp_text_is(link->covers[i].condition, condition)) {
            return link->covers[i].element;
        }
    }
    for (size_t i = 0U; i < instance->input_count; ++i) {
        const CpRefInput *input = &instance->inputs[i];
        if (input->requirement == link->requirement
            && cp_text_is(input->condition, condition)) {
            return input->element;
        }
    }
    return CP_REF_NONE;
}

/* The comparison applies only to the conditions that the instance covers. */
static bool check_condition(const CpRefSubject *s, const CpRefLink *link,
                            const char *condition)
{
    static const Problem absent = {"condition_not_covered",
        "No parameter of the instance states this condition of the requirement.",
        false};
    static const Problem narrow = {"condition_not_covered",
        "The parameter does not include each number of this condition.", true};
    const CpRequirement *requirement = &s->requirements->document.requirements
                                            .requirements[link->requirement];
    int element = cp_ref_cover_of(s->instance, link, condition);
    if (element < 0) {
        block(s, &absent, requirement->id, condition);
        return false;
    }
    const CpRefValue *value = &s->result->values[element];
    if (value->known
        && !covers_requirement(requirement, condition, &value->range)) {
        block(s, &narrow, requirement->id, condition);
        return false;
    }
    return value->known;
}

static bool check_conditions(const CpRefSubject *s, const CpRefLink *link,
                             const CpOperatingCase *point)
{
    bool covered = true;
    for (size_t i = 0U; i < point->condition_count; ++i) {
        const CpCondition *item = &point->conditions[i];
        if (item->kind == CP_CONDITION_QUANTITY
            && !check_condition(s, link, item->name)) {
            covered = false;
        }
    }
    return covered;
}

static void check_link(const CpRefSubject *s, const CpRefLink *link,
                       CpRefValue *value)
{
    static const Problem failed = {"requirement_failed",
        "The calculated value can be outside the limits of the requirement.",
        true};
    static const Problem open = {"requirement_not_checked",
        "The check cannot compare the calculated value with the requirement.",
        false};
    const CpRequirement *requirement = &s->requirements->document.requirements
                                            .requirements[link->requirement];
    if (is_ambiguous(s, link->requirement)) {
        set_state(value, CP_REF_NOT_CHECKED, "ambiguous_requirement");
        return;
    }
    if (link->calculation < 0) {
        set_state(value, CP_REF_NOT_CHECKED, "open_item");
        return;
    }
    bool covered = true;
    for (size_t i = 0U; i < requirement->case_count; ++i) {
        covered = (bool)(check_conditions(s, link, &requirement->cases[i])
                         && covered);
    }
    if (!covered) {
        block(s, &open, requirement->id, "");
        set_state(value, CP_REF_NOT_CHECKED, "condition_not_covered");
        return;
    }
    const CpRefValue *actual = &s->result->values[link->calculation];
    const CpLimit *limits = &requirement->limits;
    CpRefNumber min = {0, 0};
    CpRefNumber max = {0, 0};
    set_state(value, CP_REF_NOT_CHECKED, "missing_input");
    if (actual->known && bound_number(limits->has_min, &limits->min, &min)
        && bound_number(limits->has_max, &limits->max, &max)) {
        judge(&actual->range, limits->has_min ? &min : NULL,
              limits->has_max ? &max : NULL, value);
    }
    if (value->state != CP_REF_PASS) {
        block(s, value->state == CP_REF_FAIL ? &failed : &open,
              requirement->id, "");
    }
}

void cp_ref_check_instance(const CpRefSubject *subject)
{
    check_review(subject);
    for (size_t i = 0U; i < subject->pattern->element_count; ++i) {
        check_element(subject, (int)i);
    }
    for (size_t i = 0U; i < subject->instance->link_count; ++i) {
        check_link(subject, &subject->instance->links[i],
                   &subject->result->links[i]);
    }
}
