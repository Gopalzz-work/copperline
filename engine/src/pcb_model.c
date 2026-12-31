#include "pcb_model.h"
#include "copperline/copperline.h"
#include "pcb_read.h"
#include "text.h"

/* The two input files. A member that the schema does not define is an error. */

enum {
    MICRO = 1000000,
    EXPONENT_MAX = 4000000,
    FACTOR_MAX = 1000000000,
    VIAS_MAX = 1000
};

#define COUNT_OF(items) (sizeof(items) / sizeof((items)[0]))

/* 1 mil is 25400 nm. */
static const int64_t square_mil = 645160000;
static const int64_t square_mm = 1000000000000;

/* Words */

static const char *const item_names[CP_PCB_ITEM_COUNT] = {"environment",
    "class", "width_method", "spacing_table", "obligation", "copper", "layer",
    "limit", "preference"};
static const char *const layer_names[] = {"", "outer", "inner", NULL};
static const char *const limit_names[] = {"", "track_width", "clearance",
    "hole_size", "via_diameter", "annular_width", "hole_to_hole",
    "hole_clearance", "edge_clearance", NULL};
static const char *const obligation_names[] = {"", "placement", "feedback",
    "return_path", "pair", "via", "test_access", NULL};
static const char *const means_names[] = {"", "checker", "human_review",
    "bench_test", NULL};
static const char *const quantity_names[CP_PCB_LIMIT_KINDS] = {"distance",
    "track_length", "skew", "via_count"};

const char *cp_pcb_item_name(CpPcbItemKind kind)
{
    return (size_t)kind < COUNT_OF(item_names) ? item_names[kind] : "";
}

const char *cp_pcb_layer_name(size_t layer)
{
    return layer < (size_t)CP_PCB_LAYER_COUNT ? layer_names[layer + 1U] : "";
}

const char *cp_pcb_limit_name(CpPcbLimitKind kind)
{
    return (size_t)kind < (size_t)CP_PCB_LIMIT_COUNT
        ? limit_names[(size_t)kind + 1U] : "";
}

const char *cp_pcb_obligation_name(CpPcbObligationKind kind)
{
    return (size_t)kind <= (size_t)CP_PCB_TEST_ACCESS
        ? obligation_names[kind] : "";
}

const char *cp_pcb_means_name(CpPcbMeans means)
{
    return (size_t)means <= (size_t)CP_PCB_BENCH ? means_names[means] : "";
}

const char *cp_pcb_quantity_name(CpPcbObligationLimit limit)
{
    return (size_t)limit < COUNT_OF(quantity_names) ? quantity_names[limit]
                                                    : "";
}

/* Environment */

static bool read_environment(const CpPcbLoader *l, int node)
{
    static const char *const keys[] = {"condition", "creepage",
        "clearance_table", "ambient", "evidence", "review"};
    static const char *const creepage[] = {"table", "not_applicable"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), 2U};
    const CpPcbShape choice = {creepage, COUNT_OF(creepage), 0U};
    CpPcbEnvironment *e = &l->model->environment;
    int distance = cp_pcb_member(l, node, "creepage");
    if (!cp_pcb_shape(l, node, &shape) || !cp_pcb_shape(l, distance, &choice)
        || !cp_pcb_item(l, node, CP_PCB_ITEM_ENVIRONMENT, "board", &e->item)
        || !cp_pcb_text(l, node, "condition", e->condition,
                        sizeof e->condition)
        || !cp_pcb_name(l, node, "clearance_table", e->clearance)
        || !cp_pcb_number(l, node, "ambient", CP_PCB_TEMPERATURE, &e->ambient)
        || !cp_pcb_name(l, distance, "table", e->creepage)
        || !cp_pcb_text(l, distance, "not_applicable", e->no_creepage,
                        sizeof e->no_creepage)) {
        return false;
    }
    if (e->condition[0] == '\0') {
        return cp_pcb_fail(l, node, "missing_field");
    }
    return (e->creepage[0] == '\0') != (e->no_creepage[0] == '\0')
        ? true : cp_pcb_fail(l, distance, "conflicting_fields");
}

/* Classes */

