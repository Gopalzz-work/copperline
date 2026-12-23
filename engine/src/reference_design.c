#include "reference_design.h"
#include "text.h"

typedef struct {
    const CpRefReader *reader;
    const CpRefPattern *pattern;
    const CpRefRequirements *requirements;
    CpRefInstance *instance;
} Loader;

typedef enum {
    LIST_PARAMETERS = 0,
    LIST_PARTS = 1,
    LIST_CONNECTIONS = 2,
    LIST_EDITS = 3,
    LIST_LINKS = 4,
    LIST_COUNT = 5
} List;

static int member(const Loader *l, int object, const char *key)
{
    return cp_json_tree_member(l->reader->tree, object, key);
}

static bool fail_member(const Loader *l, int object, const char *key,
                        const char *reason) // NOLINT(bugprone-easily-swappable-parameters)
{
    return cp_ref_fail(l->reader, member(l, object, key), reason);
}

static int item_at(const CpJsonTree *tree, int array, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpJsonNode *node = cp_json_tree_node(tree, array);
    int child = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; i < index && child >= 0; ++i) {
        child = cp_json_tree_node(tree, child)->next;
    }
    return child;
}

/* A file name is relative to the directory of the design and stays in it. */
static bool read_file_name(const CpRefReader *reader, int object,
                           const CpRefField *field)
{
    if (!cp_ref_text(reader, object, field)) {
        return false;
    }
    if (field->out[0] == '\0' || cp_is_relative_name(field->out)) {
        return true;
    }
    return cp_ref_fail(reader,
        cp_json_tree_member(reader->tree, object, field->key), "path_escape");
}

/* Find the element of one kind that a member names. */
static bool read_name(const Loader *l, int object, const char *key,
                      CpRefKind kind, int *out)
{
    char id[CP_REF_ID_CAP];
    const CpRefField field = {key, id, sizeof id, false};
    if (!cp_ref_id(l->reader, object, &field)) {
        return false;
    }
    *out = cp_ref_find(l->pattern, id);
    if (*out < 0 || l->pattern->elements[*out].kind != kind) {
        return fail_member(l, object, key, "unknown_item");
    }
    return true;
}

/* Read the identifier of one instance. It must be new. */
static bool read_instance_id(const CpRefReader *reader, int object,
                             CpRefDesign *design, size_t index)
{
    CpRefInstance *instance = &design->instances[index];
    const CpRefField own = {"id", instance->id, sizeof instance->id, false};
    if (!cp_ref_id(reader, object, &own)) {
        return false;
    }
    for (size_t i = 0U; i < index; ++i) {
        if (cp_text_is(design->instances[i].id, instance->id)) {
            return cp_ref_fail(reader,
                cp_json_tree_member(reader->tree, object, "id"),
                "duplicate_item");
        }
    }
    return true;
}

bool cp_ref_design_head(const CpRefReader *reader, CpRefDesign *design)
{
    static const char *const keys[] = {"schema", "id", "requirements",
                                       "instances"};
    char schema[CP_REF_NAME_CAP];
    const CpRefField name = {"schema", schema, sizeof schema, false};
    const CpRefField id = {"id", design->id, sizeof design->id, false};
    const CpRefField file = {"requirements", design->requirements,
                             sizeof design->requirements, true};
    const CpRefArray rule = {"instances", 1U, (size_t)CP_REF_MAX_INSTANCES};
    int array = CP_REF_NONE;
    if (!cp_ref_text(reader, 0, &name)) {
        return false;
    }
    if (!cp_text_is(schema, "copperline.reference-design.v1")) {
        return cp_ref_fail(reader,
            cp_json_tree_member(reader->tree, 0, "schema"),
            "unsupported_schema");
    }
    if (!cp_ref_keys(reader, 0, keys, 4U) || !cp_ref_id(reader, 0, &id)
        || !read_file_name(reader, 0, &file)
        || !cp_ref_array(reader, 0, &rule, &array)) {
        return false;
    }
    design->instance_count = cp_json_tree_node(reader->tree, array)->count;
    for (size_t i = 0U; i < design->instance_count; ++i) {
        if (!read_instance_id(reader, item_at(reader->tree, array, i), design,
                              i)) {
            return false;
        }
    }
    return true;
}

