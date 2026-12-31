#include "stress_eval.h"
#include "text.h"

/* The ambient temperatures of the model must include those of each requirement.
 * A model with a smaller range would give results for easier conditions. */

static const CpCondition *ambient_condition(const CpOperatingCase *c)
{
    for (size_t i = 0U; i < c->condition_count; ++i) {
        if (c->conditions[i].kind == CP_CONDITION_QUANTITY
            && cp_text_is(c->conditions[i].name, "ambient")) {
            return &c->conditions[i];
        }
    }
    return NULL;
}

static void check_case(const CpStressEval *e, const CpRequirement *requirement,
                       const CpOperatingCase *c)
{
    const CpCondition *condition = ambient_condition(c);
    if (condition == NULL || !cp_stress_case_used(e, (int)c->point)) {
        return;
    }
    const CpStressKey key = {"ambient", requirement->id, "", "", (int)c->point};
    CpStressRange stated = {0, 0};
    CpStressRange wanted = {0, 0};
    int64_t low = 0;
    int64_t high = 0;
    CpDimension dimension = CP_DIM_NONE;
    CpStressResult *r = cp_stress_begin(e, &key);
    if (r == NULL) {
        return;
    }
    if (condition->omitted != 0U
        || !cp_unit_dimension(condition->min.unit, &dimension)
        || dimension != CP_DIM_TEMPERATURE
        || !cp_quantity_canonical(&condition->min, &wanted.low)
        || !cp_quantity_canonical(&condition->max, &wanted.high)) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_MISSING_BOUND,
                        requirement->id);
    }
    if (!cp_stress_ambient(e, &r->trace, (int)c->point, &stated)
        || !cp_rail_subtract(wanted.low, stated.low, &low)
        || !cp_rail_subtract(stated.high, wanted.high, &high)) {
        cp_stress_finish(r, CP_STRESS_CODE_AMBIENT);
        return;
    }
    bool lower = (bool)(low < high);
    const int64_t pair[2] = {lower ? stated.low : stated.high,
                             lower ? wanted.low : wanted.high};
    cp_stress_compare(r, pair, (bool)!lower, CP_DIM_TEMPERATURE,
                      CP_STRESS_CODE_AMBIENT);
}

static bool case_stated(const CpRequirement *requirement, int point)
{
    for (size_t i = 0U; i < requirement->case_count; ++i) {
        if ((int)requirement->cases[i].point == point
            && ambient_condition(&requirement->cases[i]) != NULL) {
            return true;
        }
    }
    return false;
}

/* An operating case without an ambient requirement. */
static void check_stated(const CpStressEval *e, int point)
{
    const CpRequirementSet *set = &e->rails.facts->requirements.requirements;
    const CpStressKey key = {"ambient", "requirements", "", "", point};
    for (size_t i = 0U; i < set->requirement_count; ++i) {
        if (case_stated(&set->requirements[i], point)) {
            return;
        }
    }
    CpStressResult *r = cp_stress_case_used(e, point)
        ? cp_stress_begin(e, &key) : NULL;
    if (r != NULL) {
        cp_stress_block(&r->trace, CP_STRESS_CODE_NO_REQUIREMENT, r->id);
        cp_stress_finish(r, CP_STRESS_CODE_NONE);
    }
}

void cp_stress_check_ambient(const CpStressEval *e)
{
    const CpRequirementSet *set = &e->rails.facts->requirements.requirements;
    for (size_t i = 0U; i < set->requirement_count; ++i) {
        const CpRequirement *requirement = &set->requirements[i];
        for (size_t k = 0U; k < requirement->case_count; ++k) {
            check_case(e, requirement, &requirement->cases[k]);
        }
    }
    for (int point = 0; point < CP_OPERATING_COUNT; ++point) {
        check_stated(e, point);
    }
}