static bool read_bounds(const CpPcbLoader *l, int object, const char *key,
                        CpPcbBounds *out)
{
    static const char *const keys[] = {"preferred", "max", "unit"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), 0U};
    int node = cp_pcb_member(l, object, key);
    if (node < 0) {
        return true;
    }
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_quantity(l, node, "preferred", CP_PCB_LENGTH,
                            &out->preferred)
        || !cp_pcb_quantity(l, node, "max", CP_PCB_LENGTH, &out->max)) {
        return false;
    }
    out->has_preferred = (bool)(cp_pcb_member(l, node, "preferred") >= 0);
    out->has_max = (bool)(cp_pcb_member(l, node, "max") >= 0);
    return out->has_preferred || out->has_max
        ? true : cp_pcb_fail(l, node, "missing_field");
}

static bool read_layer_name(const CpPcbLoader *l, int node, void *context)
{
    CpPcbClass *c = context;
    const CpJsonNode *item = cp_json_tree_node(l->tree, node);
    for (size_t i = 0U; i < (size_t)CP_PCB_LAYER_COUNT; ++i) {
        if (item->kind == CP_JSON_TOKEN_STRING && !c->layers[i]
            && cp_text_is(cp_json_tree_text(l->tree, node),
                          cp_pcb_layer_name(i))) {
            c->layers[i] = true;
            return true;
        }
    }
    return cp_pcb_fail(l, node, "invalid_value");
}

static bool read_class_numbers(const CpPcbLoader *l, int node, CpPcbClass *c)
{
    if (!cp_pcb_number(l, node, "current", CP_PCB_CURRENT, &c->current)
        || !cp_pcb_number(l, node, "voltage", CP_PCB_VOLTAGE, &c->voltage)
        || !cp_pcb_number(l, node, "temperature_rise", CP_PCB_RISE, &c->rise)
        || !cp_pcb_number(l, node, "length", CP_PCB_LENGTH, &c->length)
        || !cp_pcb_number(l, node, "voltage_drop", CP_PCB_VOLTAGE, &c->drop)
        || !read_bounds(l, node, "width", &c->width)
        || !read_bounds(l, node, "clearance", &c->clearance)) {
        return false;
    }
    /* Only the drop budget can be not applicable. A current of zero is a
     * number with evidence. */
    const bool absent = (bool)(c->current.absent[0] != '\0'
        || c->voltage.absent[0] != '\0' || c->rise.absent[0] != '\0'
        || c->length.absent[0] != '\0');
    if (absent || (c->drop.has_high && c->drop.high <= 0)) {
        return cp_pcb_fail(l, node, "invalid_value");
    }
    return true;
}

static bool read_class(const CpPcbLoader *l, int node, void *context)
{
    static const char *const keys[] = {"id", "nets", "layers", "role",
        "voltage_reference", "current", "voltage", "temperature_rise", "length", "voltage_drop",
        "width", "clearance", "evidence", "review"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), 4U};
    CpPcbModel *m = l->model;
    (void)context;
    if (m->class_count >= (size_t)CP_PCB_MAX_CLASSES) {
        return cp_pcb_fail(l, node, "limit_exceeded");
    }
    CpPcbClass *c = &m->classes[m->class_count];
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_item(l, node, CP_PCB_ITEM_CLASS, NULL, &c->item)
        || !cp_pcb_name(l, node, "role", c->role)
        || !cp_pcb_token(l, node, "voltage_reference", c->reference,
                         sizeof c->reference)
        || !cp_pcb_nets(l, node, "nets", &c->nets)
        || !cp_pcb_each(l, cp_pcb_member(l, node, "layers"), read_layer_name,
                        c)
        || !read_class_numbers(l, node, c)) {
        return false;
    }
    if (c->role[0] == '\0' || (!c->layers[0] && !c->layers[1])) {
        return cp_pcb_fail(l, node, "missing_field");
    }
    m->class_count++;
    return true;
}

/* Methods */