static int instance_node(const CpRefReader *reader, size_t index)
{
    return item_at(reader->tree,
                   cp_json_tree_member(reader->tree, 0, "instances"), index);
}

bool cp_ref_design_circuit(const CpRefReader *reader, size_t index,
                           char out[CP_REF_FILE_CAP])
{
    const CpRefField field = {"circuit", out, (size_t)CP_REF_FILE_CAP, false};
    return read_file_name(reader, instance_node(reader, index), &field);
}

/* Add each resolution that names the requirement. */
static void add_resolutions(const CpRefReader *reader, const char *id,
                            uint64_t *hash)
{
    int array = cp_json_tree_member(reader->tree, 0, "resolutions");
    const CpJsonNode *node = cp_json_tree_node(reader->tree, array);
    int child = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count && child >= 0; ++i) {
        int name = cp_json_tree_member(reader->tree, child, "requirement_id");
        if (cp_text_is(cp_json_tree_text(reader->tree, name), id)) {
            cp_ref_digest_add(hash, cp_ref_digest(reader->tree, child, NULL));
        }
        child = cp_json_tree_node(reader->tree, child)->next;
    }
}

bool cp_ref_requirements_read(const CpRefReader *reader, const char *text,
                              size_t len, CpRefRequirements *requirements)
{
    if (len > (size_t)CP_REQ_JSON_MAX_BYTES) {
        return cp_ref_fail(reader, 0, "limit_exceeded");
    }
    CpRequirementsLoadStatus status =
        cp_requirements_load(text, len, &requirements->document);
    if (status != CP_REQ_LOAD_OK) {
        return cp_ref_fail(reader, 0, "invalid_requirements");
    }
    const CpRequirementSet *set = &requirements->document.requirements;
    int array = cp_json_tree_member(reader->tree, 0, "requirements");
    for (size_t i = 0U; i < set->requirement_count; ++i) {
        int node = item_at(reader->tree, array, i);
        requirements->digests[i] = cp_ref_digest(reader->tree, node, NULL);
        add_resolutions(reader, set->requirements[i].id,
                        &requirements->digests[i]);
    }
    return true;
}

static bool read_requirement(const Loader *l, int object, const char *key,
                             int *out)
{
    char id[CP_REQ_ID_CAP];
    const CpRefField field = {key, id, sizeof id, false};
    if (!cp_ref_text(l->reader, object, &field)) {
        return false;
    }
    const CpRequirementSet *set = &l->requirements->document.requirements;
    for (size_t i = 0U; i < set->requirement_count; ++i) {
        if (cp_text_is(set->requirements[i].id, id)) {
            *out = (int)i;
            return true;
        }
    }
    return fail_member(l, object, key, "unknown_requirement");
}

static void add_point(CpRefPoints *points, const CpQuantity *quantity)
{
    if (points->count < (size_t)CP_REF_MAX_POINTS) {
        points->items[points->count] = *quantity;
        points->count++;
    }
}

static void add_condition(CpRefPoints *points, const CpOperatingCase *point,
                          const char *condition)
{
    for (size_t i = 0U; i < point->condition_count; ++i) {
        const CpCondition *item = &point->conditions[i];
        if (item->kind == CP_CONDITION_QUANTITY
            && cp_text_is(item->name, condition)) {
            add_point(points, &item->min);
            add_point(points, &item->max);
        }
    }
}

void cp_ref_requirement_points(const CpRequirement *requirement,
                               const char *condition, CpRefPoints *points)
{
    points->count = 0U;
    points->complete = true;
    if (condition[0] == '\0') {
        if (requirement->limits.has_min) {
            add_point(points, &requirement->limits.min);
        }
        if (requirement->limits.has_max) {
            add_point(points, &requirement->limits.max);
        }
        return;
    }
    for (size_t i = 0U; i < requirement->case_count; ++i) {
        size_t before = points->count;
        add_condition(points, &requirement->cases[i], condition);
        points->complete = (bool)(points->complete && points->count > before);
    }
}

