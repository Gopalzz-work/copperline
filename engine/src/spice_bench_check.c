#include "spice_bench.h"
#include "text.h"

/* The most values that one test can have. */
enum {
    MAX_USES = 6 * CP_BENCH_MAX_ELEMENTS + 3,
    PREFIX_LENGTH = 8
};

typedef enum {
    SIGN_ANY = 0,
    SIGN_NOT_NEGATIVE = 1,
    SIGN_POSITIVE = 2
} Sign;

/* A value of a test with what it must be. applied is false for a level of the
 * measurement: it changes nothing in the circuit. */
typedef struct {
    const CpBenchValue *value;
    bool applied;
    CpDimension dimension;
    Sign sign;
    const char *owner;
} Use;

typedef struct {
    Use items[MAX_USES];
    size_t count;
} Uses;

static bool fail(const CpBenchTest *test, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                 const char *message, const char *subject, CpError *error)
{
    char out[CP_ERROR_CAP];
    CpText text;
    if (error->status != CP_STATUS_OK) {
        return false;
    }
    cp_text_init(&text, out, sizeof out);
    cp_text_add(&text, "Test ");
    cp_text_add(&text, test->id);
    cp_text_add(&text, ": ");
    cp_text_add(&text, message);
    cp_text_add(&text, subject);
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason,
        text.failed ? message : out,
        "Make the test bench and the requirements agree, and run the command again.");
    return false;
}

const CpRequirement *cp_bench_requirement(const CpRequirementSet *set,
                                          const char *id)
{
    for (size_t i = 0U; set != NULL && i < set->requirement_count; ++i) {
        if (cp_text_is(set->requirements[i].id, id)) {
            return &set->requirements[i];
        }
    }
    return NULL;
}

bool cp_bench_value(const CpBenchValue *value, const CpSimRun *run,
                    double *out)
{
    if (value == NULL || out == NULL || !value->present) {
        return false;
    }
    const CpQuantity *quantity = value->condition[0] == '\0' ? &value->value
        : cp_sim_setting(run, CP_SIM_SETTING_CONDITION, value->condition);
    return cp_sim_to_si(quantity, out);
}

/* Values of a test */

static void use(Uses *uses, const CpBenchValue *value, CpDimension dimension, // NOLINT(bugprone-easily-swappable-parameters)
                Sign sign, const char *owner)
{
    if (value->present && uses->count < (size_t)MAX_USES) {
        const Use item = {value, true, dimension, sign, owner};
        uses->items[uses->count] = item;
        uses->count++;
    }
}

static void use_element(Uses *uses, const CpBenchElement *e)
{
    static const struct {
        CpDimension dimension;
        Sign sign;
    } kinds[] = {{CP_DIM_VOLTAGE, SIGN_ANY}, {CP_DIM_CURRENT, SIGN_ANY},
                 {CP_DIM_RESISTANCE, SIGN_POSITIVE},
                 {CP_DIM_CAPACITANCE, SIGN_NOT_NEGATIVE}};
    const CpDimension dimension = kinds[e->kind].dimension;
    use(uses, &e->value, dimension, kinds[e->kind].sign, e->name);
    use(uses, &e->from, dimension, SIGN_ANY, e->name);
    use(uses, &e->ac, dimension, SIGN_NOT_NEGATIVE, e->name);
}

static void collect(Uses *uses, const CpBenchTest *t)
{
    const CpBenchMeasure *m = &t->measure;
    const CpDimension measured = m->current ? CP_DIM_CURRENT : CP_DIM_VOLTAGE;
    uses->count = 0U;
    for (size_t i = 0U; i < t->element_count; ++i) {
        use_element(uses, &t->elements[i]);
    }
    use(uses, &t->temperature, CP_DIM_TEMPERATURE, SIGN_ANY, "temperature");
    const size_t applied = uses->count;
    use(uses, &m->level, measured, SIGN_ANY, "level");
    use(uses, &m->to_level, measured, SIGN_ANY, "to_level");
    for (size_t i = applied; i < uses->count; ++i) {
        uses->items[i].applied = false;
    }
}

static bool sign_ok(const CpQuantity *quantity, Sign sign)
{
    return (bool)(sign == SIGN_ANY || quantity->value_micro > 0
                  || (sign == SIGN_NOT_NEGATIVE && quantity->value_micro == 0));
}

static bool quantity_ok(const CpBenchTest *t, const Use *item,
                        const CpQuantity *quantity, CpError *error)
{
    CpDimension found = CP_DIM_NONE;
    if (!cp_unit_dimension(quantity->unit, &found)
        || found != item->dimension) {
        return fail(t, "incompatible_unit",
            "The unit does not have the dimension of this member: ",
            item->owner, error);
    }
    return sign_ok(quantity, item->sign) ? true
        : fail(t, "invalid_value", "The value is zero or negative: ",
               item->owner, error);
}

/* Conditions */

static const CpCondition *find_condition(const CpOperatingCase *item,
                                         const char *name)
{
    for (size_t i = 0U; i < item->condition_count; ++i) {
        if (item->conditions[i].kind == CP_CONDITION_QUANTITY
            && cp_text_is(item->conditions[i].name, name)) {
            return &item->conditions[i];
        }
    }
    return NULL;
}

