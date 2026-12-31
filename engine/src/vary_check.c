#include "text.h"
#include "vary_study.h"

/* The check of a study against the bench, the requirements and the design. A
 * study that does not agree with them is refused before the first simulation. */

typedef struct {
    const CpVaryStudy *study;
    const CpVaryBasis *basis;
    const CpBenchTest *test;
    const CpRequirement *requirement;
    CpError *error;
} Check;

static bool fail(const Check *c, const char *reason, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                 const char *message)
{
    char out[CP_ERROR_CAP];
    CpText text;
    if (c->error->status != CP_STATUS_OK) {
        return false;
    }
    cp_text_init(&text, out, sizeof out);
    cp_text_add(&text, subject);
    cp_text_add(&text, ": ");
    cp_text_add(&text, message);
    cp_error_set(c->error, CP_STATUS_INPUT, "invalid_input", reason,
        text.failed ? message : out,
        "Correct the study, and have it reviewed again. See docs/variation-study.md.");
    return false;
}

const CpOperatingCase *cp_vary_case(const CpRequirement *requirement,
                                    CpOperatingPoint point)
{
    for (size_t i = 0U; requirement != NULL && i < requirement->case_count;
         ++i) {
        if (requirement->cases[i].point == point) {
            return &requirement->cases[i];
        }
    }
    return NULL;
}

int cp_vary_part(const CpBench *bench, const char *reference)
{
    for (size_t i = 0U; i < bench->part_count; ++i) {
        if (cp_text_is(bench->parts[i].reference, reference)) {
            return (int)i;
        }
    }
    return CP_BENCH_NONE;
}

/* Test */

static bool find_test(Check *c, size_t *index)
{
    const CpBench *bench = c->basis->bench;
    if (!cp_text_is(c->study->bench_hash, c->basis->bench_hash)) {
        return fail(c, "bench_changed", "bench",
            "The file of the bench does not have this hash. Examine the bench and the study.");
    }
    for (size_t i = 0U; i < bench->test_count && c->test == NULL; ++i) {
        if (cp_text_is(bench->tests[i].id, c->study->test)) {
            c->test = &bench->tests[i];
            *index = i;
        }
    }
    if (c->test == NULL) {
        return fail(c, "unknown_test", "test",
                    "The bench has no test with this id.");
    }
    c->requirement = cp_bench_requirement(c->basis->requirements,
                                          c->test->requirement);
    const CpOperatingCase *item = cp_vary_case(c->requirement,
                                               c->study->point);
    return item != NULL && cp_bench_covers(c->test, item) ? true
        : fail(c, "unknown_operating_point", "operating_point",
               "The test does not cover this operating point.");
}

/* Conditions */

static const CpVaryCondition *find_condition(const CpVaryStudy *s,
                                             const char *name)
{
    for (size_t i = 0U; i < s->condition_count; ++i) {
        if (cp_text_is(s->conditions[i].name, name)) {
            return &s->conditions[i];
        }
    }
    return NULL;
}

/* True if low <= value <= high. False also for another dimension. */
static bool inside(const CpQuantity *value, const CpQuantity *low, // NOLINT(bugprone-easily-swappable-parameters)
                   const CpQuantity *high)
{
    int below = 0;
    int above = 0;
    return (bool)(cp_quantity_compare(value, low, &below)
                  && cp_quantity_compare(value, high, &above)
                  && below >= 0 && above <= 0);
}

static bool same_dimension(CpUnit left, CpUnit right)
{
    CpDimension a = CP_DIM_NONE;
    CpDimension b = CP_DIM_NONE;
    return (bool)(cp_unit_dimension(left, &a) && cp_unit_dimension(right, &b)
                  && a == b);
}

static bool check_condition(const Check *c, const CpCondition *stated)
{
    const CpVaryCondition *found = find_condition(c->study, stated->name);
    if (found == NULL) {
        return fail(c, "missing_condition", stated->name,
                    "The study has no value for this condition of the operating point.");
    }
    if (!same_dimension(found->value.unit, stated->min.unit)) {
        return fail(c, "incompatible_unit", stated->name,
                    "The unit does not have the dimension of the condition.");
    }
    return inside(&found->value, &stated->min, &stated->max) ? true
        : fail(c, "condition_outside_range", stated->name,
               "The value is outside the range of the requirement.");
}