/* The requirement must have the condition, in the dimension of the value. */
static bool check_points(const Loader *l, int object, int requirement, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *condition, const CpRefUnit *value)
{
    CpRefPoints points;
    cp_ref_requirement_points(
        &l->requirements->document.requirements.requirements[requirement],
        condition, &points);
    if (points.count == 0U) {
        return fail_member(l, object, "condition", "unknown_condition");
    }
    for (size_t i = 0U; i < points.count; ++i) {
        const CpRefUnit *unit =
            cp_ref_unit_find(cp_unit_name(points.items[i].unit));
        if (unit == NULL
            || !cp_ref_dims_equal(&unit->dims, &value->dims)) {
            return fail_member(l, object, condition[0] == '\0' ? "requirement"
                                                         : "condition",
                               "unit_mismatch");
        }
    }
    return true;
}

/* Each value states where it comes from: a requirement or a source. */
static bool read_origin(const Loader *l, int object, CpRefInput *input)
{
    const CpRefField source = {"source", input->source, sizeof input->source,
                               true};
    const CpRefField condition = {"condition", input->condition,
                                  sizeof input->condition, true};
    bool linked = (bool)(member(l, object, "requirement") >= 0);
    input->requirement = CP_REF_NONE;
    if (!cp_ref_text(l->reader, object, &source)
        || !cp_ref_text(l->reader, object, &condition)) {
        return false;
    }
    if (linked == (bool)(input->source[0] != '\0')) {
        return cp_ref_fail(l->reader, object,
                           linked ? "contradictory_origin" : "missing_origin");
    }
    if (!linked) {
        return input->condition[0] == '\0'
                   ? true
                   : fail_member(l, object, "condition", "missing_origin");
    }
    if (!read_requirement(l, object, "requirement", &input->requirement)) {
        return false;
    }
    cp_ref_digest_add(&input->digest,
                      l->requirements->digests[input->requirement]);
    return check_points(l, object, input->requirement, input->condition,
                        input->unit);
}

static bool read_range(const Loader *l, int object, int64_t bounds[2])
{
    bool single = false;
    if (!cp_ref_micro(l->reader, object, "value", &bounds[0], &single)) {
        return false;
    }
    if (single) {
        bounds[1] = bounds[0];
        return member(l, object, "min") < 0 && member(l, object, "max") < 0
                   ? true
                   : fail_member(l, object, "value", "contradictory_range");
    }
    if (!cp_ref_micro(l->reader, object, "min", &bounds[0], NULL)
        || !cp_ref_micro(l->reader, object, "max", &bounds[1], NULL)) {
        return false;
    }
    return bounds[0] <= bounds[1]
               ? true : cp_ref_fail(l->reader, object, "contradictory_range");
}

static bool read_input(const Loader *l, int object, size_t position) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char *const keys[] = {"name", "value", "min", "max", "unit",
                                       "requirement", "condition", "source"};
    CpRefInput *input = &l->instance->inputs[position];
    input->position = position;
    input->digest = cp_ref_digest(l->reader->tree, object, NULL);
    if (!cp_ref_keys(l->reader, object, keys, 8U)
        || !read_name(l, object, "name", CP_REF_PARAMETER, &input->element)
        || !cp_ref_unit(l->reader, object, &input->unit)
        || !read_range(l, object, input->bounds)
        || !read_origin(l, object, input)) {
        return false;
    }
    for (size_t i = 0U; i < position; ++i) {
        if (l->instance->inputs[i].element == input->element) {
            return fail_member(l, object, "name", "duplicate_item");
        }
    }
    const CpRefElement *element = &l->pattern->elements[input->element];
    if (!cp_ref_dims_equal(&element->unit->dims, &input->unit->dims)) {
        return fail_member(l, object, "unit", "unit_mismatch");
    }
    l->instance->input_count++;
    return true;
}

