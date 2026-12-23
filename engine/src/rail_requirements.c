#include "rail_eval.h"
#include "requirements_internal.h"
#include "text.h"

/* The requirements that a rail or a sequence names. A requirement that no
 * declaration names is not checked. Only a reviewed statement takes it out of
 * the scope. */

typedef struct {
    const CpRailEval *eval;
    size_t index;
    const CpRequirement *requirement;
    int owner;
} Job;

static CpRailResult *begin(const Job *job, const char *kind, const char *item, // NOLINT(bugprone-easily-swappable-parameters)
                           int point)
{
    const CpRailKey key = {kind, job->requirement->id, item, point,
                           CP_RAIL_NONE};
    CpRailResult *r = cp_rail_begin(job->eval, &key);
    if (r != NULL) {
        cp_rail_mark(job->eval, &r->trace, CP_RAIL_INPUT_REQUIREMENT,
                     job->index);
        (void)cp_copy(r->requirement, sizeof r->requirement,
                      job->requirement->id);
    }
    return r;
}

static void block(const Job *job, CpRailResult *r, CpRailCode code)
{
    cp_rail_block_input(job->eval, &r->trace, code, CP_RAIL_INPUT_REQUIREMENT,
                        job->index);
    cp_rail_finish(r, CP_RAIL_CODE_NONE);
}

/* One canonical bound of a requirement. */
static bool bound(bool stated, const CpQuantity *quantity, int64_t *out)
{
    return (bool)(stated && cp_quantity_canonical(quantity, out));
}

/* Compare a range with the limits, and keep the side with the smaller margin. */
static void compare_range(const Job *job, CpRailResult *r,
                          const int64_t range[2], CpDimension dimension)
{
    const CpLimit *limits = &job->requirement->limits;
    int64_t low = 0;
    int64_t high = 0;
    int64_t below = INT64_MAX;
    int64_t above = INT64_MAX;
    bool has_low = bound(limits->has_min, &limits->min, &low);
    bool has_high = bound(limits->has_max, &limits->max, &high);
    if ((has_low && !cp_rail_subtract(range[0], low, &below))
        || (has_high && !cp_rail_subtract(high, range[1], &above))) {
        block(job, r, CP_RAIL_CODE_OVERFLOW);
        return;
    }
    if (!has_low && !has_high) {
        block(job, r, CP_RAIL_CODE_MISSING_BOUND);
        return;
    }
    bool minimum = (bool)(has_low && below <= above);
    const int64_t pair[2] = {minimum ? range[0] : range[1],
                             minimum ? low : high};
    cp_rail_compare(r, pair, minimum, dimension,
                    CP_RAIL_CODE_OUTSIDE_REQUIREMENT);
}

/* The mode of the currents of a case. Return false when the case does not say
 * if its current is continuous or a peak. */
static bool case_mode(const CpOperatingCase *c, int *mode)
{
    CpLoadMode stated = CP_LOAD_MODE_UNSPECIFIED;
    for (size_t i = 0U; i < c->condition_count; ++i) {
        if (c->conditions[i].kind == CP_CONDITION_LOAD_MODE) {
            stated = c->conditions[i].load_mode;
        }
    }
    *mode = stated == CP_LOAD_MODE_PEAK ? (int)CP_RAIL_PEAK
                                        : (int)CP_RAIL_CONTINUOUS;
    return (bool)((stated == CP_LOAD_MODE_PEAK
                   || stated == CP_LOAD_MODE_CONTINUOUS)
                  && cp_requirement_case_mode_count(c) == 1U
                  && !cp_requirement_case_is_load_ambiguous(c));
}

static const CpRailFigures *figures_of(const Job *job, int point)
{
    int position = cp_rail_position(job->eval, job->owner);
    return &job->eval->check->figures[position < 0 ? 0 : position][point];
}

/* The capacity of the source of the rail. */
static bool rail_capacity(const Job *job, CpRailResult *r, int point, int mode, // NOLINT(bugprone-easily-swappable-parameters)
                          int64_t *out)
{
    const CpRailFacts *f = job->eval->facts;
    CpRailValue value;
    int net = cp_circuit_find_net(&f->graph, f->model.items[job->owner].id);
    int source = cp_rail_source_of(job->eval, &r->trace, net);
    if (source < 0) {
        return false;
    }
    const CpRailDeclaration *d = cp_rail_read(job->eval, &r->trace, source);
    cp_rail_place_pin(f, cp_rail_first_pin(f, source, &d->pins, 0U),
                      &r->limiting);
    bool good = cp_rail_number(job->eval, &r->trace, source, (CpRailSlot)mode,
                               point, CP_RAIL_NEED_LOW, &value);
    *out = value.low;
    return good;
}