static bool check_conditions(const Check *c)
{
    const CpOperatingCase *item = cp_vary_case(c->requirement,
                                               c->study->point);
    size_t used = 0U;
    for (size_t i = 0U; i < item->condition_count; ++i) {
        if (item->conditions[i].kind != CP_CONDITION_QUANTITY) {
            continue;
        }
        if (!check_condition(c, &item->conditions[i])) {
            return false;
        }
        used++;
    }
    /* Each name is in the study one time, so another number means that the
     * operating point does not have one of them. */
    if (used != c->study->condition_count) {
        return fail(c, "unknown_condition", "conditions",
            "The operating point has no condition with a quantity for one of these names.");
    }
    return item->condition_count + c->study->parameter_count
            <= (size_t)CP_SIM_MAX_SETTINGS ? true
        : fail(c, "limit_exceeded", "parameters",
               "The parameters and all conditions of the operating point are more than 18.");
}

/* The bench was checked at the ends of the ranges. A value between them can
 * remove a step or an amplitude, for example 0 between -1 and 1. So check the
 * bench again with the values of the study. */
static bool check_stimuli(const Check *c)
{
    CpOperatingCase saved;
    CpOperatingCase *item = NULL;
    CpRequirementSet *set = c->basis->requirements;
    for (size_t i = 0U; i < set->requirement_count && item == NULL; ++i) {
        CpRequirement *r = &set->requirements[i];
        for (size_t k = 0U; r == c->requirement && k < r->case_count; ++k) {
            item = r->cases[k].point == c->study->point ? &r->cases[k] : item;
        }
    }
    if (item == NULL) {
        return false;
    }
    saved = *item;
    for (size_t i = 0U; i < item->condition_count; ++i) {
        const CpVaryCondition *v = find_condition(c->study,
                                                  item->conditions[i].name);
        if (v != NULL && item->conditions[i].kind == CP_CONDITION_QUANTITY) {
            item->conditions[i].min = v->value;
            item->conditions[i].max = v->value;
        }
    }
    const bool good = cp_bench_check(c->basis->bench, set, c->error);
    *item = saved;
    return good;
}

/* Parameters */

static bool check_values(const Check *c, const CpVaryParameter *p, int part)
{
    int order = 1;
    CpSimTolerance range;
    if (!cp_deck_tolerance(c->basis->bench, c->basis->circuit, part, &range)) {
        return fail(c, "unsupported_parameter", p->component,
                    "The value of this part cannot vary, for example because it is 0 or too large.");
    }
    if (!same_dimension(p->nominal.unit, range.nominal.unit)) {
        return fail(c, "incompatible_unit", p->component,
                    "The unit does not have the dimension of the value.");
    }
    if (!cp_quantity_compare(&p->nominal, &range.nominal, &order)
        || order != 0) {
        return fail(c, "nominal_changed", p->component,
                    "The nominal value is not the value in the schematic.");
    }
    return inside(&p->min, &range.min, &range.max)
            && inside(&p->max, &range.min, &range.max) ? true
        : fail(c, "bounds_outside_tolerance", p->component,
               "A bound is outside the tolerance of the bench, so no corner shows it. State a larger tolerance in the bench.");
}

static bool check_parameter(const Check *c, const CpVaryParameter *p)
{
    const CpBench *bench = c->basis->bench;
    const CpDeckCircuit *circuit = c->basis->circuit;
    const int part = cp_vary_part(bench, p->component);
    if (part == CP_BENCH_NONE) {
        return fail(c, "unknown_component", p->component,
                    "The bench has no part with this reference.");
    }
    if (bench->parts[part].kind > CP_BENCH_INDUCTOR) {
        return fail(c, "unsupported_parameter", p->component,
            "Only a resistor, a capacitor or an inductor of the bench can vary.");
    }
    if (!bench->parts[part].has_tolerance) {
        return fail(c, "tolerance_not_stated", p->component,
                    "The bench states no tolerance_percent for this part.");
    }
    /* Then no sample runs, and a part can be without a value. */
    if (circuit->problem[0] != '\0') {
        return true;
    }
    return circuit->parts[part].used ? check_values(c, p, part)
        : fail(c, "unsupported_parameter", p->component,
               "This part is not fitted, so its value has no effect.");
}

