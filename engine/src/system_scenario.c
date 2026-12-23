#include "system_internal.h"
#include "text.h"

/* Header */

static bool read_header(const CpSystemLoader *l)
{
    CpSystemScenario *s = l->scenario;
    char schema[CP_SYSTEM_NAME_CAP];
    const CpSystemField version = {"schema", schema, sizeof schema,
                                   CP_SYSTEM_TEXT_ANY};
    const CpSystemField fields[] = {
        {"name", s->name, sizeof s->name, CP_SYSTEM_TEXT_ANY},
        {"circuit", s->circuit, sizeof s->circuit, CP_SYSTEM_TEXT_FILE},
        {"requirements", s->requirements, sizeof s->requirements,
         CP_SYSTEM_TEXT_FILE}};
    const CpSystemField reference = {"reference", s->reference,
                                 sizeof s->reference, CP_SYSTEM_TEXT_ANY};
    if (!cp_system_texts(l, 0, &version, 1U)) {
        return false;
    }
    if (!cp_text_is(schema, "copperline.scenario/1")) {
        return cp_system_fail(l, cp_json_tree_member(l->tree, 0, "schema"),
                              "unsupported_schema",
                              "Only copperline.scenario/1 is supported.");
    }
    return (bool)(cp_system_texts(l, 0, fields,
                                  sizeof fields / sizeof fields[0])
                  && (cp_json_tree_member(l->tree, 0, "reference") < 0
                      || cp_system_texts(l, 0, &reference, 1U)));
}

static bool read_model(const CpSystemLoader *l)
{
    static const char *const keys[] = {"file", "name", "revision"};
    CpSystemScenario *s = l->scenario;
    const CpSystemField fields[] = {
        {"file", s->model_file, sizeof s->model_file, CP_SYSTEM_TEXT_FILE},
        {"name", s->model_name, sizeof s->model_name,
         CP_SYSTEM_TEXT_IDENTIFIER},
        {"revision", s->model_revision, sizeof s->model_revision,
         CP_SYSTEM_TEXT_ANY}};
    const int node = cp_system_need(l, 0, "model");
    if (node < 0) {
        return false;
    }
    return (bool)(cp_system_known(l, node, keys, sizeof keys / sizeof keys[0])
                  && cp_system_texts(l, node, fields,
                                     sizeof fields / sizeof fields[0]));
}

static bool read_review(const CpSystemLoader *l)
{
    static const char *const keys[] = {"by", "circuit", "requirements",
                                       "model"};
    CpSystemScenario *s = l->scenario;
    CpSystemDigests *d = &s->reviewed;
    const CpSystemField fields[] = {
        {"by", s->reviewer, sizeof s->reviewer, CP_SYSTEM_TEXT_ANY},
        {"circuit", d->circuit, sizeof d->circuit, CP_SYSTEM_TEXT_DIGEST},
        {"requirements", d->requirements, sizeof d->requirements,
         CP_SYSTEM_TEXT_DIGEST},
        {"model", d->model, sizeof d->model, CP_SYSTEM_TEXT_DIGEST}};
    const int node = cp_system_need(l, 0, "reviewed");
    if (node < 0) {
        return false;
    }
    return (bool)(cp_system_known(l, node, keys, sizeof keys / sizeof keys[0])
                  && cp_system_texts(l, node, fields,
                                     sizeof fields / sizeof fields[0]));
}

/* Ports */

static bool read_pin(const CpSystemLoader *l, int item, CpSystemPort *port)
{
    static const char *const keys[] = {"component", "pin"};
    CpSystemPin *pin = &port->pins[port->pin_count];
    const CpSystemField fields[] = {
        {"component", pin->component, sizeof pin->component,
         CP_SYSTEM_TEXT_ANY},
        {"pin", pin->pin, sizeof pin->pin, CP_SYSTEM_TEXT_ANY}};
    if (!cp_system_known(l, item, keys, sizeof keys / sizeof keys[0])
        || !cp_system_texts(l, item, fields,
                            sizeof fields / sizeof fields[0])) {
        return false;
    }
    for (size_t i = 0U; i < port->pin_count; ++i) {
        if (cp_text_is(port->pins[i].component, pin->component)
            && cp_text_is(port->pins[i].pin, pin->pin)) {
            return cp_system_fail(l, item, "duplicate_pin",
                                  "The port has this pin already.");
        }
    }
    port->pin_count++;
    return true;
}

static bool read_pins(const CpSystemLoader *l, int object, CpSystemPort *port)
{
    CpSystemList list = {"pins", CP_SYSTEM_MAX_PINS, 0U, CP_JSON_TREE_NONE};
    if (!cp_system_list(l, object, &list)) {
        return false;
    }
    int item = list.first;
    for (size_t i = 0U; i < list.count; ++i) {
        if (!read_pin(l, item, port)) {
            return false;
        }
        item = cp_system_next(l, item);
    }
    return true;
}