static bool read_method_range(const CpPcbLoader *l, int object, CpPcbMethod *m)
{
    static const char *const keys[] = {"current_max", "rise_min", "rise_max",
                                       "width_max"};
    static const char *const values[] = {"value", "unit"};
    static const CpPcbQuantity kinds[] = {CP_PCB_CURRENT, CP_PCB_RISE,
                                          CP_PCB_RISE, CP_PCB_LENGTH};
    const CpPcbShape shape = {keys, COUNT_OF(keys), COUNT_OF(keys)};
    const CpPcbShape value = {values, COUNT_OF(values), COUNT_OF(values)};
    int64_t *const out[] = {&m->current_max, &m->rise_min, &m->rise_max,
                            &m->width_max};
    int node = cp_pcb_member(l, object, "valid");
    if (!cp_pcb_shape(l, node, &shape)) {
        return false;
    }
    for (size_t i = 0U; i < COUNT_OF(keys); ++i) {
        int at = cp_pcb_member(l, node, keys[i]);
        if (!cp_pcb_shape(l, at, &value)
            || !cp_pcb_quantity(l, at, "value", kinds[i], out[i])) {
            return false;
        }
        if (*out[i] <= 0) {
            return cp_pcb_fail(l, at, "invalid_value");
        }
    }
    return m->rise_min <= m->rise_max
        ? true : cp_pcb_fail(l, node, "contradictory_range");
}

static bool read_method(const CpPcbLoader *l, int node, void *context)
{
    static const char *const keys[] = {"id", "layer", "factor",
        "rise_exponent", "area_exponent", "area_unit", "valid", "evidence",
        "review"};
    static const char *const units[] = {"", "mil2", "mm2", NULL};
    const CpPcbShape shape = {keys, COUNT_OF(keys), 7U};
    CpPcbModel *m = l->model;
    unsigned layer = 0U;
    unsigned unit = 0U;
    (void)context;
    if (m->method_count >= (size_t)CP_PCB_MAX_METHODS) {
        return cp_pcb_fail(l, node, "limit_exceeded");
    }
    CpPcbMethod *item = &m->methods[m->method_count];
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_item(l, node, CP_PCB_ITEM_METHOD, NULL, &item->item)
        || !cp_pcb_word(l, node, "layer", layer_names, &layer)
        || !cp_pcb_word(l, node, "area_unit", units, &unit)
        || !cp_pcb_micro(l, node, "factor", &item->factor)
        || !cp_pcb_micro(l, node, "rise_exponent", &item->rise_exponent)
        || !cp_pcb_micro(l, node, "area_exponent", &item->area_exponent)
        || !read_method_range(l, node, item)) {
        return false;
    }
    item->layer = (int)layer - 1;
    item->area_unit = unit == 1U ? square_mil : square_mm;
    for (size_t i = 0U; i < m->method_count; ++i) {
        if (m->methods[i].layer == item->layer) {
            return cp_pcb_fail(l, node, "duplicate_layer");
        }
    }
    if (item->factor <= 0 || item->factor > (int64_t)FACTOR_MAX
        || item->rise_exponent <= 0
        || item->rise_exponent > (int64_t)EXPONENT_MAX
        || item->area_exponent < (int64_t)MICRO / 10
        || item->area_exponent > (int64_t)EXPONENT_MAX) {
        return cp_pcb_fail(l, node, "invalid_value");
    }
    m->method_count++;
    return true;
}

/* Tables */

static bool read_row(const CpPcbLoader *l, int node, void *context)
{
    static const char *const keys[] = {"up_to", "distance"};
    static const char *const values[] = {"value", "unit"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), COUNT_OF(keys)};
    const CpPcbShape value = {values, COUNT_OF(values), COUNT_OF(values)};
    CpRailSpan *span = context;
    CpPcbModel *m = l->model;
    if (m->row_count >= (size_t)CP_PCB_MAX_ROWS) {
        return cp_pcb_fail(l, node, "limit_exceeded");
    }
    CpPcbRow *row = &m->rows[m->row_count];
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_shape(l, cp_pcb_member(l, node, "up_to"), &value)
        || !cp_pcb_shape(l, cp_pcb_member(l, node, "distance"), &value)
        || !cp_pcb_quantity(l, cp_pcb_member(l, node, "up_to"), "value",
                            CP_PCB_VOLTAGE, &row->up_to)
        || !cp_pcb_quantity(l, cp_pcb_member(l, node, "distance"), "value",
                            CP_PCB_LENGTH, &row->distance)) {
        return false;
    }
    if (row->up_to <= 0
        || (span->count > 0U && (row->up_to <= row[-1].up_to
                                 || row->distance < row[-1].distance))) {
        return cp_pcb_fail(l, node, "rows_not_in_order");
    }
    m->row_count++;
    span->count++;
    return true;
}