/* A part without a value, for example a regulator, has no unit. */
static bool read_part_value(const Loader *l, int object, CpRefPartUse *use)
{
    const int64_t whole = 100000000;
    const CpRefUnit *unit = l->pattern->elements[use->element].unit;
    if (!cp_ref_micro(l->reader, object, "value", &use->value,
                      &use->has_value)) {
        return false;
    }
    if (!use->has_value) {
        return member(l, object, "unit") < 0
                       && member(l, object, "tolerance_percent") < 0
                   ? true : cp_ref_fail(l->reader, object, "missing_field");
    }
    if (unit == NULL) {
        return fail_member(l, object, "value", "unexpected_value");
    }
    if (use->value <= 0) {
        return fail_member(l, object, "value", "invalid_value");
    }
    if (!cp_ref_unit(l->reader, object, &use->unit)
        || !cp_ref_micro(l->reader, object, "tolerance_percent",
                         &use->tolerance, NULL)) {
        return false;
    }
    if (!cp_ref_dims_equal(&unit->dims, &use->unit->dims)) {
        return fail_member(l, object, "unit", "unit_mismatch");
    }
    return use->tolerance >= 0 && use->tolerance < whole
               ? true
               : fail_member(l, object, "tolerance_percent", "invalid_value");
}

/* A part that is not fitted has a reason and no other member. */
static bool read_unfitted(const Loader *l, int object, CpRefPartUse *use)
{
    static const char *const keys[] = {"part", "fitted", "reason"};
    const CpRefField reason = {"reason", use->reason, sizeof use->reason,
                               false};
    return (bool)(cp_ref_keys(l->reader, object, keys, 3U)
                  && cp_ref_text(l->reader, object, &reason));
}

static bool read_part(const Loader *l, int object, size_t position) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char *const keys[] = {"part", "fitted", "record", "value",
                                       "unit", "tolerance_percent"};
    CpRefPartUse *use = &l->instance->parts[position];
    const CpRefField record = {"record", use->record, sizeof use->record,
                               false};
    use->position = position;
    use->digest = cp_ref_digest(l->reader->tree, object, NULL);
    use->fitted = true;
    if (member(l, object, "fitted") >= 0
        && !cp_ref_bool(l->reader, object, "fitted", &use->fitted)) {
        return false;
    }
    if (use->fitted ? !cp_ref_keys(l->reader, object, keys, 6U)
                    : !read_unfitted(l, object, use)) {
        return false;
    }
    if (!read_name(l, object, "part", CP_REF_PART, &use->element)) {
        return false;
    }
    for (size_t i = 0U; i < position; ++i) {
        if (l->instance->parts[i].element == use->element) {
            return fail_member(l, object, "part", "duplicate_item");
        }
    }
    l->instance->part_count++;
    return use->fitted ? (bool)(read_file_name(l->reader, object, &record)
                                && read_part_value(l, object, use))
                       : true;
}

/* A net name of the design. The character / is for the nets of an instance. */
static bool net_ok(const char *net)
{
    for (size_t i = 0U; net[i] != '\0'; ++i) {
        if (net[i] == ' ' || net[i] == '/') {
            return false;
        }
    }
    return true;
}

static bool read_connection(const Loader *l, int object, size_t position) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char *const keys[] = {"port", "net"};
    CpRefConnection *connection = &l->instance->connections[position];
    const CpRefField net = {"net", connection->net, sizeof connection->net,
                            false};
    connection->digest = cp_ref_digest(l->reader->tree, object, NULL);
    if (!cp_ref_keys(l->reader, object, keys, 2U)
        || !read_name(l, object, "port", CP_REF_PORT, &connection->element)
        || !cp_ref_text(l->reader, object, &net)) {
        return false;
    }
    if (!net_ok(connection->net)) {
        return fail_member(l, object, "net", "invalid_value");
    }
    for (size_t i = 0U; i < position; ++i) {
        if (l->instance->connections[i].element == connection->element) {
            return fail_member(l, object, "port", "duplicate_item");
        }
    }
    l->instance->connection_count++;
    return true;
}

static bool read_edit_net(const Loader *l, int object, CpRefEdit *edit)
{
    int index = member(l, object, "net");
    const CpJsonNode *node = cp_json_tree_node(l->reader->tree, index);
    edit->node = CP_REF_NONE;
    if (node != NULL && node->kind == CP_JSON_TOKEN_NULL) {
        return true;
    }
    char id[CP_REF_ID_CAP];
    const CpRefField field = {"net", id, sizeof id, false};
    if (!cp_ref_id(l->reader, object, &field)) {
        return false;
    }
    edit->node = cp_ref_find(l->pattern, id);
    return edit->node >= 0
                   && l->pattern->elements[edit->node].kind <= CP_REF_NET
               ? true : cp_ref_fail(l->reader, index, "unknown_net");
}

