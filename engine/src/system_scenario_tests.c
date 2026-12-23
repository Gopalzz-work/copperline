#include "system_internal.h"
#include "text.h"

/* The member tests of copperline.scenario/1: the parameters of each test, its
 * load mode and its measure. The ports and the solver are loaded before. */

static const char *const measure_names[CP_SYSTEM_MEASURE_COUNT] = {
    "range", "maximum", "minimum", "final", "delay"};

static bool find_port(const CpSystemLoader *l, int object, size_t *port)
{
    char name[CP_SYSTEM_PORT_CAP];
    const CpSystemField field = {"port", name, sizeof name,
                                 CP_SYSTEM_TEXT_ANY};
    if (!cp_system_texts(l, object, &field, 1U)) {
        return false;
    }
    for (size_t i = 0U; i < l->scenario->port_count; ++i) {
        if (cp_text_is(l->scenario->ports[i].name, name)) {
            *port = i;
            return true;
        }
    }
    return cp_system_fail(l, object, "unknown_port",
                          "The scenario does not have this port.");
}

/* Measure */

static bool read_event(const CpSystemLoader *l, int node, CpSystemEvent *event)
{
    static const char *const keys[] = {"port", "rises_to", "falls_to"};
    if (!cp_system_known(l, node, keys, sizeof keys / sizeof keys[0])
        || !find_port(l, node, &event->port)) {
        return false;
    }
    const int rises = cp_json_tree_member(l->tree, node, "rises_to");
    const int falls = cp_json_tree_member(l->tree, node, "falls_to");
    if (rises < 0 && falls < 0) {
        return cp_system_missing(l, node, "rises_to or falls_to");
    }
    if (rises >= 0 && falls >= 0) {
        return cp_system_fail(l, node, "invalid_value",
            "An event has one of the members rises_to and falls_to.");
    }
    event->falls = (bool)(falls >= 0);
    return cp_system_quantity(l, event->falls ? falls : rises,
                              l->scenario->ports[event->port].dimension,
                              &event->level);
}

static bool read_delay(const CpSystemLoader *l, int node, CpSystemMeasure *m)
{
    static const char *const keys[] = {"kind", "from", "to"};
    if (!cp_system_known(l, node, keys, sizeof keys / sizeof keys[0])) {
        return false;
    }
    const int from = cp_json_tree_member(l->tree, node, "from");
    m->has_from = (bool)(from >= 0);
    if (m->has_from && !read_event(l, from, &m->from)) {
        return false;
    }
    const int to = cp_system_need(l, node, "to");
    return (bool)(to >= 0 && read_event(l, to, &m->to));
}

static bool read_window_time(const CpSystemLoader *l, int object,
                             const char *key, CpQuantity *out)
{
    int order = 0;
    const int node = cp_json_tree_member(l->tree, object, key);
    if (!cp_system_time(l, node, out)) {
        return false;
    }
    return cp_quantity_compare(out, &l->scenario->solver.stop, &order)
        && order <= 0 ? true
        : cp_system_fail(l, node, "invalid_window",
                         "The window goes beyond the stop time.");
}

/* A window has samples only when it starts before its end. */
static bool read_sample(const CpSystemLoader *l, int node, CpSystemMeasure *m)
{
    static const char *const keys[] = {"kind", "port", "after", "before"};
    int order = -1;
    if (!cp_system_known(l, node, keys, sizeof keys / sizeof keys[0])
        || !find_port(l, node, &m->port)) {
        return false;
    }
    m->has_after = (bool)(cp_json_tree_member(l->tree, node, "after") >= 0);
    m->has_before = (bool)(cp_json_tree_member(l->tree, node, "before") >= 0);
    if ((m->has_after && !read_window_time(l, node, "after", &m->after))
        || (m->has_before
            && !read_window_time(l, node, "before", &m->before))) {
        return false;
    }
    if (m->has_after) {
        const CpQuantity *end = m->has_before ? &m->before
                                              : &l->scenario->solver.stop;
        (void)cp_quantity_compare(&m->after, end, &order);
    } else if (m->has_before) {
        order = m->before.value_micro > 0 ? -1 : 0;
    }
    return order < 0 ? true
        : cp_system_fail(l, node, "invalid_window",
                         "The window ends before it starts, or it is empty.");
}

