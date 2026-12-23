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
 * measurement, which changes nothing in the circuit, and for a value that a
 * step does not have in the measured time. */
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

/* Times of a transient */

/* The times that decide the measured value, in seconds. The function final
 * uses only the last one. */
typedef struct {
    double start;
    double stop;
} Span;

/* The relative error of a time as a double, with a reserve. */
static const double same_time = 1e-9;

/* A time of a bench is always a fixed value. */
static double seconds(const CpBenchValue *value, double otherwise)
{
    double out = 0.0;
    return cp_bench_value(value, NULL, &out) ? out : otherwise;
}

static Span measured_span(const CpBenchTest *t)
{
    Span span = {0.0, seconds(&t->measure.stop, seconds(&t->stop, 0.0))};
    span.start = t->measure.function == CP_BENCH_FINAL ? span.stop
        : seconds(&t->measure.start, 0.0);
    return span;
}

/* The time at which the pulse starts to go back. */
static double pulse_end(const CpBenchElement *e)
{
    return seconds(&e->delay, 0.0) + seconds(&e->rise, 0.0)
        + seconds(&e->width, 0.0);
}

/* True if the source has its value for a part of the measured time.
 * check_steps makes sure that the step ends before the measured time ends. */
static bool holds_value(const CpBenchTest *t, const CpBenchElement *e)
{
    return (bool)(!e->step || !e->width.present
                  || measured_span(t).start
                      <= pulse_end(e) * (1.0 + same_time));
}

/* The same for the value before the step. A pulse goes back to it. */
static bool holds_from(const CpBenchTest *t, const CpBenchElement *e)
{
    return (bool)(e->width.present
                  || measured_span(t).start
                      <= seconds(&e->delay, 0.0) * (1.0 + same_time));
}

/* Each edge of a step is before the end of the measured time. If not, the step
 * has no effect on the value, but the report shows its conditions. */
static bool check_steps(const CpBenchTest *t, CpError *error)
{
    const Span span = measured_span(t);
    for (size_t i = 0U; i < t->element_count; ++i) {
        const CpBenchElement *e = &t->elements[i];
        const double back = e->width.present ? seconds(&e->rise, 0.0) : 0.0;
        if (e->step
            && pulse_end(e) + back >= span.stop * (1.0 - same_time)) {
            return fail(t, "unused_step",
                "The step of this stimulus does not end before the measured time ends: ",
                e->name, error);
        }
    }
    return true;
}

bool cp_bench_steps_begin(const CpBenchTest *test, double time)
{
    for (size_t i = 0U; test != NULL && i < test->element_count; ++i) {
        if (test->elements[i].step
            && time * (1.0 + same_time)
                < seconds(&test->elements[i].delay, 0.0)) {
            return false;
        }
    }
    return (bool)(test != NULL);
}

static void use(Uses *uses, const CpBenchValue *value, bool applied, // NOLINT(bugprone-easily-swappable-parameters)
                CpDimension dimension, Sign sign, const char *owner)
{
    if (value->present && uses->count < (size_t)MAX_USES) {
        const Use item = {value, applied, dimension, sign, owner};
        uses->items[uses->count] = item;
        uses->count++;
    }
}

static void use_element(Uses *uses, const CpBenchTest *t,
                        const CpBenchElement *e)
{
    static const struct {
        CpDimension dimension;
        Sign sign;
    } kinds[] = {{CP_DIM_VOLTAGE, SIGN_ANY}, {CP_DIM_CURRENT, SIGN_ANY},
                 {CP_DIM_RESISTANCE, SIGN_POSITIVE},
                 {CP_DIM_CAPACITANCE, SIGN_NOT_NEGATIVE}};
    const CpDimension dimension = kinds[e->kind].dimension;
    use(uses, &e->value, holds_value(t, e), dimension, kinds[e->kind].sign,
        e->name);
    use(uses, &e->from, holds_from(t, e), dimension, SIGN_ANY, e->name);
    use(uses, &e->ac, true, dimension, SIGN_NOT_NEGATIVE, e->name);
}

