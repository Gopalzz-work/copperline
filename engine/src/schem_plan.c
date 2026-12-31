#include "schem_plan.h"
#include "schem_values.h"
#include "status.h"
#include "text.h"

typedef struct {
    const CpJsonTree *tree;
    CpSchemPlan *plan;
    CpPlanError *error;
} Loader;

typedef struct {
    const char *key;
    char *out;
    size_t cap;
    bool optional;
} TextField;

#define COUNT_OF(items) (sizeof(items) / sizeof((items)[0]))

static bool fail(const Loader *l, int node, const char *reason)
{
    if (l->error->reason[0] == '\0') {
        CpText text;
        cp_text_init(&text, l->error->reason, sizeof l->error->reason);
        cp_text_add(&text, reason);
        cp_json_tree_path(l->tree, node, l->error->path,
                          sizeof l->error->path);
    }
    return false;
}

static const CpJsonNode *of_kind(const Loader *l, int node, // NOLINT(bugprone-easily-swappable-parameters)
                                 CpJsonTokenKind kind)
{
    const CpJsonNode *found = cp_json_tree_node(l->tree, node);
    return found != NULL && found->kind == kind ? found : NULL;
}

static bool known(const Loader *l, int object, const char *const *keys,
                  size_t count)
{
    const CpJsonNode *node = of_kind(l, object, CP_JSON_TOKEN_OBJECT_BEGIN);
    if (node == NULL) {
        return fail(l, object, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        const char *key = cp_json_tree_key(l->tree, child);
        bool found = false;
        for (size_t k = 0U; k < count && !found; ++k) {
            found = cp_text_is(key, keys[k]);
        }
        if (!found) {
            return fail(l, child, "unsupported_field");
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

static bool copy_plain(const Loader *l, int node, char *out, size_t cap)
{
    if (of_kind(l, node, CP_JSON_TOKEN_STRING) == NULL) {
        return fail(l, node, "malformed_field");
    }
    const char *text = cp_json_tree_text(l->tree, node);
    if (text[0] == '\0') {
        return fail(l, node, "invalid_value");
    }
    return cp_copy(out, cap, text) ? true : fail(l, node, "limit_exceeded");
}

/* Text that can become text of a KiCad file. */
static bool copy_text(const Loader *l, int node, char *out, size_t cap)
{
    if (of_kind(l, node, CP_JSON_TOKEN_STRING) != NULL
        && cp_schem_text_problem(cp_json_tree_text(l->tree, node)) != NULL) {
        return fail(l, node, "unsupported_text");
    }
    return copy_plain(l, node, out, cap);
}

static bool read_texts(const Loader *l, int object, const TextField *fields,
                       size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        int node = cp_json_tree_member(l->tree, object, fields[i].key);
        if (node < 0 && fields[i].optional) {
            continue;
        }
        if (node < 0) {
            return fail(l, object, "missing_field");
        }
        if (!copy_text(l, node, fields[i].out, fields[i].cap)) {
            return false;
        }
    }
    return true;
}

/* A path stays below the directory of the plan. */
static bool check_path(const Loader *l, int object, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *path)
{
    if (path[0] == '\0' || cp_is_relative_name(path)) {
        return true;
    }
    return fail(l, cp_json_tree_member(l->tree, object, key), "invalid_path");
}

typedef bool (*ReadItem)(const Loader *l, int node);

static bool read_items(const Loader *l, int object, const char *key,
                       ReadItem read)
{
    int array = cp_json_tree_member(l->tree, object, key);
    const CpJsonNode *node = of_kind(l, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (array < 0) {
        return true;
    }
    if (node == NULL) {
        return fail(l, array, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read(l, child)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

static bool read_part(const Loader *l, int node)
{
    static const char *const keys[] = {"id", "record", "reviewed"};
    CpSchemPlan *plan = l->plan;
    if (plan->part_count >= (size_t)CP_PLAN_MAX_PARTS) {
        return fail(l, node, "limit_exceeded");
    }
    CpPlanPart *part = &plan->parts[plan->part_count];
    const TextField fields[] = {
        {"id", part->id, sizeof part->id, false},
        {"record", part->record, sizeof part->record, false},
        {"reviewed", part->reviewed, sizeof part->reviewed, true}};
    if (!known(l, node, keys, COUNT_OF(keys))
        || !read_texts(l, node, fields, COUNT_OF(fields))
        || !check_path(l, node, "record", part->record)
        || !check_path(l, node, "reviewed", part->reviewed)) {
        return false;
    }
    if (cp_schem_plan_part(plan, part->id) < plan->part_count) {
        return fail(l, node, "duplicate_part");
    }
    plan->part_count++;
    return true;
}

static bool read_fitted(const Loader *l, int object, bool *out)
{
    int node = cp_json_tree_member(l->tree, object, "fitted");
    if (node < 0) {
        return fail(l, object, "missing_field");
    }
    *out = (bool)(of_kind(l, node, CP_JSON_TOKEN_TRUE) != NULL);
    return *out || of_kind(l, node, CP_JSON_TOKEN_FALSE) != NULL
        ? true : fail(l, node, "malformed_field");
}

/* KiCad needs letters and then a number, without a zero at the start. */
static bool reference_ok(const char *text)
{
    size_t i = 0U;
    while ((text[i] >= 'A' && text[i] <= 'Z')
           || (text[i] >= 'a' && text[i] <= 'z') || text[i] == '_') {
        i++;
    }
    if (i == 0U || text[i] < '1' || text[i] > '9') {
        return false;
    }
    while (text[i] >= '0' && text[i] <= '9') {
        i++;
    }
    return (bool)(text[i] == '\0');
}

/* The field of an override, or the count for a field that is not compared. */
static CpCircuitField override_field(const char *name)
{
    for (int i = 0; i < CP_CIRCUIT_FIELD_COUNT; ++i) {
        CpCircuitField field = (CpCircuitField)i;
        if (cp_schem_field_compared(field)
            && cp_text_is(cp_circuit_field_name(field), name)) {
            return field;
        }
    }
    return CP_CIRCUIT_FIELD_COUNT;
}

static bool read_override(const Loader *l, int node)
{
    static const char *const keys[] = {"field", "circuit", "reason"};
    CpSchemPlan *plan = l->plan;
    char name[CP_NAME_CAP] = {0};
    if (plan->override_count >= (size_t)CP_PLAN_MAX_OVERRIDES) {
        return fail(l, node, "limit_exceeded");
    }
    CpPlanOverride *item = &plan->overrides[plan->override_count];
    const TextField fields[] = {
        {"field", name, sizeof name, false},
        {"reason", item->reason, sizeof item->reason, false}};
    if (!known(l, node, keys, COUNT_OF(keys))
        || !read_texts(l, node, fields, COUNT_OF(fields))) {
        return false;
    }
    /* The text of the circuit does not go to a KiCad file. */
    int stated = cp_json_tree_member(l->tree, node, "circuit");
    if (stated < 0) {
        return fail(l, node, "missing_field");
    }
    if (!copy_plain(l, stated, item->circuit, sizeof item->circuit)) {
        return false;
    }
    item->field = override_field(name);
    if (item->field == CP_CIRCUIT_FIELD_COUNT) {
        return fail(l, cp_json_tree_member(l->tree, node, "field"),
                    "unsupported_override");
    }
    for (size_t i = plan->components[plan->component_count].override_start;
         i < plan->override_count; ++i) {
        if (plan->overrides[i].field == item->field) {
            return fail(l, node, "duplicate_override");
        }
    }
    plan->override_count++;
    return true;
}

static bool read_component(const Loader *l, int node)
{
    static const char *const keys[] = {"component", "part", "reference",
                                       "value", "fitted", "overrides"};
    CpSchemPlan *plan = l->plan;
    if (plan->component_count >= (size_t)CP_CIRCUIT_MAX_COMPONENTS) {
        return fail(l, node, "limit_exceeded");
    }
    CpPlanComponent *c = &plan->components[plan->component_count];
    const TextField fields[] = {
        {"component", c->component, sizeof c->component, false},
        {"part", c->part, sizeof c->part, false},
        {"reference", c->reference, sizeof c->reference, true},
        {"value", c->value, sizeof c->value, true}};
    c->override_start = plan->override_count;
    if (!known(l, node, keys, COUNT_OF(keys))
        || !read_texts(l, node, fields, COUNT_OF(fields))
        || !read_fitted(l, node, &c->fitted)
        || !read_items(l, node, "overrides", read_override)) {
        return false;
    }
    c->override_count = plan->override_count - c->override_start;
    if (c->reference[0] != '\0' && !reference_ok(c->reference)) {
        return fail(l, cp_json_tree_member(l->tree, node, "reference"),
                    "invalid_reference");
    }
    if (cp_schem_plan_part(plan, c->part) >= plan->part_count) {
        return fail(l, cp_json_tree_member(l->tree, node, "part"),
                    "unknown_part");
    }
    if (cp_schem_plan_component(plan, c->component) < plan->component_count) {
        return fail(l, node, "duplicate_component");
    }
    plan->component_count++;
    return true;
}

static bool read_instance(const Loader *l, int node)
{
    CpSchemPlan *plan = l->plan;
    if (plan->instance_count >= (size_t)CP_PLAN_MAX_INSTANCES) {
        return fail(l, node, "limit_exceeded");
    }
    char *path = plan->instances[plan->instance_count];
    if (!copy_text(l, node, path, sizeof plan->instances[0])) {
        return false;
    }
    if (path[0] != '/' || path[1] == '\0') {
        return fail(l, node, "invalid_value");
    }
    for (size_t i = 0U; i < plan->instance_count; ++i) {
        if (cp_text_is(plan->instances[i], path)) {
            return fail(l, node, "duplicate_instance");
        }
    }
    plan->instance_count++;
    return true;
}

/* An integer from 1 to 9999, or a text such as "A1". */
static bool read_pin(const Loader *l, int object,
                     char out[CP_CIRCUIT_PIN_TEXT_CAP])
{
    int node = cp_json_tree_member(l->tree, object, "pin");
    if (node < 0) {
        return fail(l, object, "missing_field");
    }
    const char *text = cp_json_tree_text(l->tree, node);
    if (of_kind(l, node, CP_JSON_TOKEN_NUMBER) != NULL) {
        bool good = (bool)(text[0] != '0');
        for (size_t i = 0U; text[i] != '\0'; ++i) {
            good = (bool)(good && text[i] >= '0' && text[i] <= '9' && i < 4U);
        }
        if (!good) {
            return fail(l, node, "invalid_value");
        }
    } else if (of_kind(l, node, CP_JSON_TOKEN_STRING) == NULL) {
        return fail(l, node, "malformed_field");
    } else if (!cp_text_is_pin_number(text)) {
        return fail(l, node, "invalid_value");
    }
    return cp_copy(out, CP_CIRCUIT_PIN_TEXT_CAP, text)
        ? true : fail(l, node, "limit_exceeded");
}

static bool read_label(const Loader *l, int node)
{
    static const char *const keys[] = {"name", "component", "pin"};
    CpSchemPlan *plan = l->plan;
    if (plan->label_count >= (size_t)CP_PLAN_MAX_LABELS) {
        return fail(l, node, "limit_exceeded");
    }
    CpPlanLabel *label = &plan->labels[plan->label_count];
    const TextField fields[] = {
        {"name", label->name, sizeof label->name, false},
        {"component", label->component, sizeof label->component, false}};
    if (!known(l, node, keys, COUNT_OF(keys))
        || !read_texts(l, node, fields, COUNT_OF(fields))
        || !read_pin(l, node, label->pin)) {
        return false;
    }
    if (cp_schem_net_problem(label->name) != NULL) {
        return fail(l, node, "unsupported_text");
    }
    plan->label_count++;
    return true;
}

static bool read_sheet(const Loader *l, int node)
{
    static const char *const keys[] = {"file", "title", "instances", "labels"};
    CpSchemPlan *plan = l->plan;
    if (plan->sheet_count >= (size_t)CP_PLAN_MAX_SHEETS) {
        return fail(l, node, "limit_exceeded");
    }
    CpPlanSheet *sheet = &plan->sheets[plan->sheet_count];
    const TextField fields[] = {
        {"file", sheet->file, sizeof sheet->file, false},
        {"title", sheet->title, sizeof sheet->title, true}};
    sheet->instance_start = plan->instance_count;
    sheet->label_start = plan->label_count;
    if (!known(l, node, keys, COUNT_OF(keys))
        || !read_texts(l, node, fields, COUNT_OF(fields))
        || !read_items(l, node, "instances", read_instance)
        || !read_items(l, node, "labels", read_label)) {
        return false;
    }
    sheet->instance_count = plan->instance_count - sheet->instance_start;
    sheet->label_count = plan->label_count - sheet->label_start;
    if (sheet->instance_count == 0U) {
        return fail(l, node, "missing_field");
    }
    if (!cp_schem_stem_ok(sheet->file)) {
        return fail(l, cp_json_tree_member(l->tree, node, "file"),
                    "invalid_file_name");
    }
    plan->sheet_count++;
    return true;
}

static bool read_no_connect(const Loader *l, int node)
{
    CpSchemPlan *plan = l->plan;
    if (plan->no_connect_count >= (size_t)CP_CIRCUIT_MAX_PINS) {
        return fail(l, node, "limit_exceeded");
    }
    if (!copy_text(l, node, plan->no_connects[plan->no_connect_count],
                   sizeof plan->no_connects[0])) {
        return false;
    }
    plan->no_connect_count++;
    return true;
}

static bool read_power_flag(const Loader *l, int node)
{
    CpSchemPlan *plan = l->plan;
    if (plan->power_flag_count >= (size_t)CP_CIRCUIT_MAX_NETS) {
        return fail(l, node, "limit_exceeded");
    }
    if (!copy_text(l, node, plan->power_flags[plan->power_flag_count],
                   sizeof plan->power_flags[0])) {
        return false;
    }
    plan->power_flag_count++;
    return true;
}

/* Layouts */

static bool read_member(const Loader *l, int node)
{
    CpSchemPlan *plan = l->plan;
    if (plan->member_count >= (size_t)CP_CIRCUIT_MAX_COMPONENTS) {
        return fail(l, node, "limit_exceeded");
    }
    if (!copy_text(l, node, plan->members[plan->member_count],
                   sizeof plan->members[0])) {
        return false;
    }
    plan->member_count++;
    return true;
}

static bool read_group(const Loader *l, int node)
{
    static const char *const keys[] = {"heading", "components"};
    CpSchemPlan *plan = l->plan;
    if (plan->group_count >= (size_t)CP_PLAN_MAX_GROUPS) {
        return fail(l, node, "limit_exceeded");
    }
    CpPlanGroup *group = &plan->groups[plan->group_count];
    const TextField fields[] = {
        {"heading", group->heading, sizeof group->heading, false}};
    group->member_start = plan->member_count;
    if (!known(l, node, keys, COUNT_OF(keys))
        || !read_texts(l, node, fields, COUNT_OF(fields))
        || !read_items(l, node, "components", read_member)) {
        return false;
    }
    group->member_count = plan->member_count - group->member_start;
    plan->group_count++;
    return group->member_count > 0U ? true : fail(l, node, "missing_field");
}

static bool read_note(const Loader *l, int node)
{
    static const char *const keys[] = {"text", "source"};
    CpSchemPlan *plan = l->plan;
    const size_t start = plan->layouts[plan->layout_count].note_start;
    if (plan->note_count >= (size_t)CP_PLAN_MAX_NOTES
        || plan->note_count - start >= (size_t)CP_PLAN_MAX_SHEET_NOTES) {
        return fail(l, node, "limit_exceeded");
    }
    CpPlanNote *note = &plan->notes[plan->note_count];
    const TextField fields[] = {
        {"text", note->text, sizeof note->text, false},
        {"source", note->source, sizeof note->source, true}};
    if (!known(l, node, keys, COUNT_OF(keys))
        || !read_texts(l, node, fields, COUNT_OF(fields))) {
        return false;
    }
    plan->note_count++;
    return true;
}

static bool read_style(const Loader *l, int object, CpLayoutStyle *out)
{
    static const char *const names[] = {"simple", "overview", "detail"};
    int node = cp_json_tree_member(l->tree, object, "style");
    if (node < 0) {
        return fail(l, object, "missing_field");
    }
    if (of_kind(l, node, CP_JSON_TOKEN_STRING) == NULL) {
        return fail(l, node, "malformed_field");
    }
    for (size_t i = 0U; i < COUNT_OF(names); ++i) {
        if (cp_text_is(cp_json_tree_text(l->tree, node), names[i])) {
            *out = (CpLayoutStyle)i;
            return true;
        }
    }
    return fail(l, node, "invalid_value");
}

static bool paper_ok(const char *paper)
{
    return (bool)(paper[0] == '\0'
                  || (paper[0] == 'A' && paper[1] >= '0' && paper[1] <= '4'
                      && paper[2] == '\0'));
}

static bool read_layout(const Loader *l, int node)
{
    static const char *const keys[] = {"sheet", "style", "paper", "groups",
                                       "notes"};
    CpSchemPlan *plan = l->plan;
    if (plan->layout_count >= (size_t)CP_PLAN_MAX_LAYOUTS) {
        return fail(l, node, "limit_exceeded");
    }
    CpPlanLayout *layout = &plan->layouts[plan->layout_count];
    const TextField fields[] = {
        {"sheet", layout->sheet, sizeof layout->sheet, false},
        {"paper", layout->paper, sizeof layout->paper, true}};
    layout->group_start = plan->group_count;
    layout->note_start = plan->note_count;
    if (!known(l, node, keys, COUNT_OF(keys))
        || !read_texts(l, node, fields, COUNT_OF(fields))
        || !read_style(l, node, &layout->style)
        || !read_items(l, node, "groups", read_group)
        || !read_items(l, node, "notes", read_note)) {
        return false;
    }
    if (!paper_ok(layout->paper)) {
        return fail(l, cp_json_tree_member(l->tree, node, "paper"),
                    "invalid_value");
    }
    for (size_t i = 0U; i < plan->layout_count; ++i) {
        if (cp_schem_same_name(plan->layouts[i].sheet, layout->sheet)) {
            return fail(l, node, "duplicate_layout");
        }
    }
    layout->group_count = plan->group_count - layout->group_start;
    layout->note_count = plan->note_count - layout->note_start;
    plan->layout_count++;
    return true;
}

/* A whole number from 1 through 999. */
static bool read_order(const Loader *l, int object, unsigned *out)
{
    int node = cp_json_tree_member(l->tree, object, "order");
    if (node < 0) {
        return true;
    }
    if (of_kind(l, node, CP_JSON_TOKEN_NUMBER) == NULL) {
        return fail(l, node, "malformed_field");
    }
    const char *text = cp_json_tree_text(l->tree, node);
    unsigned value = 0U;
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        if (text[i] < '0' || text[i] > '9' || i > 2U) {
            return fail(l, node, "invalid_value");
        }
        value = value * 10U + (unsigned)(text[i] - '0');
    }
    *out = value;
    return value > 0U ? true : fail(l, node, "invalid_value");
}

static bool read_block(const Loader *l, int node)
{
    static const char *const keys[] = {"instance", "role", "order"};
    CpPlanOverview *overview = &l->plan->overview;
    if (overview->block_count >= (size_t)CP_PLAN_MAX_INSTANCES) {
        return fail(l, node, "limit_exceeded");
    }
    CpPlanBlock *block = &overview->blocks[overview->block_count];
    const TextField fields[] = {
        {"instance", block->instance, sizeof block->instance, false},
        {"role", block->role, sizeof block->role, true}};
    if (!known(l, node, keys, COUNT_OF(keys))
        || !read_texts(l, node, fields, COUNT_OF(fields))
        || !read_order(l, node, &block->order)) {
        return false;
    }
    if (block->role[0] == '\0' && block->order == 0U) {
        return fail(l, node, "missing_field");
    }
    for (size_t i = 0U; i < overview->block_count; ++i) {
        if (cp_text_is(overview->blocks[i].instance, block->instance)) {
            return fail(l, node, "duplicate_instance");
        }
    }
    overview->block_count++;
    return true;
}

static bool read_overview(const Loader *l)
{
    static const char *const keys[] = {"controller", "blocks"};
    CpPlanOverview *overview = &l->plan->overview;
    const TextField fields[] = {{"controller", overview->controller,
                                 sizeof overview->controller, true}};
    int node = cp_json_tree_member(l->tree, 0, "overview");
    if (node < 0) {
        return true;
    }
    return (bool)(known(l, node, keys, COUNT_OF(keys))
                  && read_texts(l, node, fields, COUNT_OF(fields))
                  && read_items(l, node, "blocks", read_block));
}

static bool read_document(const Loader *l)
{
    static const char *const keys[] = {"schema", "project", "circuit",
        "revision", "parts", "components", "sheets", "no_connects",
        "power_flags", "layouts", "overview"};
    CpSchemPlan *plan = l->plan;
    char schema[40] = {0};
    const TextField fields[] = {
        {"schema", schema, sizeof schema, false},
        {"project", plan->project, sizeof plan->project, false},
        {"circuit", plan->circuit, sizeof plan->circuit, false},
        {"revision", plan->revision, sizeof plan->revision, true}};
    if (!known(l, 0, keys, COUNT_OF(keys))
        || !read_texts(l, 0, fields, 1U)) {
        return false;
    }
    if (!cp_text_is(schema, "copperline.schematic-plan.v1")) {
        return fail(l, cp_json_tree_member(l->tree, 0, "schema"),
                    "unsupported_schema");
    }
    if (!read_texts(l, 0, &fields[1], COUNT_OF(fields) - 1U)
        || !check_path(l, 0, "circuit", plan->circuit)) {
        return false;
    }
    if (!cp_schem_stem_ok(plan->project)) {
        return fail(l, cp_json_tree_member(l->tree, 0, "project"),
                    "invalid_file_name");
    }
    return (bool)(read_items(l, 0, "parts", read_part)
        && read_items(l, 0, "components", read_component)
        && read_items(l, 0, "sheets", read_sheet)
        && read_items(l, 0, "no_connects", read_no_connect)
        && read_items(l, 0, "power_flags", read_power_flag)
        && read_items(l, 0, "layouts", read_layout)
        && read_overview(l));
}

size_t cp_schem_plan_part(const CpSchemPlan *plan, const char *id)
{
    for (size_t i = 0U; i < plan->part_count; ++i) {
        if (cp_text_is(plan->parts[i].id, id)) {
            return i;
        }
    }
    return plan->part_count;
}

size_t cp_schem_plan_component(const CpSchemPlan *plan, const char *component)
{
    for (size_t i = 0U; i < plan->component_count; ++i) {
        if (cp_text_is(plan->components[i].component, component)) {
            return i;
        }
    }
    return plan->component_count;
}

bool cp_schem_plan_load(const char *text, size_t len, CpJsonTree *tree,
                        CpSchemPlan *plan, CpPlanError *error)
{
    if (text == NULL || tree == NULL || plan == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(plan, sizeof *plan);
    cp_zero_bytes(error, sizeof *error);
    const Loader loader = {tree, plan, error};
    CpJsonTreeStatus status = cp_json_tree_parse(tree, text, len);
    if (status != CP_JSON_TREE_OK) {
        return fail(&loader, tree->error_node < 0 ? 0 : tree->error_node,
            status == CP_JSON_TREE_LIMIT ? "limit_exceeded"
            : status == CP_JSON_TREE_DUPLICATE_KEY ? "duplicate_field"
                                                   : "invalid_json");
    }
    return read_document(&loader);
}