static bool read_table(const CpPcbLoader *l, int node, void *context)
{
    static const char *const keys[] = {"id", "kind", "condition", "rows",
                                       "evidence", "review"};
    static const char *const kinds[] = {"", "clearance", "creepage", NULL};
    const CpPcbShape shape = {keys, COUNT_OF(keys), 4U};
    CpPcbModel *m = l->model;
    unsigned kind = 0U;
    (void)context;
    if (m->table_count >= (size_t)CP_PCB_MAX_TABLES) {
        return cp_pcb_fail(l, node, "limit_exceeded");
    }
    CpPcbTable *item = &m->tables[m->table_count];
    item->rows.start = m->row_count;
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_item(l, node, CP_PCB_ITEM_TABLE, NULL, &item->item)
        || !cp_pcb_word(l, node, "kind", kinds, &kind)
        || !cp_pcb_text(l, node, "condition", item->condition,
                        sizeof item->condition)
        || !cp_pcb_each(l, cp_pcb_member(l, node, "rows"), read_row,
                        &item->rows)) {
        return false;
    }
    item->kind = (CpPcbTableKind)kind;
    m->table_count++;
    return item->rows.count > 0U && item->condition[0] != '\0'
        ? true : cp_pcb_fail(l, node, "missing_field");
}

/* Obligations */

static bool read_pin(const CpPcbLoader *l, int node, void *context)
{
    static const char *const keys[] = {"component", "pin"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), COUNT_OF(keys)};
    CpRailSpan *span = context;
    CpPcbModel *m = l->model;
    if (m->pin_count >= (size_t)CP_PCB_MAX_PINS) {
        return cp_pcb_fail(l, node, "limit_exceeded");
    }
    CpPcbPin *pin = &m->pins[m->pin_count];
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_token(l, node, "component", pin->component,
                         sizeof pin->component)
        || !cp_pcb_token(l, node, "pin", pin->pin, sizeof pin->pin)) {
        return false;
    }
    for (size_t i = 0U; i < span->count; ++i) {
        const CpPcbPin *other = &m->pins[span->start + i];
        if (cp_text_is(other->component, pin->component)
            && cp_text_is(other->pin, pin->pin)) {
            return cp_pcb_fail(l, node, "duplicate_pin");
        }
    }
    m->pin_count++;
    span->count++;
    return true;
}

static bool read_obligation_limits(const CpPcbLoader *l, int object,
                                   CpPcbObligation *o)
{
    const CpPcbShape shape = {quantity_names, COUNT_OF(quantity_names), 0U};
    int node = cp_pcb_member(l, object, "limits");
    if (node < 0) {
        return true;
    }
    if (!cp_pcb_shape(l, node, &shape)) {
        return false;
    }
    for (size_t i = 0U; i < COUNT_OF(quantity_names); ++i) {
        CpPcbNumber *n = &o->limits[i];
        bool vias = (bool)(i == (size_t)CP_PCB_MAX_VIAS);
        if (!cp_pcb_number(l, node, quantity_names[i],
                           vias ? CP_PCB_COUNT : CP_PCB_LENGTH, n)) {
            return false;
        }
        if (n->absent[0] != '\0' || n->has_low
            || (vias && n->high > (int64_t)VIAS_MAX)) {
            return cp_pcb_fail(l, node, "invalid_value");
        }
    }
    return true;
}