static void collect(Uses *uses, const CpBenchTest *t)
{
    const CpBenchMeasure *m = &t->measure;
    const CpDimension measured = m->current ? CP_DIM_CURRENT : CP_DIM_VOLTAGE;
    uses->count = 0U;
    for (size_t i = 0U; i < t->element_count; ++i) {
        use_element(uses, t, &t->elements[i]);
    }
    use(uses, &t->temperature, true, CP_DIM_TEMPERATURE, SIGN_ANY,
        "temperature");
    use(uses, &m->level, false, measured, SIGN_ANY, "level");
    use(uses, &m->to_level, false, measured, SIGN_ANY, "to_level");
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

/* The lowest and the highest value at an operating point. */
typedef struct {
    CpQuantity min;
    CpQuantity max;
} Range;

static bool range_of(const CpBenchValue *value, const CpOperatingCase *point,
                     Range *out)
{
    out->min = value->value;
    out->max = value->value;
    if (value->condition[0] == '\0') {
        return value->present;
    }
    const CpCondition *c = find_condition(point, value->condition);
    if (c != NULL) {
        out->min = c->min;
        out->max = c->max;
    }
    return (bool)(c != NULL);
}

static bool same_quantity(const CpQuantity *left, const CpQuantity *right)
{
    int order = 1;
    return (bool)(cp_quantity_compare(left, right, &order) && order == 0);
}

/* A step from a value to the same value is not a step. One corner can have
 * such a step if another one has a change. */
static bool step_changes(const CpBenchElement *e, const CpOperatingCase *point)
{
    Range from;
    Range to;
    if (!e->step || !range_of(&e->from, point, &from)
        || !range_of(&e->value, point, &to)) {
        return true;
    }
    if (e->from.condition[0] != '\0'
        && cp_text_is(e->from.condition, e->value.condition)) {
        return false;
    }
    return (bool)!(same_quantity(&from.min, &from.max)
                   && same_quantity(&to.min, &to.max)
                   && same_quantity(&from.min, &to.min));
}

/* An AC analysis in which each amplitude is 0 gives 0 at each frequency. An
 * amplitude is not negative, and one corner has each lowest value. */
static bool has_amplitude(const CpBenchTest *t, const CpOperatingCase *point)
{
    Range range;
    for (size_t i = 0U; i < t->element_count; ++i) {
        if (range_of(&t->elements[i].ac, point, &range)
            && range.min.value_micro > 0) {
            return true;
        }
    }
    return (bool)(t->analysis != CP_BENCH_AC);
}

/* The levels of a rise time have the order of the edge in each corner. */
static bool levels_ok(const CpBenchMeasure *m, const CpOperatingCase *point)
{
    Range first;
    Range second;
    int order = 0;
    if (m->function != CP_BENCH_TIME_BETWEEN
        || !range_of(&m->level, point, &first)
        || !range_of(&m->to_level, point, &second)) {
        return true;
    }
    return (bool)(cp_quantity_compare(m->rising ? &first.max : &second.max,
                                      m->rising ? &second.min : &first.min,
                                      &order)
                  && order < 0);
}

/* The values of the test have an effect at this operating point. */
static bool check_effect(const CpBenchTest *t, const CpOperatingCase *point,
                         CpError *error)
{
    for (size_t i = 0U; i < t->element_count; ++i) {
        if (!step_changes(&t->elements[i], point)) {
            return fail(t, "unused_step",
                "The step of this stimulus has the same value before and after it: ",
                t->elements[i].name, error);
        }
    }
    if (!has_amplitude(t, point)) {
        return fail(t, "missing_stimulus",
            "Each run of an AC analysis needs a source with an amplitude ac of more than 0",
            ".", error);
    }
    return levels_ok(&t->measure, point) ? true
        : fail(t, "invalid_value",
               "The levels do not have the order of the edge", ".", error);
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
                "No stimulus and no temperature applies this condition of the requirement in the measured time: ",
                c->name, error);
        }
    }
    return check_effect(t, point, error);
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
    return (bool)(check_steps(t, error) && check_points(t, r, error));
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