static bool is_applied(const Uses *uses, const char *condition)
{
    for (size_t i = 0U; i < uses->count; ++i) {
        if (uses->items[i].applied
            && cp_text_is(uses->items[i].value->condition, condition)) {
            return true;
        }
    }
    return false;
}

static bool check_use(const CpBenchTest *t, const Use *item,
                      const CpOperatingCase *point, CpError *error)
{
    if (item->value->condition[0] == '\0') {
        return quantity_ok(t, item, &item->value->value, error);
    }
    const CpCondition *c = find_condition(point, item->value->condition);
    if (c == NULL) {
        return fail(t, "unknown_condition",
            "An operating point of the requirement has no condition with a quantity and this name: ",
            item->value->condition, error);
    }
    return (bool)(quantity_ok(t, item, &c->min, error)
                  && quantity_ok(t, item, &c->max, error));
}

static bool check_point(const CpBenchTest *t, const Uses *uses,
                        const CpOperatingCase *point, CpError *error)
{
    for (size_t i = 0U; i < uses->count; ++i) {
        if (!check_use(t, &uses->items[i], point, error)) {
            return false;
        }
    }
    for (size_t i = 0U; i < point->condition_count; ++i) {
        const CpCondition *c = &point->conditions[i];
        if (c->kind == CP_CONDITION_QUANTITY && !is_applied(uses, c->name)) {
            return fail(t, "unbound_condition",
                "No stimulus and no temperature applies this condition of the requirement: ",
                c->name, error);
        }
    }
    return true;
}

/* Measurement */

static CpDimension measured_dimension(const CpBenchMeasure *m)
{
    if (m->function == CP_BENCH_TIME_TO
        || m->function == CP_BENCH_TIME_BETWEEN) {
        return CP_DIM_TIME;
    }
    if (m->function == CP_BENCH_CROSSING_FREQUENCY) {
        return CP_DIM_FREQUENCY;
    }
    return m->current ? CP_DIM_CURRENT : CP_DIM_VOLTAGE;
}

/* The two levels of a rise time must be in the order of the edge. */
static bool levels_ok(const CpBenchTest *t, CpError *error)
{
    const CpBenchMeasure *m = &t->measure;
    double first = 0.0;
    double second = 0.0;
    if (m->function != CP_BENCH_TIME_BETWEEN
        || !cp_bench_value(&m->level, NULL, &first)
        || !cp_bench_value(&m->to_level, NULL, &second)) {
        return true;
    }
    return (m->rising ? first < second : first > second) ? true
        : fail(t, "invalid_value",
               "The levels do not have the order of the edge", ".", error);
}

bool cp_bench_covers(const CpBenchTest *test, const CpOperatingCase *point)
{
    return (bool)(test != NULL && point != NULL
                  && (test->points == 0U
                      || (test->points & (1U << (unsigned)point->point))
                          != 0U));
}

/* Check each operating point of the test. The nominal one has no corners. */
static bool check_points(const CpBenchTest *t, const CpRequirement *r,
                         CpError *error)
{
    bool corners = false;
    Uses uses;
    collect(&uses, t);
    for (size_t i = 0U; i < r->case_count; ++i) {
        if (!cp_bench_covers(t, &r->cases[i])) {
            continue;
        }
        if (!check_point(t, &uses, &r->cases[i], error)) {
            return false;
        }
        corners = (bool)(corners
                         || r->cases[i].point != CP_OPERATING_NOMINAL);
    }
    return corners || t->tolerance_count == 0U ? true
        : fail(t, "unused_tolerance",
            "The operating point nominal uses the nominal value of each part, so vary has no effect",
            ".", error);
}

static bool check_test(const CpBenchTest *t, const CpRequirementSet *set,
                       CpError *error)
{
    static const char prefix[] = "ngspice:";
    const CpRequirement *r = cp_bench_requirement(set, t->requirement);
    CpDimension wanted = CP_DIM_NONE;
    if (r == NULL) {
        return fail(t, "unknown_requirement",
                    "The requirements have no item with this ID: ",
                    t->requirement, error);
    }
    for (size_t i = 0U; i < (size_t)PREFIX_LENGTH; ++i) {
        if (t->method[i] != prefix[i]) {
            return fail(t, "unsupported_method",
                        "The method must start with ngspice: ", t->method,
                        error);
        }
    }
    if (!cp_measurement_dimension(r->measurement, &wanted)
        || wanted != measured_dimension(&t->measure)) {
        return fail(t, "incompatible_measurement",
            "The measurement does not have the dimension of the requirement: ",
            cp_measurement_name(r->measurement), error);
    }
    return (bool)(check_points(t, r, error) && levels_ok(t, error));
}

bool cp_bench_check(const CpBench *bench, const CpRequirementSet *set,
                    CpError *error)
{
    if (bench == NULL || set == NULL || error == NULL) {
        return false;
    }
    for (size_t i = 0U; i < bench->test_count; ++i) {
        if (!check_test(&bench->tests[i], set, error)) {
            return false;
        }
    }
    return true;
}