static bool read_measure(const CpSystemLoader *l, int test, CpSystemMeasure *m)
{
    char name[CP_SYSTEM_UNIT_CAP];
    const CpSystemField field = {"kind", name, sizeof name,
                                 CP_SYSTEM_TEXT_ANY};
    const int node = cp_system_need(l, test, "measure");
    if (node < 0) {
        return false;
    }
    if (!cp_system_is_kind(l, node, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        return cp_system_fail(l, node, "malformed_field",
                              "An object is necessary.");
    }
    if (!cp_system_texts(l, node, &field, 1U)) {
        return false;
    }
    for (int i = 0; i < (int)CP_SYSTEM_MEASURE_COUNT; ++i) {
        if (cp_text_is(name, measure_names[i])) {
            m->kind = (CpSystemMeasureKind)i;
            return m->kind == CP_SYSTEM_DELAY ? read_delay(l, node, m)
                                              : read_sample(l, node, m);
        }
    }
    return cp_system_fail(l, cp_json_tree_member(l->tree, node, "kind"),
        "invalid_value",
        "The kind is range, maximum, minimum, final or delay.");
}

/* Parameters */

static bool read_parameter(const CpSystemLoader *l, int item,
                           CpSystemParameter *p)
{
    static const char *const by_condition[] = {"name", "condition"};
    static const char *const by_value[] = {"name", "value", "unit", "source"};
    const CpSystemField name = {"name", p->name, sizeof p->name,
                                CP_SYSTEM_TEXT_VARIABLE};
    const CpSystemField condition = {"condition", p->condition,
                                     sizeof p->condition, CP_SYSTEM_TEXT_ANY};
    const CpSystemField source = {"source", p->source, sizeof p->source,
                                  CP_SYSTEM_TEXT_ANY};
    if (cp_json_tree_member(l->tree, item, "condition") >= 0) {
        return (bool)(cp_system_known(l, item, by_condition,
                                      sizeof by_condition
                                      / sizeof by_condition[0])
                      && cp_system_texts(l, item, &name, 1U)
                      && cp_system_texts(l, item, &condition, 1U));
    }
    if (!cp_system_known(l, item, by_value,
                         sizeof by_value / sizeof by_value[0])
        || !cp_system_texts(l, item, &name, 1U)) {
        return false;
    }
    if (cp_json_tree_member(l->tree, item, "value") < 0) {
        return cp_system_missing(l, item, "condition or value");
    }
    return (bool)(cp_system_value(l, item, &p->value)
                  && cp_system_texts(l, item, &source, 1U));
}

/* Some versions of OpenModelica read these names in the file with the values of
 * the parameters as settings of the solver. The run would then be different. */
static bool is_setting(const char *name)
{
    static const char *const names[] = {"startTime", "stopTime", "stepSize",
        "tolerance", "solver", "outputFormat", "variableFilter"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        if (cp_text_is(name, names[i])) {
            return true;
        }
    }
    return false;
}

static bool parameter_is_new(const CpSystemLoader *l, int item,
                             const CpSystemTest *test)
{
    const CpSystemParameter *p = &test->parameters[test->parameter_count];
    if (is_setting(p->name)) {
        return cp_system_fail(l, item, "reserved_parameter",
            "OpenModelica can read this name as a setting of the solver. Use another name in the model.");
    }
    for (size_t i = 0U; i < test->parameter_count; ++i) {
        const CpSystemParameter *other = &test->parameters[i];
        if (cp_text_is(other->name, p->name)) {
            return cp_system_fail(l, item, "duplicate_parameter",
                                  "The test sets this parameter already.");
        }
        if (p->condition[0] != '\0'
            && cp_text_is(other->condition, p->condition)) {
            return cp_system_fail(l, item, "duplicate_condition",
                "Another parameter of the test has this condition.");
        }
    }
    return true;
}

/* A test without parameters can omit the member. */
static bool read_parameters(const CpSystemLoader *l, int test_node,
                            CpSystemTest *test)
{
    CpSystemList list = {"parameters", CP_SYSTEM_MAX_PARAMETERS, 0U,
                         CP_JSON_TREE_NONE};
    const int node = cp_json_tree_member(l->tree, test_node, "parameters");
    const CpJsonNode *array = cp_json_tree_node(l->tree, node);
    if (array == NULL || (array->kind == CP_JSON_TOKEN_ARRAY_BEGIN
                          && array->count == 0U)) {
        return true;
    }
    if (!cp_system_list(l, test_node, &list)) {
        return false;
    }
    int item = list.first;
    for (size_t i = 0U; i < list.count; ++i) {
        if (!read_parameter(l, item, &test->parameters[i])
            || !parameter_is_new(l, item, test)) {
            return false;
        }
        test->parameter_count++;
        item = cp_system_next(l, item);
    }
    return true;
}

/* Test */

static bool read_mode(const CpSystemLoader *l, int test_node,
                      CpSystemTest *test)
{
    static const char *const keys[] = {"condition", "mode"};
    char mode[CP_SYSTEM_UNIT_CAP];
    const CpSystemField fields[] = {
        {"condition", test->mode_condition, sizeof test->mode_condition,
         CP_SYSTEM_TEXT_ANY},
        {"mode", mode, sizeof mode, CP_SYSTEM_TEXT_ANY}};
    const int node = cp_json_tree_member(l->tree, test_node, "load_mode");
    if (node < 0) {
        return true;
    }
    if (!cp_system_known(l, node, keys, sizeof keys / sizeof keys[0])
        || !cp_system_texts(l, node, fields,
                            sizeof fields / sizeof fields[0])) {
        return false;
    }
    test->has_mode = true;
    if (cp_text_is(mode, "continuous")) {
        test->mode = CP_LOAD_MODE_CONTINUOUS;
    } else if (cp_text_is(mode, "peak")) {
        test->mode = CP_LOAD_MODE_PEAK;
    } else {
        return cp_system_fail(l, cp_json_tree_member(l->tree, node, "mode"),
                              "invalid_value",
                              "The mode is continuous or peak.");
    }
    return true;
}

static bool read_test(const CpSystemLoader *l, int item, size_t index) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char *const keys[] = {"requirement", "method", "parameters",
                                       "load_mode", "measure"};
    CpSystemTest *test = &l->scenario->tests[index];
    const CpSystemField fields[] = {
        {"requirement", test->requirement, sizeof test->requirement,
         CP_SYSTEM_TEXT_ANY},
        {"method", test->method, sizeof test->method, CP_SYSTEM_TEXT_ANY}};
    if (!cp_system_known(l, item, keys, sizeof keys / sizeof keys[0])
        || !cp_system_texts(l, item, fields,
                            sizeof fields / sizeof fields[0])) {
        return false;
    }
    return (bool)(read_parameters(l, item, test) && read_mode(l, item, test)
                  && read_measure(l, item, &test->measure));
}

bool cp_system_tests(const CpSystemLoader *l)
{
    CpSystemList list = {"tests", CP_SYSTEM_MAX_TESTS, 0U, CP_JSON_TREE_NONE};
    if (!cp_system_list(l, 0, &list)) {
        return false;
    }
    int item = list.first;
    for (size_t i = 0U; i < list.count; ++i) {
        if (!read_test(l, item, i)) {
            return false;
        }
        item = cp_system_next(l, item);
    }
    l->scenario->test_count = list.count;
    return true;
}