static bool read_edit(const Loader *l, int object, size_t position) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char *const keys[] = {"part", "pin", "net", "reason"};
    CpRefEdit *edit = &l->instance->edits[position];
    char number[CP_PART_NUMBER_CAP];
    const CpRefField fields[] = {
        {"pin", number, sizeof number, false},
        {"reason", edit->reason, sizeof edit->reason, false}};
    edit->digest = cp_ref_digest(l->reader->tree, object, NULL);
    if (!cp_ref_keys(l->reader, object, keys, 4U)
        || !read_name(l, object, "part", CP_REF_PART, &edit->element)
        || !cp_ref_texts(l->reader, object, fields, 2U)
        || !read_edit_net(l, object, edit)) {
        return false;
    }
    const CpRefElement *part = &l->pattern->elements[edit->element];
    size_t end = part->first + part->count;
    edit->pin = part->first;
    while (edit->pin < end
           && !cp_text_is(l->pattern->pins[edit->pin].number, number)) {
        edit->pin++;
    }
    if (edit->pin == end) {
        return fail_member(l, object, "pin", "unknown_item");
    }
    for (size_t i = 0U; i < position; ++i) {
        if (l->instance->edits[i].pin == edit->pin) {
            return fail_member(l, object, "pin", "duplicate_item");
        }
    }
    if (l->pattern->pins[edit->pin].node == edit->node) {
        return fail_member(l, object, "net", "unused_edit");
    }
    l->instance->edit_count++;
    return true;
}

static bool read_link_checks(const Loader *l, int object, CpRefLink *link)
{
    const CpRefArray rule = {"verification", 0U, (size_t)CP_REF_MAX_CHECKS};
    int array = CP_REF_NONE;
    if (!cp_ref_array(l->reader, object, &rule, &array)) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(l->reader->tree, array);
    int child = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count && child >= 0; ++i) {
        const CpJsonNode *item = cp_json_tree_node(l->reader->tree, child);
        int found = item->kind == CP_JSON_TOKEN_STRING
            ? cp_ref_find(l->pattern, cp_json_tree_text(l->reader->tree, child))
            : CP_REF_NONE;
        if (found < 0 || l->pattern->elements[found].kind != CP_REF_CHECK) {
            return cp_ref_fail(l->reader, child, "unknown_item");
        }
        if (cp_ref_set_has(&link->checks, (size_t)found)) {
            return cp_ref_fail(l->reader, child, "duplicate_item");
        }
        cp_ref_set_add(&link->checks, (size_t)found);
        child = item->next;
    }
    return true;
}

static bool read_link_result(const Loader *l, int object, CpRefLink *link)
{
    link->calculation = CP_REF_NONE;
    if (member(l, object, "calculation") < 0) {
        return cp_ref_set_empty(&link->checks)
                   ? cp_ref_fail(l->reader, object, "missing_verification")
                   : true;
    }
    if (!read_name(l, object, "calculation", CP_REF_CALCULATION,
                   &link->calculation)) {
        return false;
    }
    const CpRequirement *requirement =
        &l->requirements->document.requirements.requirements[link->requirement];
    const CpQuantity *bound = requirement->limits.has_min
                                  ? &requirement->limits.min
                                  : &requirement->limits.max;
    const CpRefUnit *unit = cp_ref_unit_find(cp_unit_name(bound->unit));
    const CpRefElement *element = &l->pattern->elements[link->calculation];
    return unit != NULL && cp_ref_dims_equal(&unit->dims, &element->unit->dims)
               ? true : fail_member(l, object, "calculation", "unit_mismatch");
}

static bool read_cover(const Loader *l, int object, CpRefLink *link)
{
    static const char *const keys[] = {"condition", "parameter"};
    CpRefCover *cover = &link->covers[link->cover_count];
    const CpRefField name = {"condition", cover->condition,
                             sizeof cover->condition, false};
    if (!cp_ref_keys(l->reader, object, keys, 2U)
        || !cp_ref_text(l->reader, object, &name)
        || !read_name(l, object, "parameter", CP_REF_PARAMETER,
                      &cover->element)) {
        return false;
    }
    for (size_t i = 0U; i < link->cover_count; ++i) {
        if (cp_text_is(link->covers[i].condition, cover->condition)) {
            return fail_member(l, object, "condition", "duplicate_item");
        }
    }
    link->cover_count++;
    return check_points(l, object, link->requirement, cover->condition,
                        l->pattern->elements[cover->element].unit);
}

