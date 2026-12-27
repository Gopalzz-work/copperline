#include "system_sim.h"
#include "text.h"

const char cp_system_method_prefix[] = "openmodelica:";

bool cp_system_is_method(const char *name)
{
    const char *prefix = cp_system_method_prefix;
    size_t i = 0U;
    while (prefix[i] != '\0' && name[i] == prefix[i]) {
        i++;
    }
    return (bool)(prefix[i] == '\0');
}

/* The checks of a scenario against the circuit, the requirements and the
 * digests of the files. */
typedef struct {
    const CpSystemScenario *scenario;
    const CpCircuitGraph *circuit;
    const CpRequirementSet *requirements;
    CpSystemBinding *binding;
    CpError *error;
} Binder;

/* The item with the problem: its kind, its name and the sentence. */
typedef struct {
    const char *kind;
    const char *name;
    const char *reason;
    const char *text;
    const char *detail;
} Problem;

static bool refuse(const Binder *b, const Problem *p)
{
    const char *detail = p->detail == NULL ? "" : p->detail;
    const CpSystemRefusal refusal = {
        CP_STATUS_INPUT, "invalid_input", p->reason,
        "Correct the scenario file, the circuit or the requirements file, and run the command again.",
        {p->kind, " ", p->name, ": ", p->text, detail}};
    return cp_system_refuse(b->error, &refusal);
}

/* Review */

static bool check_review(const Binder *b, const CpSystemDigests *current)
{
    const CpSystemScenario *s = b->scenario;
    const struct {
        const char *file;
        const char *reviewed;
        const char *now;
    } files[] = {
        {s->circuit, s->reviewed.circuit, current->circuit},
        {s->requirements, s->reviewed.requirements, current->requirements},
        {s->model_file, s->reviewed.model, current->model}};
    for (size_t i = 0U; i < sizeof files / sizeof files[0]; ++i) {
        if (cp_text_is(files[i].reviewed, files[i].now)) {
            continue;
        }
        const CpSystemRefusal refusal = {
            CP_STATUS_INPUT, "invalid_input", "review_stale",
            "Review the scenario against the changed file, and then write its digest in the member reviewed.",
            {"The file ", files[i].file,
             " is not the file that was reviewed. Its digest is now ",
             files[i].now, "."}};
        return cp_system_refuse(b->error, &refusal);
    }
    return true;
}

/* Ports */

/* A net of the circuit has its name one time. */
static bool check_pin(const Binder *b, const CpSystemPort *port,
                      const CpSystemPin *pin, int net)
{
    const int component = cp_circuit_find_component_id(b->circuit,
                                                       pin->component);
    bool found = false;
    bool joined = false;
    for (size_t i = 0U; component >= 0 && i < b->circuit->pin_count; ++i) {
        const CpCircuitPin *p = &b->circuit->pins[i];
        if (p->component_index == (unsigned)component
            && cp_text_is(p->number, pin->pin)) {
            found = true;
            joined = (bool)(joined || p->net_index == net);
        }
    }
    if (found && joined) {
        return true;
    }
    char where[CP_CIRCUIT_ID_CAP + CP_CIRCUIT_PIN_TEXT_CAP + 32];
    CpText text;
    cp_text_init(&text, where, sizeof where);
    cp_text_add(&text, "component ");
    cp_text_add(&text, pin->component);
    cp_text_add(&text, ", pin ");
    cp_text_add(&text, pin->pin);
    const Problem unknown = {"Port", port->name, "unknown_pin",
                             "the circuit does not have this pin: ", where};
    const Problem other = {"Port", port->name, "pin_not_in_net",
                           "this pin is not in the net of the port: ", where};
    return refuse(b, found ? &other : &unknown);
}

static bool check_port(const Binder *b, const CpSystemPort *port)
{
    const int net = cp_circuit_find_net(b->circuit, port->net);
    if (net < 0) {
        const Problem p = {"Port", port->name, "unknown_net",
                           "the circuit does not have the net ", port->net};
        return refuse(b, &p);
    }
    if (port->dimension == CP_DIM_VOLTAGE
        && cp_text_is(port->net, b->scenario->reference)) {
        const Problem p = {"Port", port->name, "contradictory_binding",
            "a voltage needs a net other than the reference net ", port->net};
        return refuse(b, &p);
    }
    for (size_t i = 0U; i < port->pin_count; ++i) {
        if (!check_pin(b, port, &port->pins[i], net)) {
            return false;
        }
    }
    return true;
}