/* Each kind names the objects that a checker needs. */
static bool obligation_complete(const CpPcbLoader *l, int node,
                                const CpPcbObligation *o)
{
    bool good = false;
    switch (o->kind) {
    case CP_PCB_PLACEMENT: good = (bool)(o->pins.count > 1U); break;
    case CP_PCB_FEEDBACK:
        good = (bool)(o->pins.count > 0U && o->away.count > 0U);
        break;
    case CP_PCB_RETURN_PATH:
        good = (bool)(o->nets.count > 0U && o->reference[0] != '\0');
        break;
    case CP_PCB_PAIR: good = (bool)(o->nets.count == 2U); break;
    case CP_PCB_VIA: good = (bool)(o->nets.count > 0U); break;
    case CP_PCB_TEST_ACCESS:
        good = (bool)(o->nets.count > 0U || o->pins.count > 0U);
        break;
    default: break;
    }
    const bool rules = (bool)(o->limits[CP_PCB_MAX_TRACK].stated
        || o->limits[CP_PCB_MAX_SKEW].stated
        || o->limits[CP_PCB_MAX_VIAS].stated);
    good = (bool)(good && (!rules || o->nets.count > 0U)
                  && (!o->limits[CP_PCB_MAX_SKEW].stated
                      || o->nets.count > 1U)
                  && (!o->limits[CP_PCB_MAX_DISTANCE].stated
                      || o->pins.count > 1U || o->away.count > 0U));
    return good && o->statement[0] != '\0' && o->verifier[0] != '\0'
        ? true : cp_pcb_fail(l, node, "missing_field");
}

static bool read_case(const CpPcbLoader *l, int node, void *context)
{
    unsigned *cases = context;
    const CpJsonNode *item = cp_json_tree_node(l->tree, node);
    for (unsigned i = 0U; i < (unsigned)CP_OPERATING_COUNT; ++i) {
        if (item->kind == CP_JSON_TOKEN_STRING && (*cases & (1U << i)) == 0U
            && cp_text_is(cp_json_tree_text(l->tree, node),
                          cp_operating_point_name((CpOperatingPoint)i))) {
            *cases |= 1U << i;
            return true;
        }
    }
    return cp_pcb_fail(l, node, "invalid_value");
}

/* An absent list means all cases. An empty list is an error. */
static bool read_cases(const CpPcbLoader *l, int object, unsigned *cases)
{
    int node = cp_pcb_member(l, object, "cases");
    if (node < 0) {
        return true;
    }
    if (!cp_pcb_each(l, node, read_case, cases)) {
        return false;
    }
    return *cases != 0U ? true : cp_pcb_fail(l, node, "missing_field");
}

static bool read_obligation(const CpPcbLoader *l, int node, void *context)
{
    static const char *const keys[] = {"id", "kind", "statement",
        "verification", "verifier", "pins", "nets", "away_from", "reference",
        "requirement", "cases", "limits", "evidence", "review"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), 5U};
    CpPcbModel *m = l->model;
    unsigned kind = 0U;
    unsigned means = 0U;
    (void)context;
    if (m->obligation_count >= (size_t)CP_PCB_MAX_OBLIGATIONS) {
        return cp_pcb_fail(l, node, "limit_exceeded");
    }
    CpPcbObligation *o = &m->obligations[m->obligation_count];
    o->pins.start = m->pin_count;
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_item(l, node, CP_PCB_ITEM_OBLIGATION, NULL, &o->item)
        || !cp_pcb_word(l, node, "kind", obligation_names, &kind)
        || !cp_pcb_word(l, node, "verification", means_names, &means)
        || !cp_pcb_text(l, node, "statement", o->statement,
                        sizeof o->statement)
        || !cp_pcb_text(l, node, "verifier", o->verifier, sizeof o->verifier)
        || !cp_pcb_each(l, cp_pcb_member(l, node, "pins"), read_pin, &o->pins)
        || !cp_pcb_nets(l, node, "nets", &o->nets)
        || !cp_pcb_nets(l, node, "away_from", &o->away)
        || !cp_pcb_token(l, node, "reference", o->reference,
                         sizeof o->reference)
        || !cp_pcb_token(l, node, "requirement", o->requirement,
                         sizeof o->requirement)
        || !read_cases(l, node, &o->cases)
        || !read_obligation_limits(l, node, o)) {
        return false;
    }
    o->kind = (CpPcbObligationKind)kind;
    o->means = (CpPcbMeans)means;
    m->obligation_count++;
    return obligation_complete(l, node, o);
}

/* Documents */

static bool read_schema(const CpPcbLoader *l, const char *expected)
{
    char schema[CP_PART_NAME_CAP] = {0};
    if (!cp_pcb_token(l, 0, "schema", schema, sizeof schema)) {
        return false;
    }
    return cp_text_is(schema, expected)
        ? true : cp_pcb_fail(l, cp_pcb_member(l, 0, "schema"),
                             "unsupported_schema");
}