static bool check_port_unit(const CpSystemLoader *l, int item,
                            CpSystemPort *port)
{
    const int unit = cp_json_tree_member(l->tree, item, "unit");
    if (!cp_unit_parse(cp_json_tree_text(l->tree, unit), &port->unit)
        || !cp_unit_dimension(port->unit, &port->dimension)) {
        return cp_system_fail(l, unit, "invalid_value",
                              "The engine does not know this unit.");
    }
    if (port->dimension == CP_DIM_TIME
        || cp_sim_si_unit(port->dimension) != port->unit) {
        return cp_system_fail(l, unit, "incompatible_unit",
            "A port uses the unit of its variable: V, A, W, ohm, F, H, Hz or degC.");
    }
    if (port->dimension == CP_DIM_CURRENT && port->pin_count != 1U) {
        return cp_system_fail(l, item, "invalid_value",
                              "A port with the unit A has exactly one pin.");
    }
    if (port->dimension == CP_DIM_VOLTAGE
        && l->scenario->reference[0] == '\0') {
        return cp_system_missing(l, 0, "reference");
    }
    return true;
}

static bool read_port(const CpSystemLoader *l, int item, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char *const keys[] = {"name", "variable", "unit", "net",
                                       "pins"};
    CpSystemPort *port = &l->scenario->ports[index];
    char unit[CP_SYSTEM_UNIT_CAP];
    const CpSystemField fields[] = {
        {"name", port->name, sizeof port->name, CP_SYSTEM_TEXT_ANY},
        {"variable", port->variable, sizeof port->variable,
         CP_SYSTEM_TEXT_VARIABLE},
        {"unit", unit, sizeof unit, CP_SYSTEM_TEXT_ANY},
        {"net", port->net, sizeof port->net, CP_SYSTEM_TEXT_ANY}};
    if (!cp_system_known(l, item, keys, sizeof keys / sizeof keys[0])
        || !cp_system_texts(l, item, fields, sizeof fields / sizeof fields[0])
        || !read_pins(l, item, port) || !check_port_unit(l, item, port)) {
        return false;
    }
    for (size_t i = 0U; i < index; ++i) {
        if (cp_text_is(l->scenario->ports[i].name, port->name)) {
            return cp_system_fail(l, item, "duplicate_port",
                                  "Another port has this name.");
        }
        if (cp_text_is(l->scenario->ports[i].variable, port->variable)) {
            return cp_system_fail(l, item, "duplicate_variable",
                                  "Another port has this variable.");
        }
    }
    return true;
}

static bool read_ports(const CpSystemLoader *l)
{
    CpSystemList list = {"ports", CP_SYSTEM_MAX_PORTS, 0U, CP_JSON_TREE_NONE};
    if (!cp_system_list(l, 0, &list)) {
        return false;
    }
    int item = list.first;
    for (size_t i = 0U; i < list.count; ++i) {
        if (!read_port(l, item, i)) {
            return false;
        }
        item = cp_system_next(l, item);
    }
    l->scenario->port_count = list.count;
    return true;
}

/* Statements about the model */

static bool read_assumptions(const CpSystemLoader *l)
{
    CpSystemScenario *s = l->scenario;
    CpSystemList list = {"assumptions", CP_SYSTEM_MAX_ASSUMPTIONS, 0U,
                         CP_JSON_TREE_NONE};
    if (!cp_system_list(l, 0, &list)) {
        return false;
    }
    int item = list.first;
    for (size_t i = 0U; i < list.count; ++i) {
        const CpSystemField field = {"", s->assumptions[i],
                                 sizeof s->assumptions[i], CP_SYSTEM_TEXT_ANY};
        if (!cp_system_copy(l, item, &field)) {
            return false;
        }
        item = cp_system_next(l, item);
    }
    s->assumption_count = list.count;
    return true;
}

static bool read_gaps(const CpSystemLoader *l)
{
    static const char *const keys[] = {"behaviour", "requirement"};
    CpSystemScenario *s = l->scenario;
    CpSystemList list = {"not_modelled", CP_SYSTEM_MAX_GAPS, 0U,
                         CP_JSON_TREE_NONE};
    const CpJsonNode *node = cp_json_tree_node(
        l->tree, cp_json_tree_member(l->tree, 0, "not_modelled"));
    if (node == NULL || (node->kind == CP_JSON_TOKEN_ARRAY_BEGIN
                         && node->count == 0U)) {
        return true;
    }
    if (!cp_system_list(l, 0, &list)) {
        return false;
    }
    int item = list.first;
    for (size_t i = 0U; i < list.count; ++i) {
        CpSystemGap *gap = &s->gaps[i];
        const CpSystemField fields[] = {
            {"behaviour", gap->behaviour, sizeof gap->behaviour,
             CP_SYSTEM_TEXT_ANY},
            {"requirement", gap->requirement, sizeof gap->requirement,
             CP_SYSTEM_TEXT_ANY}};
        if (!cp_system_known(l, item, keys, sizeof keys / sizeof keys[0])
            || !cp_system_texts(l, item, fields,
                                sizeof fields / sizeof fields[0])) {
            return false;
        }
        item = cp_system_next(l, item);
    }
    s->gap_count = list.count;
    return true;
}