static bool check_ports(const Binder *b)
{
    const char *reference = b->scenario->reference;
    if (reference[0] != '\0'
        && cp_circuit_find_net(b->circuit, reference) < 0) {
        const Problem p = {"Reference", reference, "unknown_net",
                           "the circuit does not have this net.", NULL};
        return refuse(b, &p);
    }
    for (size_t i = 0U; i < b->scenario->port_count; ++i) {
        if (!check_port(b, &b->scenario->ports[i])) {
            return false;
        }
    }
    return true;
}

/* Requirements */

static bool find_requirement(const Binder *b, const char *id, size_t *index)
{
    for (size_t i = 0U; i < b->requirements->requirement_count; ++i) {
        if (cp_text_is(b->requirements->requirements[i].id, id)) {
            *index = i;
            return true;
        }
    }
    const Problem p = {"Requirement", id, "unknown_requirement",
                       "the requirements file does not have it.", NULL};
    return refuse(b, &p);
}

static bool has_test(const CpSystemScenario *s, const char *requirement)
{
    for (size_t i = 0U; i < s->test_count; ++i) {
        if (cp_text_is(s->tests[i].requirement, requirement)) {
            return true;
        }
    }
    return false;
}

static bool check_gaps(const Binder *b)
{
    const CpSystemScenario *s = b->scenario;
    for (size_t i = 0U; i < s->gap_count; ++i) {
        const char *id = s->gaps[i].requirement;
        if (!find_requirement(b, id, &b->binding->gaps[i])) {
            return false;
        }
        if (has_test(s, id)) {
            const Problem p = {"Requirement", id, "contradictory_binding",
                "it has a test, and it is also in not_modelled.", NULL};
            return refuse(b, &p);
        }
    }
    return true;
}

/* Tests */

typedef struct {
    const CpSystemTest *test;
    const CpRequirement *requirement;
    CpSystemBoundTest *bound;
} Pair;

static bool refuse_test(const Binder *b, const Pair *pair, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *text, const char *detail)
{
    const Problem p = {"Test of requirement", pair->test->requirement, reason,
                       text, detail};
    return refuse(b, &p);
}

static bool bind_method(const Binder *b, const Pair *pair)
{
    const CpRequirement *r = pair->requirement;
    for (size_t i = 0U; i < r->verification_count; ++i) {
        const CpVerificationMethod *v = &r->verifications[i];
        if (v->kind == CP_VERIFICATION_SIMULATION && cp_system_is_method(v->name)
            && cp_text_is(v->name, pair->test->method)) {
            pair->bound->verification = i;
            return true;
        }
    }
    return refuse_test(b, pair, "unknown_method",
        "the requirement does not state this simulation with OpenModelica: ",
        pair->test->method);
}

/* One sample, or the samples at one end, cannot show that the other limit or a
 * steady state is met. Such a measure would pass without a check of it. */
static bool check_kind(const Binder *b, const Pair *pair)
{
    const CpRequirement *r = pair->requirement;
    const CpSystemMeasureKind kind = pair->test->measure.kind;
    if (kind == CP_SYSTEM_MAXIMUM && r->limits.has_min) {
        return refuse_test(b, pair, "measure_mismatch",
            "the requirement has a minimum, and the measure maximum does not check it. Use the measure range.",
            NULL);
    }
    if (kind == CP_SYSTEM_MINIMUM && r->limits.has_max) {
        return refuse_test(b, pair, "measure_mismatch",
            "the requirement has a maximum, and the measure minimum does not check it. Use the measure range.",
            NULL);
    }
    if (kind == CP_SYSTEM_FINAL
        && r->measurement == CP_MEASUREMENT_STEADY_STATE_VOLTAGE) {
        return refuse_test(b, pair, "measure_mismatch",
            "the measure final is one sample, and it does not show a steady state. Use the measure range with the member after.",
            NULL);
    }
    return true;
}