/* Conditions */

static bool is_current(const CpCondition *condition)
{
    CpDimension dimension = CP_DIM_NONE;
    return (bool)(condition->kind == CP_CONDITION_QUANTITY
                  && cp_unit_dimension(condition->max.unit, &dimension)
                  && dimension == CP_DIM_CURRENT);
}

/* Set the assumption for the conditions that no result compares. */
static unsigned other_conditions(const CpOperatingCase *c)
{
    for (size_t i = 0U; i < c->condition_count; ++i) {
        if (c->conditions[i].kind == CP_CONDITION_QUANTITY
            && !is_current(&c->conditions[i])) {
            return (unsigned)CP_RAIL_ASSUME_CONDITIONS;
        }
    }
    return 0U;
}

/* Voltage and current of a rail */

static void check_voltage(const Job *job, CpRailResult *r, int point)
{
    const CpRailFigure *voltage = &figures_of(job, point)->voltage;
    cp_rail_merge(&r->trace, &voltage->trace);
    const int64_t range[2] = {voltage->low, voltage->high};
    compare_range(job, r, range, CP_DIM_VOLTAGE);
}

/* A maximum applies to the load, and a minimum applies to the capacity. */
static void check_current(const Job *job, const CpOperatingCase *c)
{
    const CpLimit *limits = &job->requirement->limits;
    int point = (int)c->point;
    int mode = 0;
    bool known = case_mode(c, &mode);
    const char *const kinds[2] = {"requirement", "requirement_capacity"};
    const bool applies[2] = {limits->has_max, limits->has_min};
    for (size_t i = 0U; i < 2U; ++i) {
        CpRailResult *r = applies[i] ? begin(job, kinds[i], "", point) : NULL;
        int64_t pair[2] = {0, 0};
        if (r == NULL) {
            continue;
        }
        const CpRailDeclaration *rail =
            cp_rail_read(job->eval, &r->trace, job->owner);
        cp_rail_place_net(rail->id, &r->limiting);
        r->requirements = job->owner;
        r->trace.assumptions |= other_conditions(c);
        if (!known) {
            block(job, r, CP_RAIL_CODE_AMBIGUOUS_LOAD);
            continue;
        }
        if (i == 0U) {
            const CpRailFigure *demand = &figures_of(job, point)->demand[mode];
            cp_rail_merge(&r->trace, &demand->trace);
            pair[0] = demand->high;
            r->counterpart = demand->place;
        } else {
            (void)rail_capacity(job, r, point, mode, &pair[0]);
        }
        if (!bound(true, i == 0U ? &limits->max : &limits->min, &pair[1])) {
            block(job, r, CP_RAIL_CODE_OVERFLOW);
            continue;
        }
        cp_rail_compare(r, pair, (bool)(i == 1U), CP_DIM_CURRENT,
                        i == 0U ? CP_RAIL_CODE_OUTSIDE_REQUIREMENT
                                : CP_RAIL_CODE_CAPACITY_BELOW_REQUIREMENT);
    }
}

/* Load conditions */

/* The source must supply the load for which the requirement applies. A larger
 * stated load of the rail contradicts the requirement. */
static void check_load(const Job *job, const CpOperatingCase *c,
                       const CpCondition *condition)
{
    int point = (int)c->point;
    CpRailResult *r = begin(job, "requirement_load", condition->name, point);
    if (r == NULL) {
        return;
    }
    const CpRailDeclaration *rail =
        cp_rail_read(job->eval, &r->trace, job->owner);
    r->requirements = job->owner;
    r->trace.assumptions |= other_conditions(c);
    cp_rail_place_net(rail->id, &r->limiting);
    int mode = 0;
    if (!case_mode(c, &mode)) {
        block(job, r, CP_RAIL_CODE_AMBIGUOUS_LOAD);
        return;
    }
    const CpRailFigure *demand = &figures_of(job, point)->demand[mode];
    int64_t load = 0;
    int64_t capacity = 0;
    cp_rail_merge(&r->trace, &demand->trace);
    r->counterpart = demand->place;
    if (!bound(true, &condition->max, &load)) {
        block(job, r, CP_RAIL_CODE_OVERFLOW);
        return;
    }
    if (demand->trace.blocker_count == 0U && demand->high > load) {
        block(job, r, CP_RAIL_CODE_LOAD_ABOVE_REQUIREMENT);
        return;
    }
    (void)rail_capacity(job, r, point, mode, &capacity);
    const int64_t pair[2] = {capacity, load};
    cp_rail_compare(r, pair, true, CP_DIM_CURRENT,
                    CP_RAIL_CODE_CAPACITY_BELOW_REQUIREMENT);
}