/* Solver */

/* The tolerance goes to the build script without a change, so the first
 * character is a digit and not a sign. */
bool cp_system_is_tolerance(const char *text)
{
    enum { PLACES = 15, LEAST = 1000 };
    static const int64_t most = INT64_C(1000000000000);
    int64_t value = 0;
    size_t length = 0U;
    if (text == NULL || text[0] < '0' || text[0] > '9') {
        return false;
    }
    while (length < (size_t)CP_SYSTEM_TOLERANCE_CAP && text[length] != '\0') {
        length++;
    }
    return (bool)(length < (size_t)CP_SYSTEM_TOLERANCE_CAP
                  && cp_sim_decimal_parse(text, length, (int)PLACES, &value)
                      == CP_SIM_DECIMAL_OK
                  && value >= (int64_t)LEAST && value <= most);
}

static bool check_tolerance(const CpSystemLoader *l, int node, const char *text)
{
    return cp_system_is_tolerance(text)
        ? true : cp_system_fail(l, node, "invalid_value",
            "The tolerance is a decimal text without a sign, from 1e-12 to 1e-3.");
}

static bool read_intervals(const CpSystemLoader *l, int solver)
{
    const int node = cp_system_need(l, solver, "intervals");
    int64_t value = 0;
    if (node < 0) {
        return false;
    }
    if (!cp_system_is_kind(l, node, CP_JSON_TOKEN_NUMBER)) {
        return cp_system_fail(l, node, "malformed_field",
                              "A number is necessary.");
    }
    const char *text = cp_json_tree_text(l->tree, node);
    size_t length = 0U;
    while (text[length] >= '0' && text[length] <= '9') {
        length++;
    }
    if (text[length] != '\0'
        || cp_sim_decimal_parse(text, length, 0, &value) != CP_SIM_DECIMAL_OK
        || value < 1 || value > (int64_t)CP_SYSTEM_MAX_INTERVALS) {
        return cp_system_fail(l, node, "invalid_value",
            "The number of intervals is a whole number from 1 to 100000.");
    }
    l->scenario->solver.intervals = (unsigned)value;
    return true;
}

static bool read_solver(const CpSystemLoader *l)
{
    static const char *const keys[] = {"stop", "intervals", "tolerance"};
    CpSystemSolver *solver = &l->scenario->solver;
    const CpSystemField field = {"tolerance", solver->tolerance,
                             sizeof solver->tolerance, CP_SYSTEM_TEXT_ANY};
    const int node = cp_system_need(l, 0, "solver");
    if (node < 0) {
        return false;
    }
    if (!cp_system_known(l, node, keys, sizeof keys / sizeof keys[0])
        || !read_intervals(l, node) || !cp_system_texts(l, node, &field, 1U)
        || !check_tolerance(l, cp_json_tree_member(l->tree, node, "tolerance"),
                            solver->tolerance)) {
        return false;
    }
    const int stop = cp_system_need(l, node, "stop");
    if (stop < 0 || !cp_system_time(l, stop, &solver->stop)
        || !cp_quantity_canonical(&solver->stop, &solver->stop_steps)) {
        return false;
    }
    return solver->stop_steps > 0 ? true
        : cp_system_fail(l, stop, "invalid_value",
                         "The stop time must be above 0.");
}

/* Document */

static bool parse_tree(CpJsonTree *tree, const char *text, size_t len,
                       const CpSystemLoader *l)
{
    const CpJsonTreeStatus status = cp_json_tree_parse(tree, text, len);
    if (status == CP_JSON_TREE_OK) {
        return true;
    }
    const int node = tree->error_node < 0 ? 0 : tree->error_node;
    if (status == CP_JSON_TREE_DUPLICATE_KEY) {
        return cp_system_fail(l, node, "duplicate_field",
                              "The object has this member already.");
    }
    return status == CP_JSON_TREE_LIMIT
        ? cp_system_fail(l, node, "limit_exceeded",
            "The scenario is larger than the limits of the engine.")
                         : cp_system_fail(l, node, "malformed_json",
                         "The scenario is not valid JSON.");
}

bool cp_system_scenario_load(const char *text, size_t len, CpJsonTree *tree,
                             CpSystemScenario *scenario, CpError *error)
{
    static const char *const keys[] = {
        "schema", "name", "circuit", "requirements", "model", "reviewed",
        "reference", "ports", "assumptions", "not_modelled", "solver", "tests"};
    if (text == NULL || tree == NULL || scenario == NULL || error == NULL) {
        return false;
    }
    cp_error_clear(error);
    cp_zero_bytes(scenario, sizeof *scenario);
    const CpSystemLoader l = {tree, scenario, error};
    return (bool)(parse_tree(tree, text, len, &l)
                  && cp_system_known(&l, 0, keys, sizeof keys / sizeof keys[0])
                  && read_header(&l) && read_model(&l) && read_review(&l)
                  && read_ports(&l) && read_assumptions(&l) && read_gaps(&l)
                  && read_solver(&l) && cp_system_tests(&l));
}