static bool bind_measure(const Binder *b, const Pair *pair)
{
    const CpSystemMeasure *m = &pair->test->measure;
    const CpRequirement *r = pair->requirement;
    const bool delay = (bool)(m->kind == CP_SYSTEM_DELAY);
    const CpSystemPort *port =
        &b->scenario->ports[delay ? m->to.port : m->port];
    CpDimension needed = CP_DIM_NONE;
    pair->bound->dimension = delay ? CP_DIM_TIME : port->dimension;
    pair->bound->steady = (bool)(r->measurement
                                 == CP_MEASUREMENT_STEADY_STATE_VOLTAGE);
    if (!cp_text_is(port->net, r->subject)) {
        return refuse_test(b, pair, "subject_mismatch",
            "the measured port is not on the net of the requirement. The port is ",
            port->name);
    }
    if (!cp_measurement_dimension(r->measurement, &needed)
        || needed != pair->bound->dimension) {
        return refuse_test(b, pair, "incompatible_unit",
            "the measure and the requirement have different dimensions. The port is ",
            port->name);
    }
    if (!check_kind(b, pair)) {
        return false;
    }
    if (r->measurement == CP_MEASUREMENT_STEADY_STATE_VOLTAGE
        && !m->has_after) {
        const CpSystemRefusal refusal = {
            CP_STATUS_INPUT, "missing_information", "missing_information",
            "State the member after of the measure, and run the command again.",
            {"Test of requirement ", r->id,
             ": the member after is not stated. A steady state needs the time at which it starts."}};
        return cp_system_refuse(b->error, &refusal);
    }
    return true;
}

static const CpCondition *find_condition(const CpOperatingCase *item, // NOLINT(bugprone-easily-swappable-parameters)
                                         CpConditionKind kind,
                                         const char *name)
{
    for (size_t i = 0U; i < item->condition_count; ++i) {
        if (item->conditions[i].kind == kind
            && cp_text_is(item->conditions[i].name, name)) {
            return &item->conditions[i];
        }
    }
    return NULL;
}

/* The unit of a condition can differ between cases, but not its dimension. */
static bool bind_parameter(const Binder *b, const Pair *pair, size_t index)
{
    const CpSystemParameter *p = &pair->test->parameters[index];
    CpDimension *out = &pair->bound->parameters[index];
    bool found = false;
    if (p->condition[0] == '\0') {
        (void)cp_unit_dimension(p->value.unit, out);
        return true;
    }
    for (size_t i = 0U; i < pair->requirement->case_count; ++i) {
        CpDimension dimension = CP_DIM_NONE;
        const CpCondition *c = find_condition(&pair->requirement->cases[i],
                                              CP_CONDITION_QUANTITY,
                                              p->condition);
        if (c == NULL) {
            continue;
        }
        if (!cp_unit_dimension(c->min.unit, &dimension)
            || (found && dimension != *out)) {
            return refuse_test(b, pair, "incompatible_unit",
                "the operating points use different dimensions for the condition ",
                p->condition);
        }
        *out = dimension;
        found = true;
    }
    return found ? true : refuse_test(b, pair, "unknown_condition",
        "the requirement does not have the quantity condition ", p->condition);
}

static bool is_bound(const CpSystemTest *test, const char *condition)
{
    for (size_t i = 0U; i < test->parameter_count; ++i) {
        if (cp_text_is(test->parameters[i].condition, condition)) {
            return true;
        }
    }
    return false;
}

static bool check_mode(const Binder *b, const Pair *pair)
{
    const CpSystemTest *t = pair->test;
    bool found = (bool)!t->has_mode;
    for (size_t i = 0U; i < pair->requirement->case_count && !found; ++i) {
        found = (bool)(find_condition(&pair->requirement->cases[i],
                                      CP_CONDITION_LOAD_MODE,
                                      t->mode_condition) != NULL);
    }
    return found ? true : refuse_test(b, pair, "unknown_condition",
        "the requirement does not have the load mode condition ",
        t->mode_condition);
}

/* True when the case states each condition that the test binds, and when its
 * load mode is that of the test, or open, or not necessary. */