static bool read_path(const CpPcbLoader *l, const char *key,
                      char out[CP_PLAN_FILE_CAP])
{
    if (!cp_pcb_text(l, 0, key, out, (size_t)CP_PLAN_FILE_CAP)) {
        return false;
    }
    return cp_is_relative_name(out)
        ? true : cp_pcb_fail(l, cp_pcb_member(l, 0, key), "invalid_path");
}

static bool start(const CpPcbLoader *l, CpJsonTree *tree, const char *text,
                  size_t len)
{
    cp_zero_bytes(l->error, sizeof *l->error);
    CpJsonTreeStatus status = cp_json_tree_parse(tree, text, len);
    return status == CP_JSON_TREE_OK
        ? true : cp_pcb_fail(l, tree->error_node < 0 ? 0 : tree->error_node,
            status == CP_JSON_TREE_LIMIT ? "limit_exceeded"
            : status == CP_JSON_TREE_DUPLICATE_KEY ? "duplicate_field"
                                                   : "invalid_json");
}

bool cp_pcb_model_load(const char *text, size_t len, CpJsonTree *tree,
                       CpPcbModel *model, CpPlanError *error)
{
    static const char *const keys[] = {"schema", "rails", "profile",
        "environment", "classes", "width_methods", "spacing_tables",
        "obligations"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), COUNT_OF(keys)};
    if (text == NULL || tree == NULL || model == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(model, sizeof *model);
    const CpPcbLoader l = {tree, model, error};
    return (bool)(start(&l, tree, text, len) && cp_pcb_shape(&l, 0, &shape)
        && read_schema(&l, COPPERLINE_CONSTRAINT_MODEL_SCHEMA)
        && read_path(&l, "rails", model->rails)
        && read_path(&l, "profile", model->profile)
        && read_environment(&l, cp_pcb_member(&l, 0, "environment"))
        && cp_pcb_each(&l, cp_pcb_member(&l, 0, "classes"), read_class, NULL)
        && cp_pcb_each(&l, cp_pcb_member(&l, 0, "width_methods"), read_method,
                       NULL)
        && cp_pcb_each(&l, cp_pcb_member(&l, 0, "spacing_tables"), read_table,
                       NULL)
        && cp_pcb_each(&l, cp_pcb_member(&l, 0, "obligations"),
                       read_obligation, NULL));
}

/* Process profile */

static bool read_copper(const CpPcbLoader *l, int node)
{
    static const char *const keys[] = {"resistivity_nohm_m",
        "coefficient_per_k", "reference_degc", "evidence", "review"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), 3U};
    CpPcbCopper *c = &l->model->copper;
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_item(l, node, CP_PCB_ITEM_COPPER, "conductor", &c->item)
        || !cp_pcb_micro(l, node, keys[0], &c->resistivity)
        || !cp_pcb_micro(l, node, keys[1], &c->coefficient)
        || !cp_pcb_micro(l, node, keys[2], &c->reference)) {
        return false;
    }
    /* 1000 nohm m and 0.1 for each kelvin are far above each metal. */
    return c->resistivity > 0 && c->resistivity <= (int64_t)FACTOR_MAX
            && c->coefficient >= 0 && c->coefficient <= (int64_t)MICRO / 10
            && c->reference > -(int64_t)FACTOR_MAX
            && c->reference < (int64_t)FACTOR_MAX
        ? true : cp_pcb_fail(l, node, "invalid_value");
}

static bool read_layer(const CpPcbLoader *l, int node, void *context)
{
    static const char *const keys[] = {"id", "thickness_min", "unit",
                                       "evidence", "review"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), 3U};
    unsigned layer = 0U;
    size_t item = 0U;
    (void)context;
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_word(l, node, "id", layer_names, &layer)
        || !cp_pcb_item(l, node, CP_PCB_ITEM_LAYER, NULL, &item)) {
        return false;
    }
    CpPcbLayer *out = &l->model->layers[layer - 1U];
    out->item = item;
    out->stated = true;
    if (!cp_pcb_quantity(l, node, "thickness_min", CP_PCB_LENGTH,
                         &out->thickness)) {
        return false;
    }
    return out->thickness > 0 && out->thickness <= (int64_t)MICRO
        ? true : cp_pcb_fail(l, node, "invalid_value");
}