/* The conditions belong to the comparison, so they need a calculation. */
static bool read_covers(const Loader *l, int object, CpRefLink *link)
{
    const CpRefArray rule = {"conditions", 0U, (size_t)CP_REF_MAX_PARAMETERS};
    int array = CP_REF_NONE;
    if (!cp_ref_array(l->reader, object, &rule, &array)) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(l->reader->tree, array);
    if (node != NULL && link->calculation < 0) {
        return cp_ref_fail(l->reader, array, "unexpected_value");
    }
    int child = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count && child >= 0; ++i) {
        if (!read_cover(l, child, link)) {
            return false;
        }
        child = cp_json_tree_node(l->reader->tree, child)->next;
    }
    return true;
}

static bool read_link(const Loader *l, int object, size_t position) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char *const keys[] = {"id", "calculation", "conditions",
                                       "verification"};
    CpRefLink *link = &l->instance->links[position];
    link->position = position;
    link->digest = cp_ref_digest(l->reader->tree, object, NULL);
    if (!cp_ref_keys(l->reader, object, keys, 4U)
        || !read_requirement(l, object, "id", &link->requirement)
        || !read_link_checks(l, object, link)
        || !read_link_result(l, object, link)
        || !read_covers(l, object, link)) {
        return false;
    }
    for (size_t i = 0U; i < position; ++i) {
        if (l->instance->links[i].requirement == link->requirement) {
            return fail_member(l, object, "id", "duplicate_item");
        }
    }
    cp_ref_digest_add(&link->digest,
                      l->requirements->digests[link->requirement]);
    l->instance->link_count++;
    return true;
}

static bool read_item(const Loader *l, int object, List list, size_t position) // NOLINT(bugprone-easily-swappable-parameters)
{
    switch (list) {
    case LIST_PARAMETERS:
        return read_input(l, object, position);
    case LIST_PARTS:
        return read_part(l, object, position);
    case LIST_CONNECTIONS:
        return read_connection(l, object, position);
    case LIST_EDITS:
        return read_edit(l, object, position);
    case LIST_LINKS:
        return read_link(l, object, position);
    case LIST_COUNT:
    default:
        return false;
    }
}

static bool read_list(const Loader *l, int instance, const CpRefArray *rule,
                      List list)
{
    int array = CP_REF_NONE;
    if (!cp_ref_array(l->reader, instance, rule, &array)) {
        return false;
    }
    const CpJsonNode *node = cp_json_tree_node(l->reader->tree, array);
    int child = node == NULL ? CP_JSON_TREE_NONE : node->first;
    for (size_t i = 0U; node != NULL && i < node->count && child >= 0; ++i) {
        if (!read_item(l, child, list, i)) {
            return false;
        }
        child = cp_json_tree_node(l->reader->tree, child)->next;
    }
    return true;
}

/* An omitted value or part is not an error of the file. The check reports it
 * by name. */
bool cp_ref_instance_read(const CpRefReader *reader, size_t index,
                          const CpRefContext *context, CpRefInstance *instance)
{
    static const char *const keys[] = {"id", "circuit", "parameters", "parts",
        "connections", "edits", "requirements"};
    static const CpRefArray rules[LIST_COUNT] = {
        {"parameters", 0U, CP_REF_MAX_PARAMETERS},
        {"parts", 0U, CP_REF_MAX_PARTS},
        {"connections", 0U, CP_REF_MAX_PORTS},
        {"edits", 0U, CP_REF_MAX_EDITS},
        {"requirements", 0U, CP_REF_MAX_LINKS}};
    const Loader l = {reader, &context->patterns[instance->pattern],
                      context->requirements, instance};
    int node = instance_node(reader, index);
    if (!cp_ref_keys(reader, node, keys, sizeof keys / sizeof keys[0])) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)LIST_COUNT; ++i) {
        if (!read_list(&l, node, &rules[i], (List)i)) {
            return false;
        }
    }
    return true;
}