static bool fits(const CpSystemTest *test, const CpOperatingCase *item)
{
    for (size_t i = 0U; i < test->parameter_count; ++i) {
        const char *name = test->parameters[i].condition;
        if (name[0] != '\0'
            && find_condition(item, CP_CONDITION_QUANTITY, name) == NULL) {
            return false;
        }
    }
    for (size_t i = 0U; i < item->condition_count; ++i) {
        const CpCondition *c = &item->conditions[i];
        if (test->has_mode && c->kind == CP_CONDITION_LOAD_MODE
            && c->load_mode != CP_LOAD_MODE_UNSPECIFIED
            && c->load_mode != test->mode) {
            return false;
        }
    }
    return true;
}

/* The first condition of the case that the test does not set or state, or NULL.
 * An open load mode needs no statement: its runs are ambiguous. */
static const CpCondition *open_condition(const CpSystemTest *test, // NOLINT(bugprone-easily-swappable-parameters)
                                         const CpOperatingCase *item)
{
    for (size_t i = 0U; i < item->condition_count; ++i) {
        const CpCondition *c = &item->conditions[i];
        bool good = true;
        if (c->kind == CP_CONDITION_QUANTITY) {
            good = is_bound(test, c->name);
        } else if (c->load_mode != CP_LOAD_MODE_UNSPECIFIED) {
            good = (bool)(test->has_mode
                          && cp_text_is(test->mode_condition, c->name));
        }
        if (!good) {
            return c;
        }
    }
    return NULL;
}

/* A stated load mode that no evaluated point has would be ignored. The mode of
 * an evaluated point is open or that of the test, so its name is sufficient. */
static bool has_stated_mode(const Pair *pair)
{
    bool found = (bool)!pair->test->has_mode;
    for (size_t i = 0U; i < pair->requirement->case_count && !found; ++i) {
        const CpOperatingCase *item = &pair->requirement->cases[i];
        found = (bool)(((pair->bound->points >> (unsigned)item->point) & 1U)
                           != 0U
                       && find_condition(item, CP_CONDITION_LOAD_MODE,
                                         pair->test->mode_condition) != NULL);
    }
    return found;
}

/* A test without an operating point has no run, so its measure would not be in
 * the report. This does not depend on the other tests: a dip that only this
 * test measures must not pass because another test evaluates the point. */
static bool has_point(const Binder *b, const Pair *pair)
{
    if (pair->bound->points != 0U) {
        return has_stated_mode(pair) ? true
            : refuse_test(b, pair, "no_operating_point",
                "no operating point that the test evaluates has the load mode condition ",
                pair->test->mode_condition);
    }
    for (size_t i = 0U; i < pair->requirement->case_count; ++i) {
        const CpOperatingCase *item = &pair->requirement->cases[i];
        const CpCondition *c = open_condition(pair->test, item);
        if (c != NULL && fits(pair->test, item)) {
            return refuse_test(b, pair, "unbound_condition",
                "the test does not set or state the condition ", c->name);
        }
    }
    return refuse_test(b, pair, "no_operating_point",
        "no operating point of the requirement has the load mode and the conditions of the test",
        NULL);
}

static bool bind_test(const Binder *b, size_t index)
{
    size_t requirement = 0U;
    CpSystemBoundTest *bound = &b->binding->tests[index];
    const CpSystemTest *test = &b->scenario->tests[index];
    if (!find_requirement(b, test->requirement, &requirement)) {
        return false;
    }
    bound->requirement = requirement;
    const CpRequirement *r = &b->requirements->requirements[requirement];
    const Pair pair = {test, r, bound};
    if (!bind_method(b, &pair) || !bind_measure(b, &pair)
        || !check_mode(b, &pair)) {
        return false;
    }
    for (size_t i = 0U; i < test->parameter_count; ++i) {
        if (!bind_parameter(b, &pair, i)) {
            return false;
        }
    }
    for (size_t i = 0U; i < r->case_count; ++i) {
        if (fits(test, &r->cases[i])
            && open_condition(test, &r->cases[i]) == NULL) {
            bound->points |= 1U << (unsigned)r->cases[i].point;
        }
    }
    return has_point(b, &pair);
}

/* Coverage of all tests */

/* The points of the tests before this one with the same requirement and the
 * same method, or of all other such tests. */