static bool read_limit(const CpPcbLoader *l, int node, void *context)
{
    static const char *const keys[] = {"id", "min", "unit", "max", "evidence",
                                       "review"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), 3U};
    unsigned kind = 0U;
    size_t item = 0U;
    (void)context;
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_word(l, node, "id", limit_names, &kind)
        || !cp_pcb_item(l, node, CP_PCB_ITEM_LIMIT, NULL, &item)) {
        return false;
    }
    CpPcbLimit *out = &l->model->limits[kind - 1U];
    out->item = item;
    out->stated = true;
    out->has_max = (bool)(cp_pcb_member(l, node, "max") >= 0);
    if (!cp_pcb_quantity(l, node, "min", CP_PCB_LENGTH, &out->min)
        || !cp_pcb_quantity(l, node, "max", CP_PCB_LENGTH, &out->max)) {
        return false;
    }
    if (out->min <= 0) {
        return cp_pcb_fail(l, node, "invalid_value");
    }
    /* KiCad has an upper bound for these three limits only. */
    if (out->has_max && kind - 1U != (unsigned)CP_PCB_LIMIT_HOLE_SIZE
        && kind - 1U != (unsigned)CP_PCB_LIMIT_VIA_DIAMETER
        && kind - 1U != (unsigned)CP_PCB_LIMIT_TRACK_WIDTH) {
        return cp_pcb_fail(l, node, "unsupported_field");
    }
    return !out->has_max || out->min <= out->max
        ? true : cp_pcb_fail(l, node, "contradictory_range");
}

static bool read_preference(const CpPcbLoader *l, int node, void *context)
{
    static const char *const keys[] = {"id", "value", "unit", "evidence",
                                       "review"};
    static const char *const names[] = {"", "track_width", "clearance",
        "hole_size", "via_diameter", NULL};
    const CpPcbShape shape = {keys, COUNT_OF(keys), 3U};
    unsigned kind = 0U;
    size_t item = 0U;
    (void)context;
    if (!cp_pcb_shape(l, node, &shape)
        || !cp_pcb_word(l, node, "id", names, &kind)
        || !cp_pcb_item(l, node, CP_PCB_ITEM_PREFERENCE, NULL, &item)) {
        return false;
    }
    CpPcbPreference *out = &l->model->preferences[kind - 1U];
    out->item = item;
    out->stated = true;
    return cp_pcb_quantity(l, node, "value", CP_PCB_LENGTH, &out->value);
}

bool cp_pcb_profile_load(const char *text, size_t len, CpJsonTree *tree,
                         CpPcbModel *model, CpPlanError *error)
{
    static const char *const keys[] = {"schema", "process", "revision",
        "copper", "layers", "limits", "price_preferences"};
    const CpPcbShape shape = {keys, COUNT_OF(keys), COUNT_OF(keys)};
    if (text == NULL || tree == NULL || model == NULL || error == NULL) {
        return false;
    }
    const CpPcbLoader l = {tree, model, error};
    if (!start(&l, tree, text, len) || !cp_pcb_shape(&l, 0, &shape)
        || !read_schema(&l, COPPERLINE_PROCESS_PROFILE_SCHEMA)
        || !cp_pcb_text(&l, 0, "process", model->process,
                        sizeof model->process)
        || !cp_pcb_text(&l, 0, "revision", model->revision,
                        sizeof model->revision)) {
        return false;
    }
    if (model->process[0] == '\0' || model->revision[0] == '\0') {
        return cp_pcb_fail(&l, 0, "missing_field");
    }
    return (bool)(read_copper(&l, cp_pcb_member(&l, 0, "copper"))
        && cp_pcb_each(&l, cp_pcb_member(&l, 0, "layers"), read_layer, NULL)
        && cp_pcb_each(&l, cp_pcb_member(&l, 0, "limits"), read_limit, NULL)
        && cp_pcb_each(&l, cp_pcb_member(&l, 0, "price_preferences"),
                       read_preference, NULL));
}