static bool check_parameters(const Check *c)
{
    for (size_t i = 0U; i < c->study->parameter_count; ++i) {
        if (!check_parameter(c, &c->study->parameters[i])) {
            return false;
        }
    }
    for (size_t i = 0U; i < c->test->tolerance_count; ++i) {
        const char *name = c->basis->bench->parts[c->test->tolerances[i]]
            .reference;
        if (cp_vary_parameter(c->study, name)
            >= (size_t)CP_VARY_MAX_PARAMETERS) {
            return fail(c, "missing_parameter", name,
                "The test of the bench varies this part, so the study must vary it too.");
        }
    }
    return true;
}

static bool convert(CpQuantity *value, CpUnit unit)
{
    const CpQuantity from = {INT64_C(1), value->unit};
    const CpQuantity to = {INT64_C(1), unit};
    int64_t large = 0;
    int64_t small = 0;
    if (!cp_quantity_canonical(&from, &large)
        || !cp_quantity_canonical(&to, &small) || small < 1
        || large % small != 0) {
        return false;
    }
    const int64_t ratio = large / small;
    if (ratio < 1 || value->value_micro > INT64_MAX / ratio
        || value->value_micro < -(INT64_MAX / ratio)) {
        return false;
    }
    value->value_micro *= ratio;
    value->unit = unit;
    return true;
}

bool cp_vary_limits(const CpLimit *limits, CpLimit *out)
{
    const CpQuantity min = {INT64_C(1), limits->min.unit};
    const CpQuantity max = {INT64_C(1), limits->max.unit};
    int order = 0;
    *out = *limits;
    if (!limits->has_min || !limits->has_max) {
        return (bool)(limits->has_min || limits->has_max);
    }
    if (!cp_quantity_compare(&min, &max, &order)) {
        return false;
    }
    const CpUnit unit = order < 0 ? min.unit : max.unit;
    return (bool)(convert(&out->min, unit) && convert(&out->max, unit));
}

/* A tolerance below the resolution of the report would permit nothing, but the
 * study would state another number. */
static bool check_tolerance(const Check *c)
{
    CpDimension wanted = CP_DIM_NONE;
    CpDimension found = CP_DIM_NONE;
    CpLimit limits;
    int order = 0;
    const CpQuantity *tolerance = &c->study->replay_tolerance;
    if (!cp_measurement_dimension(c->requirement->measurement, &wanted)
        || !cp_unit_dimension(tolerance->unit, &found) || wanted != found) {
        return fail(c, "incompatible_unit", "replay_tolerance",
                    "The unit does not have the dimension of the measurement.");
    }
    /* The reader of the requirements refuses such a limit first. */
    if (!cp_vary_limits(&c->requirement->limits, &limits)) {
        return fail(c, "limit_out_of_range", "test",
            "The limits of the requirement cannot be stated in the smaller one of their units.");
    }
    const CpQuantity step = {INT64_C(1), limits.has_min ? limits.min.unit
                                                        : limits.max.unit};
    return tolerance->value_micro == 0
            || (cp_quantity_compare(tolerance, &step, &order) && order >= 0)
        ? true : fail(c, "tolerance_too_small", "replay_tolerance",
            "The tolerance is above 0 and below a millionth of the unit of the measured values. State 0, or a limit with a smaller unit.");
}

bool cp_vary_study_check(const CpVaryStudy *study, const CpVaryBasis *basis,
                         size_t *test, CpError *error)
{
    if (study == NULL || basis == NULL || test == NULL || error == NULL
        || basis->bench == NULL || basis->bench_hash == NULL
        || basis->requirements == NULL || basis->circuit == NULL) {
        return false;
    }
    Check c = {study, basis, NULL, NULL, error};
    return (bool)(find_test(&c, test) && check_conditions(&c)
                  && check_parameters(&c) && check_tolerance(&c)
                  && check_stimuli(&c));
}