static unsigned points_of_others(const Binder *b, size_t index, bool before)
{
    const CpSystemBoundTest *tests = b->binding->tests;
    const size_t end = before ? index : b->scenario->test_count;
    unsigned points = 0U;
    for (size_t i = 0U; i < end; ++i) {
        if (i != index && tests[i].requirement == tests[index].requirement
            && tests[i].verification == tests[index].verification) {
            points |= tests[i].points;
        }
    }
    return points;
}

/* Two tests of one point would give two results. A point with an open load mode
 * has no result, so it stays with the first test that fits. */
static bool separate(const Binder *b, const Pair *pair, size_t index)
{
    const unsigned other = points_of_others(b, index, true);
    for (size_t i = 0U; i < pair->requirement->case_count; ++i) {
        const CpOperatingCase *item = &pair->requirement->cases[i];
        const unsigned point = 1U << (unsigned)item->point;
        if ((other & pair->bound->points & point) == 0U) {
            continue;
        }
        if (!cp_requirement_case_is_load_ambiguous(item)) {
            return refuse_test(b, pair, "duplicate_test",
                "another test with the same method evaluates the operating point ",
                cp_operating_point_name(item->point));
        }
        pair->bound->points &= ~point;
    }
    return true;
}

/* Tell the user which condition is missing if no test evaluates the point. */
static bool check_open(const Binder *b, const Pair *pair, size_t index)
{
    const unsigned all = points_of_others(b, index, false)
        | pair->bound->points;
    for (size_t i = 0U; i < pair->requirement->case_count; ++i) {
        const CpOperatingCase *item = &pair->requirement->cases[i];
        const CpCondition *c = open_condition(pair->test, item);
        if (c != NULL && ((all >> (unsigned)item->point) & 1U) == 0U
            && fits(pair->test, item)) {
            return refuse_test(b, pair, "unbound_condition",
                "the test does not set or state the condition ", c->name);
        }
    }
    return true;
}

/* After a load step, a dip can recover before the last sample. A point with an
 * open load mode has no result, and the order of the tests decides which test
 * has it. So it is not checked here. */
static bool check_final(const Binder *b, const Pair *pair)
{
    bool good = true;
    for (size_t i = 0U; i < pair->requirement->case_count; ++i) {
        const CpOperatingCase *item = &pair->requirement->cases[i];
        if (item->point == CP_OPERATING_TRANSIENT
            && ((pair->bound->points >> (unsigned)item->point) & 1U) != 0U
            && !cp_requirement_case_is_load_ambiguous(item)) {
            good = false;
        }
    }
    return good || pair->test->measure.kind != CP_SYSTEM_FINAL
        ? true : refuse_test(b, pair, "measure_mismatch",
            "the measure final is one sample, and it does not show a transient that recovers. Use the measure range, minimum or maximum.",
            NULL);
}

static bool check_coverage(const Binder *b)
{
    for (size_t i = 0U; i < b->scenario->test_count; ++i) {
        CpSystemBoundTest *bound = &b->binding->tests[i];
        const Pair pair = {&b->scenario->tests[i],
            &b->requirements->requirements[bound->requirement], bound};
        if (!separate(b, &pair, i) || !check_open(b, &pair, i)
            || !check_final(b, &pair)) {
            return false;
        }
        bound->covers = (bool)(bound->points != 0U);
    }
    return true;
}

bool cp_system_bind(const CpSystemBindInput *input, CpSystemBinding *binding,
                    CpError *error)
{
    if (input == NULL || binding == NULL || error == NULL
        || input->scenario == NULL || input->circuit == NULL
        || input->requirements == NULL || input->current == NULL) {
        return false;
    }
    cp_error_clear(error);
    cp_zero_bytes(binding, sizeof *binding);
    const Binder b = {input->scenario, input->circuit,
                      &input->requirements->requirements, binding, error};
    if (!check_review(&b, input->current) || !check_ports(&b)
        || !check_gaps(&b)) {
        return false;
    }
    for (size_t i = 0U; i < input->scenario->test_count; ++i) {
        if (!bind_test(&b, i)) {
            return false;
        }
    }
    return check_coverage(&b);
}