/* Cases */

static void check_single(const Job *job, const CpOperatingCase *c)
{
    const CpRailDeclaration *owner =
        &job->eval->facts->model.items[job->owner];
    CpMeasurement measurement = job->requirement->measurement;
    int point = (int)c->point;
    CpRailResult *r = begin(job, "requirement", "", point);
    if (r == NULL) {
        return;
    }
    (void)cp_rail_read(job->eval, &r->trace, job->owner);
    r->requirements = job->owner;
    r->trace.assumptions |= other_conditions(c);
    cp_rail_place_net(owner->kind == CP_RAIL_DECL_SEQUENCE ? owner->other
                                                           : owner->id,
                      &r->limiting);
    if (!cp_rail_case_used(job->eval, point)) {
        block(job, r, CP_RAIL_CODE_CASE_NOT_STATED);
    } else if (owner->kind == CP_RAIL_DECL_RAIL
               && (measurement == CP_MEASUREMENT_VOLTAGE
                   || measurement == CP_MEASUREMENT_STEADY_STATE_VOLTAGE)) {
        check_voltage(job, r, point);
    } else if (owner->kind == CP_RAIL_DECL_SEQUENCE
               && measurement == CP_MEASUREMENT_TIME) {
        int64_t range[2] = {0, 0};
        (void)cp_rail_separation(job->eval, &r->trace, job->owner, point,
                                 range);
        compare_range(job, r, range, CP_DIM_TIME);
    } else {
        block(job, r, CP_RAIL_CODE_MEASUREMENT);
    }
}

static void check_case(const Job *job, const CpOperatingCase *c)
{
    const CpRailDeclaration *owner =
        &job->eval->facts->model.items[job->owner];
    bool rail = (bool)(owner->kind == CP_RAIL_DECL_RAIL);
    bool used = cp_rail_case_used(job->eval, (int)c->point);
    if (rail && used
        && job->requirement->measurement == CP_MEASUREMENT_CURRENT) {
        check_current(job, c);
    } else {
        check_single(job, c);
    }
    for (size_t i = 0U; rail && used && i < c->condition_count; ++i) {
        if (is_current(&c->conditions[i])) {
            check_load(job, c, &c->conditions[i]);
        }
    }
}

/* A requirement without a declaration. */
static void check_unused(const Job *job)
{
    const CpRailFacts *f = job->eval->facts;
    CpMeasurement measurement = job->requirement->measurement;
    CpRailResult *r = begin(job, "requirement", "", CP_RAIL_NONE);
    if (r == NULL) {
        return;
    }
    if (f->requirement_exclusion[job->index] >= 0) {
        (void)cp_rail_read(job->eval, &r->trace,
                           f->requirement_exclusion[job->index]);
        cp_rail_not_applicable(r, CP_RAIL_CODE_OUT_OF_SCOPE);
    } else if (measurement == CP_MEASUREMENT_VOLTAGE
               || measurement == CP_MEASUREMENT_STEADY_STATE_VOLTAGE
               || measurement == CP_MEASUREMENT_CURRENT
               || measurement == CP_MEASUREMENT_TIME) {
        block(job, r, CP_RAIL_CODE_NO_RAIL_FOR_REQUIREMENT);
    } else {
        block(job, r, CP_RAIL_CODE_MEASUREMENT);
    }
}

void cp_rail_check_requirements(const CpRailEval *e)
{
    const CpRequirementSet *set = &e->facts->requirements.requirements;
    for (size_t i = 0U; i < set->requirement_count; ++i) {
        const Job job = {e, i, &set->requirements[i],
                         e->facts->requirement_owner[i]};
        if (job.owner < 0) {
            check_unused(&job);
            continue;
        }
        for (size_t k = 0U; k < job.requirement->case_count; ++k) {
            check_case(&job, &job.requirement->cases[k]);
        }
    }
}
