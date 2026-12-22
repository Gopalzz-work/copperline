#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/requirements.h"
#include "../src/requirements_internal.h"

typedef struct {
    int failures;
} TestState;

static void copy_text(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    size_t i = 0U;
    while (i + 1U < cap && src != NULL && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static CpQuantity q_value(int64_t whole, int64_t micro, CpUnit unit)
{
    CpQuantity quantity;
    quantity.value_micro = whole * INT64_C(1000000) + micro;
    quantity.unit = unit;
    return quantity;
}

static void check_cond(TestState *state, int condition, const char *label)
{
    if (condition == 0) {
        state->failures++;
        if (fputs("FAIL ", stderr) == EOF || fputs(label, stderr) == EOF
            || fputc('\n', stderr) == EOF) {
            state->failures++;
        }
    }
}

static void check_bool(TestState *state, bool condition, const char *label)
{
    check_cond(state, condition ? 1 : 0, label);
}

static void add_quantity(TestState *state, CpOperatingCase *operating_case,
                         const char *name, CpQuantity min, // NOLINT(bugprone-easily-swappable-parameters)
                         CpQuantity max)
{
    if (operating_case == NULL
        || operating_case->condition_count >= CP_REQ_MAX_CONDITIONS) {
        state->failures++;
        return;
    }
    CpCondition *condition =
        &operating_case->conditions[operating_case->condition_count];
    copy_text(condition->name, sizeof condition->name, name);
    condition->kind = CP_CONDITION_QUANTITY;
    condition->min = min;
    condition->max = max;
    operating_case->condition_count++;
}

static void add_load_mode_as(TestState *state,
                             CpOperatingCase *operating_case,
                             const char *name, CpLoadMode mode)
{
    if (operating_case == NULL
        || operating_case->condition_count >= CP_REQ_MAX_CONDITIONS) {
        state->failures++;
        return;
    }
    CpCondition *condition =
        &operating_case->conditions[operating_case->condition_count];
    copy_text(condition->name, sizeof condition->name, name);
    condition->kind = CP_CONDITION_LOAD_MODE;
    condition->load_mode = mode;
    operating_case->condition_count++;
}

static void add_load_mode(TestState *state, CpOperatingCase *operating_case,
                          CpLoadMode mode)
{
    add_load_mode_as(state, operating_case, "load_mode", mode);
}

static void add_verification(TestState *state, CpRequirement *requirement,
                             const char *name,
                             CpVerificationKind kind, // NOLINT(bugprone-easily-swappable-parameters)
                             unsigned stages)
{
    if (requirement == NULL
        || requirement->verification_count >= CP_REQ_MAX_VERIFICATIONS) {
        state->failures++;
        return;
    }
    CpVerificationMethod *method =
        &requirement->verifications[requirement->verification_count];
    copy_text(method->name, sizeof method->name, name);
    method->kind = kind;
    method->stages = stages;
    requirement->verification_count++;
}

static void build_valid_power_requirement(TestState *state,
                                          CpRequirement *requirement)
{
    cp_requirement_init(requirement);
    copy_text(requirement->id, sizeof requirement->id, "PWR-01");
    requirement->source_count = 1U;
    copy_text(requirement->sources[0].reference,
              sizeof requirement->sources[0].reference, "brief#output");
    copy_text(requirement->sources[0].excerpt,
              sizeof requirement->sources[0].excerpt,
              "The supply shall produce 5 V at 2 A.");
    copy_text(requirement->subject, sizeof requirement->subject, "+5V");
    requirement->measurement = CP_MEASUREMENT_STEADY_STATE_VOLTAGE;
    requirement->limits.has_min = true;
    requirement->limits.min = q_value(4, 750000, CP_UNIT_V);
    requirement->limits.has_max = true;
    requirement->limits.max = q_value(5, 250000, CP_UNIT_V);
    requirement->case_count = 1U;
    requirement->cases[0].point = CP_OPERATING_NOMINAL;
    add_quantity(state, &requirement->cases[0], "input",
                 q_value(24, 0, CP_UNIT_V), q_value(24, 0, CP_UNIT_V));
    add_quantity(state, &requirement->cases[0], "load",
                 q_value(2, 0, CP_UNIT_A), q_value(2, 0, CP_UNIT_A));
    add_quantity(state, &requirement->cases[0], "ambient",
                 q_value(25, 0, CP_UNIT_DEGC), q_value(25, 0, CP_UNIT_DEGC));
    add_load_mode(state, &requirement->cases[0], CP_LOAD_MODE_CONTINUOUS);
    add_verification(state, requirement, "ngspice:dc-load",
                     CP_VERIFICATION_SIMULATION,
                     (unsigned)CP_STAGE_SCHEMATIC);
    add_verification(state, requirement, "bench:dc-load",
                     CP_VERIFICATION_BENCH, (unsigned)CP_STAGE_PRODUCTION);
    requirement->has_mandatory = true;
    requirement->mandatory = true;
}

static bool report_has(const CpRequirementReport *report,
                       CpRequirementIssue issue, const char *requirement_id)
{
    for (size_t i = 0U; i < report->count && i < CP_REQ_MAX_DIAGNOSTICS; ++i) {
        if (report->items[i].issue != issue) {
            continue;
        }
        if (requirement_id != NULL
            && strcmp(report->items[i].requirement_id, requirement_id) != 0) {
            continue;
        }
        return true;
    }
    return false;
}

static void expect_validation_issue(TestState *state,
                                    const CpRequirement *requirement,
                                    CpRequirementIssue issue, const char *id,
                                    const char *label)
{
    CpRequirementReport report;
    bool valid = cp_requirement_validate_one(requirement, &report);
    check_cond(state, !valid && report_has(&report, issue, id) ? 1 : 0,
               label);
}

static void test_ac1_accepts_typed_requirement(TestState *state)
{
    CpRequirement requirement;
    CpRequirementSet set;
    CpRequirementReport report;
    build_valid_power_requirement(state, &requirement);
    cp_requirement_set_init(&set);
    cp_requirement_report_init(&report);
    check_bool(state, cp_requirement_validate_one(&requirement, &report),
               "AC1 valid requirement passes validation");
    check_cond(state, report.count == 0U && report.ok ? 1 : 0,
               "AC1 valid requirement has no diagnostics");
    check_bool(state, cp_requirement_set_add(&set, &requirement, &report),
               "AC1 valid requirement is accepted into set");
    check_cond(state, set.requirement_count == 1U ? 1 : 0,
               "AC1 set stores one requirement");
    check_cond(state, strcmp(set.requirements[0].id, "PWR-01") == 0
               && strcmp(set.requirements[0].sources[0].reference,
                         "brief#output") == 0
               && strcmp(set.requirements[0].subject, "+5V") == 0
               && set.requirements[0].measurement
                    == CP_MEASUREMENT_STEADY_STATE_VOLTAGE
               && set.requirements[0].limits.has_min
               && set.requirements[0].limits.has_max
               && set.requirements[0].case_count == 1U
               && set.requirements[0].cases[0].condition_count == 4U
               && set.requirements[0].verification_count == 2U
               && set.requirements[0].mandatory ? 1 : 0,
               "AC1 set preserves typed fields");
    check_cond(state, cp_requirement_requires_stage(&set.requirements[0],
                                                    CP_STAGE_SCHEMATIC)
               && cp_requirement_requires_stage(&set.requirements[0],
                                                CP_STAGE_PRODUCTION) ? 1 : 0,
               "AC1 approval stages are accepted");
    requirement.limits.has_min = false;
    requirement.limits.has_max = false;
    check_cond(state, !cp_requirement_validate_one(&requirement, &report) ? 1 : 0,
               "AC1 missing limit is rejected");
    check_bool(state, report_has(&report, CP_REQ_ISSUE_MISSING_LIMIT, "PWR-01"),
               "AC1 missing limit names requirement ID");
}

static void test_ac1_units_and_measurements(TestState *state)
{
    CpUnit unit = CP_UNIT_NONE;
    CpDimension dimension = CP_DIM_NONE;
    CpMeasurement measurement = CP_MEASUREMENT_NONE;
    check_cond(state, cp_unit_parse("mV", &unit)
               && unit == CP_UNIT_MV ? 1 : 0, "AC1 parses mV");
    check_cond(state, strcmp(cp_unit_name(CP_UNIT_V), "V") == 0 ? 1 : 0,
               "AC1 names V");
    check_cond(state, cp_unit_dimension(CP_UNIT_MV, &dimension)
               && dimension == CP_DIM_VOLTAGE ? 1 : 0,
               "AC1 maps mV to voltage");
    check_cond(state, cp_measurement_parse("steady_state_voltage", &measurement)
               && measurement == CP_MEASUREMENT_STEADY_STATE_VOLTAGE ? 1 : 0,
               "AC1 parses steady_state_voltage");
    check_cond(state, cp_measurement_dimension(measurement, &dimension)
               && dimension == CP_DIM_VOLTAGE ? 1 : 0,
               "AC1 maps measurement to voltage");
    check_cond(state, !cp_unit_parse("furlong", &unit)
               && unit == CP_UNIT_NONE ? 1 : 0, "AC1 rejects unknown unit");
    check_cond(state, !cp_measurement_parse("furlong", &measurement)
               && measurement == CP_MEASUREMENT_NONE ? 1 : 0,
               "AC1 rejects unknown measurement");
}

static void test_ac2_units_and_ranges(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuantity left = q_value(4750, 0, CP_UNIT_MV);
    CpQuantity right = q_value(4, 750000, CP_UNIT_V);
    CpQuantity high = q_value(5, 300000, CP_UNIT_V);
    CpQuantity low = q_value(4, 700000, CP_UNIT_V);
    CpQuantity negative = q_value(-2, -500000, CP_UNIT_MA);
    int order = 0;
    int64_t canonical = 0;
    char text[64];
    check_cond(state, cp_quantity_compare(&left, &right, &order)
               && order == 0 ? 1 : 0,
               "AC2 equal mV and V quantities compare equal");
    check_cond(state, cp_quantity_compare(&high, &right, &order)
               && order > 0 ? 1 : 0,
               "AC2 5.30 V is above 4.75 V");
    check_cond(state, cp_quantity_compare(&low, &right, &order)
               && order < 0 ? 1 : 0,
               "AC2 4.70 V is below 4.75 V");
    cp_requirement_init(&requirement);
    check_cond(state, !cp_quantity_canonical(&requirement.limits.min, &canonical)
               ? 1 : 0, "AC2 uninitialized quantity is rejected");
    build_valid_power_requirement(state, &requirement);
    check_cond(state, cp_quantity_canonical(&requirement.limits.min, &canonical)
               && cp_quantity_canonical(&requirement.limits.max, &canonical)
               ? 1 : 0, "AC2 canonical voltage limits are valid");
    check_cond(state, cp_quantity_format(&requirement.limits.min, text,
                                         sizeof text)
               && strcmp(text, "4.75 V") == 0 ? 1 : 0,
               "AC2 formats 4.75 V");
    check_cond(state, cp_quantity_format(&left, text, sizeof text)
               && strcmp(text, "4750 mV") == 0 ? 1 : 0,
               "AC2 formats 4750 mV");
    check_cond(state, cp_quantity_format(&negative, text, sizeof text)
               && strcmp(text, "-2.5 mA") == 0 ? 1 : 0,
               "AC2 formats -2.5 mA");
    left.value_micro = INT64_MAX;
    check_cond(state, !cp_quantity_canonical(&left, &canonical) ? 1 : 0,
               "AC2 canonical overflow is rejected");
    requirement.limits.min = q_value(4750, 0, CP_UNIT_MV);
    requirement.limits.max = q_value(5, 250000, CP_UNIT_V);
    check_cond(state, !cp_requirement_validate_one(&requirement, NULL) ? 1 : 0,
               "AC2 null report is rejected");
    check_bool(state, cp_requirement_validate_one(&requirement, &report),
               "AC2 cross-unit voltage range is valid");
}

static void test_ac2_quantity_compare_dimensions(TestState *state)
{
    CpQuantity volts = q_value(5, 0, CP_UNIT_V);
    CpQuantity amps = q_value(5, 0, CP_UNIT_A);
    CpQuantity ohms = q_value(5, 0, CP_UNIT_OHM);
    CpQuantity unknown = q_value(5, 0, CP_UNIT_NONE);
    CpQuantity overflow = q_value(5, 0, CP_UNIT_V);
    int order = 99;
    check_cond(state, !cp_quantity_compare(&volts, &amps, &order)
               && order == 99 ? 1 : 0,
               "AC2 rejects 5 V versus 5 A without reporting equality");
    order = -7;
    check_cond(state, !cp_quantity_compare(&amps, &volts, &order)
               && order == -7 ? 1 : 0,
               "AC2 rejects reversed incompatible dimensions without order");
    order = 99;
    check_cond(state, !cp_quantity_compare(&volts, &ohms, &order)
               && order == 99 ? 1 : 0,
               "AC2 rejects voltage versus resistance without order");
    check_cond(state, !cp_quantity_compare(&volts, &unknown, &order)
               && order == 99 ? 1 : 0,
               "AC2 rejects unknown comparison unit without order");
    overflow.value_micro = INT64_MAX;
    check_cond(state, !cp_quantity_compare(&overflow, &volts, &order)
               && order == 99 ? 1 : 0,
               "AC2 rejects overflow comparison without order");
    check_cond(state, !cp_quantity_compare(NULL, &volts, &order)
               && !cp_quantity_compare(&volts, NULL, &order)
               && !cp_quantity_compare(&volts, &amps, NULL) ? 1 : 0,
               "AC2 compare rejects null arguments");
}

static void test_ac2_quantity_compare_bounds(TestState *state)
{
    CpQuantity left = q_value(4750, 0, CP_UNIT_MV);
    CpQuantity right = q_value(4, 750000, CP_UNIT_V);
    CpQuantity high = q_value(5, 300000, CP_UNIT_V);
    CpQuantity low = q_value(4, 700000, CP_UNIT_V);
    CpQuantity neg_low = q_value(-2, -500000, CP_UNIT_MA);
    CpQuantity neg_high = q_value(-1, 0, CP_UNIT_MA);
    CpQuantity kv = q_value(1, 0, CP_UNIT_KV);
    CpQuantity uv = q_value(1, 0, CP_UNIT_UV);
    CpQuantity thousand_v = q_value(1000, 0, CP_UNIT_V);
    int order = 99;
    check_cond(state, cp_quantity_compare(&left, &right, &order)
               && order == 0 ? 1 : 0,
               "AC2 equal mV and V quantities compare equal");
    check_cond(state, cp_quantity_compare(&high, &right, &order)
               && order == 1 ? 1 : 0,
               "AC2 higher voltage reports positive order");
    check_cond(state, cp_quantity_compare(&low, &right, &order)
               && order == -1 ? 1 : 0,
               "AC2 lower voltage reports negative order");
    check_cond(state, cp_quantity_compare(&neg_low, &neg_high, &order)
               && order == -1 ? 1 : 0,
               "AC2 negative same-dimension values order correctly");
    check_cond(state, cp_quantity_compare(&kv, &thousand_v, &order)
               && order == 0 ? 1 : 0,
               "AC2 kV and V equivalent bounds compare equal");
    check_cond(state, cp_quantity_compare(&uv, &thousand_v, &order)
               && order == -1 ? 1 : 0,
               "AC2 uV is below V bound");
}

static void test_ac2_mixed_dimension_load_prompt(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    build_valid_power_requirement(state, &requirement);
    copy_text(requirement.sources[0].reference,
              sizeof requirement.sources[0].reference, "brief#load");
    copy_text(requirement.sources[0].excerpt,
              sizeof requirement.sources[0].excerpt,
              "The supply shall deliver 2 A.");
    requirement.cases[0].condition_count = 3U;
    requirement.cases[0].conditions[1].max.unit = CP_UNIT_V;
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report_has(&report, CP_REQ_ISSUE_INCOMPATIBLE_UNIT, "PWR-01")
               && cp_requirement_questions(&requirement, &questions)
               && questions.count == 1U
               && strcmp(questions.items[0].prompt,
                         "PWR-01 (brief#load): is the load continuous or peak?")
                    == 0 ? 1 : 0,
               "AC2 mixed-dimension range does not report equal load bounds");
}

static void test_ac2_rejects_bad_units_ranges_and_duplicates(TestState *state)
{
    CpRequirement requirement;
    CpRequirement other;
    CpRequirementSet set;
    CpRequirementReport report;
    build_valid_power_requirement(state, &requirement);
    requirement.limits.max = q_value(5300, 0, CP_UNIT_A);
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_INCOMPATIBLE_UNIT, "PWR-01",
                            "AC2 rejects current limit for voltage measurement");
    build_valid_power_requirement(state, &requirement);
    requirement.limits.max.unit = CP_UNIT_NONE;
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_MISSING_UNIT,
                            "PWR-01", "AC2 rejects unset limit unit");
    build_valid_power_requirement(state, &requirement);
    requirement.limits.max.unit = CP_UNIT_COUNT;
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_UNKNOWN_UNIT,
                            "PWR-01", "AC2 rejects unknown limit unit");
    build_valid_power_requirement(state, &requirement);
    requirement.limits.min = q_value(5, 250000, CP_UNIT_V);
    requirement.limits.max = q_value(4, 750000, CP_UNIT_V);
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_CONTRADICTORY_RANGE, "PWR-01",
                            "AC2 rejects contradictory limit range");
    build_valid_power_requirement(state, &requirement);
    requirement.cases[0].conditions[0].max.unit = CP_UNIT_A;
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_INCOMPATIBLE_UNIT, "PWR-01",
                            "AC2 rejects mixed condition range units");
    build_valid_power_requirement(state, &requirement);
    requirement.cases[0].conditions[0].min = q_value(26, 0, CP_UNIT_V);
    requirement.cases[0].conditions[0].max = q_value(22, 0, CP_UNIT_V);
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_CONTRADICTORY_RANGE, "PWR-01",
                            "AC2 rejects contradictory condition range");
    build_valid_power_requirement(state, &requirement);
    add_quantity(state, &requirement.cases[0], "input",
                 q_value(24, 0, CP_UNIT_V), q_value(24, 0, CP_UNIT_V));
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_DUPLICATE_CONDITION, "PWR-01",
                            "AC2 rejects duplicate condition name");
    build_valid_power_requirement(state, &requirement);
    other = requirement;
    copy_text(other.subject, sizeof other.subject, "+5V backup");
    cp_requirement_set_init(&set);
    check_bool(state, cp_requirement_set_add(&set, &requirement, &report),
               "AC2 first requirement is accepted");
    check_cond(state, !cp_requirement_set_add(&set, &other, &report)
               && report_has(&report, CP_REQ_ISSUE_DUPLICATE_ID, "PWR-01")
               && set.requirement_count == 1U ? 1 : 0,
               "AC2 duplicate requirement ID is rejected");
    set.requirements[1] = other;
    set.requirement_count = 2U;
    check_cond(state, !cp_requirement_set_validate(&set, &report)
               && report_has(&report, CP_REQ_ISSUE_DUPLICATE_ID, "PWR-01")
               ? 1 : 0, "AC2 set validation rejects duplicate IDs");
}

static void test_ac2_missing_fields_part1(TestState *state)
{
    CpRequirement requirement;
    build_valid_power_requirement(state, &requirement);
    requirement.source_count = 0U;
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_MISSING_SOURCE,
                            "PWR-01", "AC2 missing source is reported");
    build_valid_power_requirement(state, &requirement);
    requirement.sources[0].reference[0] = '\0';
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_MISSING_SOURCE_REFERENCE,
                            "PWR-01", "AC2 empty source reference is missing");
    build_valid_power_requirement(state, &requirement);
    requirement.sources[0].reference[0] = ' ';
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_INVALID_SOURCE,
                            "PWR-01", "AC2 source reference is a token");
    build_valid_power_requirement(state, &requirement);
    requirement.subject[0] = '\0';
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_MISSING_SUBJECT,
                            "PWR-01", "AC2 missing subject is reported");
    build_valid_power_requirement(state, &requirement);
    requirement.measurement = CP_MEASUREMENT_NONE;
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_MISSING_MEASUREMENT, "PWR-01",
                            "AC2 missing measurement is reported");
    build_valid_power_requirement(state, &requirement);
    requirement.case_count = 0U;
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_MISSING_CASE,
                            "PWR-01", "AC2 missing operating case is reported");
    build_valid_power_requirement(state, &requirement);
    requirement.cases[1] = requirement.cases[0];
    requirement.case_count = 2U;
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_DUPLICATE_CASE,
                            "PWR-01",
                            "AC2 duplicate operating point is rejected");
}

static void test_ac2_missing_fields_part2(TestState *state)
{
    CpRequirement requirement;
    build_valid_power_requirement(state, &requirement);
    requirement.cases[0].condition_count = 0U;
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_MISSING_CONDITION,
                            "PWR-01", "AC2 missing condition is reported");
    build_valid_power_requirement(state, &requirement);
    requirement.verification_count = 0U;
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_MISSING_VERIFICATION, "PWR-01",
                            "AC2 missing verification is reported");
    build_valid_power_requirement(state, &requirement);
    requirement.verifications[1] = requirement.verifications[0];
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_DUPLICATE_VERIFICATION, "PWR-01",
                            "AC2 duplicate verification is rejected");
    build_valid_power_requirement(state, &requirement);
    requirement.verifications[0].stages = 0U;
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_MISSING_APPROVAL_STAGE, "PWR-01",
                            "AC2 missing approval stage is reported");
    build_valid_power_requirement(state, &requirement);
    requirement.verifications[0].stages = 4U;
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_INVALID_APPROVAL_STAGE, "PWR-01",
                            "AC2 invalid approval stage is rejected");
    build_valid_power_requirement(state, &requirement);
    requirement.id[0] = '\0';
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_MISSING_ID, NULL,
                            "AC2 missing ID is reported");
    build_valid_power_requirement(state, &requirement);
    for (size_t i = 0U; i < sizeof requirement.id; ++i) {
        requirement.id[i] = 'A';
    }
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_INVALID_ID, NULL,
                            "AC2 unterminated ID is invalid");
}

static CpMeasuredPoint measured(CpOperatingPoint point, CpQuantity value)
{
    CpMeasuredPoint item;
    item.point = point;
    item.measured = value;
    return item;
}

static void test_ac2_evaluation_states(TestState *state)
{
    CpRequirement requirement;
    CpRequirementResult result;
    CpMeasuredPoint point;
    build_valid_power_requirement(state, &requirement);
    check_bool(state, cp_requirement_evaluate(&requirement, NULL, 0U, &result),
               "AC2 evaluation without evidence is accepted");
    check_cond(state, result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && result.case_count == 1U
               && result.cases[0].state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && !result.cases[0].has_measured ? 1 : 0,
               "AC2 missing evidence is NOT CHECKED, not FAIL");
    point = measured(CP_OPERATING_NOMINAL, q_value(5, 300000, CP_UNIT_V));
    check_bool(state, cp_requirement_evaluate(&requirement, &point, 1U, &result),
               "AC2 high measurement is evaluated");
    check_cond(state, result.state == CP_EVIDENCE_FAIL
               && result.reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && result.cases[0].state == CP_EVIDENCE_FAIL
               && result.cases[0].has_measured ? 1 : 0,
               "AC2 measured high value is FAIL ABOVE_MAX");
    point = measured(CP_OPERATING_NOMINAL, q_value(4, 700000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_FAIL
               && result.reason == CP_EVIDENCE_REASON_BELOW_MIN ? 1 : 0,
               "AC2 measured low value is FAIL BELOW_MIN");
    point = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_PASS
               && result.reason == CP_EVIDENCE_REASON_NONE ? 1 : 0,
               "AC2 measured value in range is PASS");
    point = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_A));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_INCOMPATIBLE_UNIT ? 1 : 0,
               "AC2 measurement with wrong unit is NOT CHECKED");
    point = measured(CP_OPERATING_NOMINAL, q_value(0, 0, CP_UNIT_NONE));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_MISSING_UNIT ? 1 : 0,
               "AC2 measurement without unit is NOT CHECKED");
}

static void test_ac2_invalid_requirement_evaluation(TestState *state)
{
    CpRequirement requirement;
    CpRequirementResult result;
    CpMeasuredPoint point = measured(CP_OPERATING_NOMINAL,
                                     q_value(5, 0, CP_UNIT_V));
    build_valid_power_requirement(state, &requirement);
    requirement.limits.has_min = false;
    requirement.limits.has_max = false;
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 0U, &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_MISSING_LIMIT ? 1 : 0,
               "AC2 missing limit is NOT CHECKED MISSING_LIMIT");
    check_cond(state, !cp_requirement_evaluate(&requirement, &point, 0U, NULL)
               && !cp_requirement_evaluate(NULL, &point, 0U, &result) ? 1 : 0,
               "AC2 invalid evaluation arguments are rejected");
    check_cond(state, strcmp(cp_evidence_state_name(CP_EVIDENCE_NOT_CHECKED),
                             "not_checked") == 0
               && strcmp(cp_evidence_reason_name(CP_EVIDENCE_REASON_ABOVE_MAX),
                         "above_max") == 0 ? 1 : 0,
               "AC2 evidence names are stable");
}

static void build_three_point_requirement(TestState *state,
                                          CpRequirement *requirement)
{
    build_valid_power_requirement(state, requirement);
    requirement->case_count = 3U;
    CpOperatingCase *worst = &requirement->cases[1];
    worst->point = CP_OPERATING_WORST_CASE;
    add_quantity(state, worst, "input", q_value(22, 0, CP_UNIT_V),
                 q_value(26, 0, CP_UNIT_V));
    add_quantity(state, worst, "load", q_value(2, 500000, CP_UNIT_A),
                 q_value(2, 500000, CP_UNIT_A));
    add_quantity(state, worst, "ambient", q_value(85, 0, CP_UNIT_DEGC),
                 q_value(85, 0, CP_UNIT_DEGC));
    add_load_mode(state, worst, CP_LOAD_MODE_CONTINUOUS);
    CpOperatingCase *transient = &requirement->cases[2];
    transient->point = CP_OPERATING_TRANSIENT;
    add_quantity(state, transient, "input", q_value(24, 0, CP_UNIT_V),
                 q_value(24, 0, CP_UNIT_V));
    add_quantity(state, transient, "load", q_value(3, 0, CP_UNIT_A),
                 q_value(3, 0, CP_UNIT_A));
    add_quantity(state, transient, "ambient", q_value(25, 0, CP_UNIT_DEGC),
                 q_value(25, 0, CP_UNIT_DEGC));
    add_load_mode(state, transient, CP_LOAD_MODE_PEAK);
}

static void test_ac3_nominal_does_not_satisfy_others(TestState *state)
{
    CpRequirement requirement;
    CpRequirementResult result;
    CpRequirementReport report;
    CpMeasuredPoint points[2];
    build_three_point_requirement(state, &requirement);
    check_bool(state, cp_requirement_validate_one(&requirement, &report),
               "AC3 three operating points are valid");
    points[0] = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    check_bool(state, cp_requirement_evaluate(&requirement, points, 1U, &result),
               "AC3 nominal-only evidence is evaluated");
    check_cond(state, result.case_count == 3U
               && result.cases[0].point == CP_OPERATING_NOMINAL
               && result.cases[0].state == CP_EVIDENCE_PASS
               && result.cases[1].point == CP_OPERATING_WORST_CASE
               && result.cases[1].state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[2].point == CP_OPERATING_TRANSIENT
               && result.cases[2].state == CP_EVIDENCE_NOT_CHECKED
               && result.state == CP_EVIDENCE_NOT_CHECKED ? 1 : 0,
               "AC3 nominal pass does not satisfy worst-case or transient");
    points[1] = measured(CP_OPERATING_WORST_CASE, q_value(5, 400000, CP_UNIT_V));
    check_bool(state, cp_requirement_evaluate(&requirement, points, 2U, &result),
               "AC3 nominal and worst-case evidence are evaluated");
    check_cond(state, result.cases[0].state == CP_EVIDENCE_PASS
               && result.cases[1].state == CP_EVIDENCE_FAIL
               && result.cases[1].reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && result.cases[2].state == CP_EVIDENCE_NOT_CHECKED
               && result.state == CP_EVIDENCE_FAIL ? 1 : 0,
               "AC3 worst-case failure is not hidden by nominal pass");
}

static void test_ac3_order_and_edge_cases(TestState *state)
{
    CpRequirement requirement;
    CpRequirementResult result;
    CpMeasuredPoint points[3];
    CpMeasuredPoint reversed[3];
    CpMeasuredPoint duplicate[2];
    build_three_point_requirement(state, &requirement);
    points[0] = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    points[1] = measured(CP_OPERATING_WORST_CASE, q_value(5, 100000, CP_UNIT_V));
    points[2] = measured(CP_OPERATING_TRANSIENT, q_value(4, 900000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, points, 3U, &result)
               && result.state == CP_EVIDENCE_PASS
               && result.cases[0].state == CP_EVIDENCE_PASS
               && result.cases[1].state == CP_EVIDENCE_PASS
               && result.cases[2].state == CP_EVIDENCE_PASS ? 1 : 0,
               "AC3 all three passing points give aggregate PASS");
    reversed[0] = points[2];
    reversed[1] = points[0];
    reversed[2] = points[1];
    check_cond(state, cp_requirement_evaluate(&requirement, reversed, 3U,
                                              &result)
               && result.state == CP_EVIDENCE_PASS
               && result.cases[0].point == CP_OPERATING_NOMINAL
               && result.cases[1].point == CP_OPERATING_WORST_CASE
               && result.cases[2].point == CP_OPERATING_TRANSIENT ? 1 : 0,
               "AC3 evidence order does not mix operating points");
    points[0] = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    points[1] = measured(CP_OPERATING_TRANSIENT, q_value(5, 100000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, points, 2U, &result)
               && result.cases[1].state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[2].state == CP_EVIDENCE_PASS
               && result.state == CP_EVIDENCE_NOT_CHECKED ? 1 : 0,
               "AC3 transient pass does not satisfy worst case");
    duplicate[0] = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    duplicate[1] = measured(CP_OPERATING_NOMINAL,
                            q_value(5, 100000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, duplicate, 2U,
                                              &result)
               && result.cases[0].state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[0].reason
                    == CP_EVIDENCE_REASON_DUPLICATE_MEASUREMENT
               && result.state == CP_EVIDENCE_NOT_CHECKED ? 1 : 0,
               "AC3 duplicate operating point evidence is NOT CHECKED");
}

static void build_ambiguous_load_requirement(TestState *state,
                                             CpRequirement *requirement)
{
    build_valid_power_requirement(state, requirement);
    requirement->source_count = 2U;
    copy_text(requirement->sources[0].reference,
              sizeof requirement->sources[0].reference, "brief#output");
    copy_text(requirement->sources[0].excerpt,
              sizeof requirement->sources[0].excerpt,
              "The 24 V input supply shall produce 5 V for the panel controller.");
    copy_text(requirement->sources[1].reference,
              sizeof requirement->sources[1].reference, "brief#load");
    copy_text(requirement->sources[1].excerpt,
              sizeof requirement->sources[1].excerpt,
              "The supply shall deliver 2 A.");
    requirement->cases[0].condition_count = 3U;
}

static void check_question_fields(TestState *state,
                                  const CpRequirement *requirement,
                                  const CpQuestionList *list)
{
    check_cond(state, list->count == 1U && !list->truncated ? 1 : 0,
               "AC4 reports one load-mode question");
    if (list->count != 1U) {
        return;
    }
    const CpQuestion *question = &list->items[0];
    check_cond(state, question->kind == CP_QUESTION_AMBIGUOUS_LOAD_MODE
               && strcmp(question->requirement_id, "PWR-01") == 0
               && strcmp(question->source_reference, "brief#load") == 0
               && strcmp(question->source_excerpt,
                         "The supply shall deliver 2 A.") == 0
               && strcmp(question->subject, "+5V") == 0
               && question->point == CP_OPERATING_NOMINAL
               && strcmp(question->condition_name, "load") == 0
               && question->min.value_micro
                    == q_value(2, 0, CP_UNIT_A).value_micro
               && question->min.unit == CP_UNIT_A
               && question->max.value_micro
                    == q_value(2, 0, CP_UNIT_A).value_micro
               && question->max.unit == CP_UNIT_A ? 1 : 0,
               "AC4 question cites requirement and brief clause");
    check_cond(state, strcmp(question->prompt,
                             "PWR-01 (brief#load): is the 2 A load continuous or peak?")
                    == 0 ? 1 : 0,
               "AC4 question prompt matches the documented fixture prompt");
    check_cond(state, requirement->source_count == 2U
               && strcmp(requirement->sources[0].reference,
                         "brief#output") == 0
               && strcmp(requirement->sources[0].excerpt,
                         "The 24 V input supply shall produce 5 V for the panel controller.")
                    == 0
               && strcmp(requirement->sources[1].reference,
                         "brief#load") == 0
               && strcmp(requirement->sources[1].excerpt,
                         "The supply shall deliver 2 A.") == 0 ? 1 : 0,
               "AC4 question keeps original brief sources and order");
}

static void test_ac4_question_and_unresolved_state(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    CpRequirementResult result;
    CpMeasuredPoint point;
    build_ambiguous_load_requirement(state, &requirement);
    check_bool(state,
               cp_requirement_case_is_load_ambiguous(&requirement.cases[0]),
               "AC4 detects ambiguous load mode");
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE,
                             "PWR-01") ? 1 : 0,
               "AC4 validation reports ambiguous load mode by ID");
    point = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               ? 1 : 0, "AC4 unresolved load mode is NOT CHECKED");
    check_bool(state, cp_requirement_questions(&requirement, &questions),
               "AC4 question query succeeds");
    check_question_fields(state, &requirement, &questions);
}

static void test_ac4_resolution_rejections(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpResolutionTrace trace;
    build_ambiguous_load_requirement(state, &requirement);
    check_cond(state, !cp_requirement_resolve_load_mode(&requirement,
                                                        CP_OPERATING_NOMINAL,
                                                        CP_LOAD_MODE_CONTINUOUS,
                                                        "engineer:review-1",
                                                        NULL, &trace)
               && cp_requirement_case_is_load_ambiguous(&requirement.cases[0])
               ? 1 : 0,
               "AC4 resolution rejects a missing report");
    check_cond(state, !cp_requirement_resolve_load_mode(&requirement,
                                                        CP_OPERATING_NOMINAL,
                                                        CP_LOAD_MODE_UNSPECIFIED,
                                                        "engineer:review-1",
                                                        &report, &trace)
               && report_has(&report, CP_REQ_ISSUE_INVALID_LOAD_MODE, "PWR-01")
               && cp_requirement_case_is_load_ambiguous(&requirement.cases[0])
               ? 1 : 0,
               "AC4 resolution rejects unspecified mode without change");
    check_cond(state, !cp_requirement_resolve_load_mode(&requirement,
                                                        CP_OPERATING_NOMINAL,
                                                        CP_LOAD_MODE_CONTINUOUS,
                                                        "", &report, &trace)
               && report_has(&report,
                             CP_REQ_ISSUE_MISSING_RESOLUTION_SOURCE, "PWR-01")
               && cp_requirement_case_is_load_ambiguous(&requirement.cases[0])
               ? 1 : 0,
               "AC4 resolution requires a resolution source");
    check_cond(state, !cp_requirement_resolve_load_mode(&requirement,
                                                        CP_OPERATING_TRANSIENT,
                                                        CP_LOAD_MODE_CONTINUOUS,
                                                        "engineer:review-1",
                                                        &report, &trace)
               && report_has(&report, CP_REQ_ISSUE_UNKNOWN_CASE, "PWR-01")
               && cp_requirement_case_is_load_ambiguous(&requirement.cases[0])
               ? 1 : 0,
               "AC4 resolution rejects an unknown operating point");
}

static void check_fixture_trace(TestState *state,
                                const CpResolutionTrace *trace,
                                const CpQuestionList *before)
{
    check_cond(state, strcmp(trace->requirement_id, "PWR-01") == 0
               && strcmp(trace->source_reference, "brief#load") == 0
               && strcmp(trace->source_excerpt,
                         "The supply shall deliver 2 A.") == 0
               && strcmp(trace->subject, "+5V") == 0
               && trace->point == CP_OPERATING_NOMINAL
               && strcmp(trace->condition_name, "load") == 0
               && trace->min.value_micro
                    == q_value(2, 0, CP_UNIT_A).value_micro
               && trace->max.value_micro
                    == q_value(2, 0, CP_UNIT_A).value_micro
               && trace->max.unit == CP_UNIT_A
               && trace->resolved_mode == CP_LOAD_MODE_CONTINUOUS
               && strcmp(trace->resolution_source, "engineer:review-1") == 0
               ? 1 : 0,
               "AC4 resolution trace matches the resolved fixture facts");
    check_cond(state, before->count == 1U
               && strcmp(trace->source_reference,
                         before->items[0].source_reference) == 0
               && strcmp(trace->source_excerpt,
                         before->items[0].source_excerpt) == 0
               && strcmp(trace->condition_name,
                         before->items[0].condition_name) == 0
               && trace->min.value_micro == before->items[0].min.value_micro
               && trace->max.value_micro == before->items[0].max.value_micro
               ? 1 : 0,
               "AC4 resolution trace matches the reported question clause");
}

static void test_ac4_resolution_and_trace(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    CpQuestionList before;
    CpRequirementResult result;
    CpResolutionTrace trace;
    CpMeasuredPoint point;
    build_ambiguous_load_requirement(state, &requirement);
    check_cond(state, cp_requirement_questions(&requirement, &before)
               && before.count == 1U ? 1 : 0,
               "AC4 unresolved fixture question is reported before resolution");
    check_bool(state, cp_requirement_resolve_load_mode(&requirement,
                                                       CP_OPERATING_NOMINAL,
                                                       CP_LOAD_MODE_CONTINUOUS,
                                                       "engineer:review-1",
                                                       &report, &trace),
               "AC4 continuous load resolution is accepted");
    check_fixture_trace(state, &trace, &before);
    check_cond(state, cp_requirement_validate_one(&requirement, &report)
               && requirement.cases[0].condition_count == 4U
               && requirement.cases[0].conditions[3].kind
                    == CP_CONDITION_LOAD_MODE
               && requirement.cases[0].conditions[3].load_mode
                    == CP_LOAD_MODE_CONTINUOUS
               && requirement.source_count == 2U
               && strcmp(requirement.sources[0].reference, "brief#output") == 0
               && strcmp(requirement.sources[0].excerpt,
                         "The 24 V input supply shall produce 5 V for the panel controller.")
                    == 0
               && strcmp(requirement.sources[1].reference, "brief#load") == 0
               && strcmp(requirement.sources[1].excerpt,
                         "The supply shall deliver 2 A.") == 0 ? 1 : 0,
               "AC4 resolution updates requirement and keeps brief sources");
    check_cond(state, cp_requirement_questions(&requirement, &questions)
               && questions.count == 0U ? 1 : 0,
               "AC4 resolved requirement has no open question");
    point = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_PASS ? 1 : 0,
               "AC4 resolved requirement evaluates measured value");
    check_cond(state, !cp_requirement_resolve_load_mode(&requirement,
                                                        CP_OPERATING_NOMINAL,
                                                        CP_LOAD_MODE_PEAK,
                                                        "engineer:review-2",
                                                        &report, &trace)
               && report_has(&report, CP_REQ_ISSUE_NOT_AMBIGUOUS, "PWR-01")
               && requirement.cases[0].condition_count == 4U ? 1 : 0,
               "AC4 second resolution is rejected without change");
}

static void test_ac4_question_source_order_independent(TestState *state)
{
    CpRequirement requirement;
    CpQuestionList questions;
    build_ambiguous_load_requirement(state, &requirement);
    check_bool(state, cp_requirement_questions(&requirement, &questions),
               "AC4 fixture-order question query succeeds");
    check_question_fields(state, &requirement, &questions);
    CpSourceClause temp = requirement.sources[0];
    requirement.sources[0] = requirement.sources[1];
    requirement.sources[1] = temp;
    check_cond(state, cp_requirement_questions(&requirement, &questions)
               && questions.count == 1U
               && strcmp(questions.items[0].source_reference, "brief#load") == 0
               && strcmp(questions.items[0].source_excerpt,
                         "The supply shall deliver 2 A.") == 0
               && strcmp(questions.items[0].prompt,
                         "PWR-01 (brief#load): is the 2 A load continuous or peak?")
                    == 0
               && strcmp(requirement.sources[0].reference, "brief#load") == 0
               && strcmp(requirement.sources[1].reference, "brief#output") == 0
               ? 1 : 0,
               "AC4 reordered sources keep the load clause and original order");
}

static void test_ac4_custom_load_mode_condition_name(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    CpResolutionTrace trace;
    build_valid_power_requirement(state, &requirement);
    requirement.cases[0].condition_count = 0U;
    add_quantity(state, &requirement.cases[0], "input",
                 q_value(24, 0, CP_UNIT_V), q_value(24, 0, CP_UNIT_V));
    add_quantity(state, &requirement.cases[0], "ambient",
                 q_value(25, 0, CP_UNIT_DEGC), q_value(25, 0, CP_UNIT_DEGC));
    add_load_mode_as(state, &requirement.cases[0], "demand_mode",
                     CP_LOAD_MODE_UNSPECIFIED);
    requirement.source_count = 2U;
    copy_text(requirement.sources[0].reference,
              sizeof requirement.sources[0].reference, "brief#output");
    copy_text(requirement.sources[0].excerpt,
              sizeof requirement.sources[0].excerpt,
              "The 24 V input supply shall produce 5 V for the panel controller.");
    copy_text(requirement.sources[1].reference,
              sizeof requirement.sources[1].reference, "brief#demand_mode");
    copy_text(requirement.sources[1].excerpt,
              sizeof requirement.sources[1].excerpt,
              "State whether the load is continuous or peak.");
    check_cond(state, cp_requirement_questions(&requirement, &questions)
               && questions.count == 1U
               && strcmp(questions.items[0].condition_name, "demand_mode") == 0
               && strcmp(questions.items[0].source_reference,
                         "brief#demand_mode") == 0
               && strcmp(questions.items[0].source_excerpt,
                         "State whether the load is continuous or peak.") == 0
               && strcmp(questions.items[0].prompt,
                         "PWR-01 (brief#demand_mode): is the load continuous or peak?")
                    == 0 ? 1 : 0,
               "AC4 custom load-mode condition name is preserved in question");
    check_cond(state, cp_requirement_resolve_load_mode(&requirement,
                                                       CP_OPERATING_NOMINAL,
                                                       CP_LOAD_MODE_PEAK,
                                                       "engineer:review-3",
                                                       &report, &trace)
               && requirement.cases[0].condition_count == 3U
               && requirement.cases[0].conditions[2].load_mode
                    == CP_LOAD_MODE_PEAK
               && strcmp(trace.condition_name, "demand_mode") == 0
               && strcmp(trace.source_reference, "brief#demand_mode") == 0
               && strcmp(trace.source_excerpt,
                         "State whether the load is continuous or peak.") == 0
               && trace.min.unit == CP_UNIT_NONE
               && trace.max.unit == CP_UNIT_NONE
               && trace.resolved_mode == CP_LOAD_MODE_PEAK
               && cp_requirement_validate_one(&requirement, &report) ? 1 : 0,
               "AC4 custom load-mode condition name is preserved in trace");
}

static void build_load_and_custom_mode(TestState *state,
                                       CpRequirement *requirement,
                                       const char *mode_name,
                                       CpLoadMode mode)
{
    build_valid_power_requirement(state, requirement);
    CpOperatingCase *operating_case = &requirement->cases[0];
    operating_case->condition_count = 0U;
    add_quantity(state, operating_case, "load", q_value(2, 0, CP_UNIT_A),
                 q_value(2, 0, CP_UNIT_A));
    add_load_mode_as(state, operating_case, mode_name, mode);
    requirement->source_count = 2U;
    copy_text(requirement->sources[0].reference,
              sizeof requirement->sources[0].reference, "brief#output");
    copy_text(requirement->sources[0].excerpt,
              sizeof requirement->sources[0].excerpt,
              "The 24 V input supply shall produce 5 V for the panel controller.");
    copy_text(requirement->sources[1].reference,
              sizeof requirement->sources[1].reference, "brief#load");
    copy_text(requirement->sources[1].excerpt,
              sizeof requirement->sources[1].excerpt,
              "The supply shall deliver 2 A.");
}

static void test_ac4_custom_mode_beside_load_current(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    CpResolutionTrace trace;
    build_load_and_custom_mode(state, &requirement, "mode_sel",
                               CP_LOAD_MODE_UNSPECIFIED);
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 1U
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE,
                             "PWR-01") ? 1 : 0,
               "AC4 custom mode beside load current is ambiguous");
    check_cond(state, cp_requirement_questions(&requirement, &questions)
               && questions.count == 1U
               && strcmp(questions.items[0].condition_name, "load") == 0
               && strcmp(questions.items[0].source_reference,
                         "brief#load") == 0
               && strcmp(questions.items[0].source_excerpt,
                         "The supply shall deliver 2 A.") == 0
               && strcmp(questions.items[0].prompt,
                         "PWR-01 (brief#load): is the 2 A load continuous or peak?")
                    == 0 ? 1 : 0,
               "AC4 load current name binds question beside custom mode");
    check_cond(state, cp_requirement_resolve_load_mode(&requirement,
                                                       CP_OPERATING_NOMINAL,
                                                       CP_LOAD_MODE_PEAK,
                                                       "engineer:review-5",
                                                       &report, &trace)
               && requirement.cases[0].condition_count == 2U
               && strcmp(requirement.cases[0].conditions[1].name,
                         "mode_sel") == 0
               && requirement.cases[0].conditions[1].load_mode
                    == CP_LOAD_MODE_PEAK
               && strcmp(trace.condition_name, "load") == 0
               && strcmp(trace.source_reference, "brief#load") == 0
               && trace.resolved_mode == CP_LOAD_MODE_PEAK
               && cp_requirement_validate_one(&requirement, &report) ? 1 : 0,
               "AC4 custom mode updates in place with load trace name");
    build_load_and_custom_mode(state, &requirement, "mode_sel",
                               CP_LOAD_MODE_CONTINUOUS);
    check_cond(state, cp_requirement_validate_one(&requirement, &report)
               && !cp_requirement_case_is_load_ambiguous(&requirement.cases[0])
               && cp_requirement_questions(&requirement, &questions)
               && questions.count == 0U ? 1 : 0,
               "AC4 resolved custom mode beside load current is valid");
}

static void build_hash_condition_requirement(TestState *state,
                                             CpRequirement *requirement,
                                             const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                                             const char *reference)
{
    build_valid_power_requirement(state, requirement);
    CpOperatingCase *operating_case = &requirement->cases[0];
    operating_case->condition_count = 0U;
    add_quantity(state, operating_case, "input", q_value(24, 0, CP_UNIT_V),
                 q_value(24, 0, CP_UNIT_V));
    add_quantity(state, operating_case, "ambient", q_value(25, 0, CP_UNIT_DEGC),
                 q_value(25, 0, CP_UNIT_DEGC));
    add_load_mode_as(state, operating_case, name, CP_LOAD_MODE_UNSPECIFIED);
    requirement->source_count = 2U;
    copy_text(requirement->sources[0].reference,
              sizeof requirement->sources[0].reference, "brief#output");
    copy_text(requirement->sources[0].excerpt,
              sizeof requirement->sources[0].excerpt,
              "The 24 V input supply shall produce 5 V for the panel controller.");
    copy_text(requirement->sources[1].reference,
              sizeof requirement->sources[1].reference, reference);
    copy_text(requirement->sources[1].excerpt,
              sizeof requirement->sources[1].excerpt,
              "State whether the load is continuous or peak.");
}

static void copy_expected_prompt(char *out, const char *source)
{
    const char *prefix = "PWR-01 (";
    const char *suffix = "): is the load continuous or peak?";
    size_t used = 0U;
    for (size_t i = 0U; prefix[i] != '\0'
                        && used + 1U < CP_REQ_PROMPT_CAP; ++i) {
        out[used] = prefix[i];
        used++;
    }
    for (size_t i = 0U; source[i] != '\0'
                        && used + 1U < CP_REQ_PROMPT_CAP; ++i) {
        out[used] = source[i];
        used++;
    }
    for (size_t i = 0U; suffix[i] != '\0'
                        && used + 1U < CP_REQ_PROMPT_CAP; ++i) {
        out[used] = suffix[i];
        used++;
    }
    out[used] = '\0';
}

static void check_hash_condition_case(TestState *state, const char *name,
                                      const char *reference, // NOLINT(bugprone-easily-swappable-parameters)
                                      const char *expected_reference)
{
    const char *excerpt = "State whether the load is continuous or peak.";
    const char *source = expected_reference[0] != '\0'
        ? expected_reference : "brief";
    char expected_prompt[CP_REQ_PROMPT_CAP] = {0};
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    CpResolutionTrace trace;
    copy_expected_prompt(expected_prompt, source);
    build_hash_condition_requirement(state, &requirement, name, reference);
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 1U
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE,
                             "PWR-01") ? 1 : 0,
               "AC4 N3 embedded # condition is valid except load ambiguity");
    check_cond(state, cp_requirement_questions(&requirement, &questions)
               && questions.count == 1U && !questions.truncated
               && strcmp(questions.items[0].condition_name, name) == 0
               && strcmp(questions.items[0].source_reference,
                         expected_reference) == 0
               && strcmp(questions.items[0].source_excerpt,
                         expected_reference[0] != '\0' ? excerpt : "") == 0
               && strcmp(questions.items[0].prompt, expected_prompt) == 0
               ? 1 : 0,
               "AC4 N3 embedded # condition selects exact or full suffix source");
    check_cond(state, cp_requirement_resolve_load_mode(
                          &requirement, CP_OPERATING_NOMINAL,
                          CP_LOAD_MODE_PEAK, "engineer:review-3", &report,
                          &trace)
               && strcmp(trace.condition_name, name) == 0
               && strcmp(trace.source_reference, expected_reference) == 0
               && strcmp(trace.source_excerpt,
                         expected_reference[0] != '\0' ? excerpt : "") == 0
               && trace.resolved_mode == CP_LOAD_MODE_PEAK
               && cp_requirement_validate_one(&requirement, &report) ? 1 : 0,
               "AC4 N3 resolution trace matches embedded # source selection");
}

static void test_ac4_embedded_hash_condition_name(TestState *state)
{
    check_hash_condition_case(state, "a#b", "brief#a#b", "brief#a#b");
    check_hash_condition_case(state, "a#b", "a#b", "a#b");
    check_hash_condition_case(state, "a#b", "brief#xa#b", "");
    check_hash_condition_case(state, "a#b", "brief#b", "");
}

static void test_boundary_embedded_hash_length(TestState *state)
{
    char name[CP_REQ_CONDITION_CAP] = {0};
    char reference[CP_REQ_SOURCE_CAP] = {0};
    name[0] = 'a';
    name[1] = '#';
    for (size_t i = 2U; i + 1U < CP_REQ_CONDITION_CAP; ++i) {
        name[i] = 'b';
    }
    for (size_t i = 0U; i < 31U; ++i) {
        reference[i] = 'p';
    }
    reference[31] = '#';
    for (size_t i = 0U; i < 31U; ++i) {
        reference[32U + i] = name[i];
    }
    check_hash_condition_case(state, name, reference, reference);
}

static void test_ac4_missing_source_clause_fallback(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    CpResolutionTrace trace;
    build_ambiguous_load_requirement(state, &requirement);
    requirement.source_count = 1U;
    check_cond(state, cp_requirement_questions(&requirement, &questions)
               && questions.count == 1U
               && strcmp(questions.items[0].source_reference, "") == 0
               && strcmp(questions.items[0].source_excerpt, "") == 0
               && strcmp(questions.items[0].prompt,
                         "PWR-01 (brief): is the 2 A load continuous or peak?") == 0
               && strcmp(requirement.sources[0].reference, "brief#output") == 0
               ? 1 : 0,
               "AC4 question does not cite an unrelated clause");
    check_cond(state, cp_requirement_resolve_load_mode(&requirement,
                                                       CP_OPERATING_NOMINAL,
                                                       CP_LOAD_MODE_CONTINUOUS,
                                                       "engineer:review-1",
                                                       &report, &trace)
               && strcmp(trace.source_reference, "") == 0
               && strcmp(trace.source_excerpt, "") == 0
               && strcmp(trace.condition_name, "load") == 0
               && cp_requirement_validate_one(&requirement, &report) ? 1 : 0,
               "AC4 trace stays consistent when no clause matches");
}

static void build_two_ambiguous_cases(TestState *state,
                                      CpRequirement *requirement)
{
    build_ambiguous_load_requirement(state, requirement);
    requirement->case_count = 2U;
    requirement->cases[1] = requirement->cases[0];
    requirement->cases[1].point = CP_OPERATING_TRANSIENT;
    requirement->cases[1].conditions[1].min = q_value(3, 0, CP_UNIT_A);
    requirement->cases[1].conditions[1].max = q_value(3, 0, CP_UNIT_A);
}

static bool quantities_equal(CpQuantity left, CpQuantity right)
{
    return (bool)(left.value_micro == right.value_micro
                  && left.unit == right.unit);
}

static bool conditions_equal(const CpCondition *left,
                             const CpCondition *right)
{
    return (bool)(strcmp(left->name, right->name) == 0
                  && left->kind == right->kind
                  && quantities_equal(left->min, right->min)
                  && quantities_equal(left->max, right->max)
                  && left->load_mode == right->load_mode
                  && left->omitted == right->omitted);
}

static bool operating_cases_equal(const CpOperatingCase *left,
                                  const CpOperatingCase *right)
{
    if (left->point != right->point
        || left->omitted != right->omitted
        || left->condition_count != right->condition_count) {
        return false;
    }
    for (size_t i = 0U;
         i < left->condition_count && i < CP_REQ_MAX_CONDITIONS; ++i) {
        if (!conditions_equal(&left->conditions[i], &right->conditions[i])) {
            return false;
        }
    }
    return true;
}

static bool sources_equal(const CpRequirement *left,
                          const CpRequirement *right)
{
    if (left->source_count != right->source_count) {
        return false;
    }
    for (size_t i = 0U; i < left->source_count && i < CP_REQ_MAX_SOURCES; ++i) {
        if (strcmp(left->sources[i].reference,
                   right->sources[i].reference) != 0
            || strcmp(left->sources[i].excerpt,
                      right->sources[i].excerpt) != 0) {
            return false;
        }
    }
    return true;
}

static bool verifications_equal(const CpRequirement *left,
                                const CpRequirement *right)
{
    if (left->verification_count != right->verification_count) {
        return false;
    }
    for (size_t i = 0U;
         i < left->verification_count && i < CP_REQ_MAX_VERIFICATIONS; ++i) {
        if (strcmp(left->verifications[i].name,
                   right->verifications[i].name) != 0
            || left->verifications[i].kind != right->verifications[i].kind
            || left->verifications[i].stages != right->verifications[i].stages
            || left->verifications[i].omitted
                != right->verifications[i].omitted) {
            return false;
        }
    }
    return true;
}

static bool requirements_equal(const CpRequirement *left,
                               const CpRequirement *right)
{
    if (strcmp(left->id, right->id) != 0
        || !sources_equal(left, right)
        || strcmp(left->subject, right->subject) != 0
        || left->measurement != right->measurement
        || left->limits.omitted != right->limits.omitted
        || left->limits.has_min != right->limits.has_min
        || left->limits.has_max != right->limits.has_max
        || !quantities_equal(left->limits.min, right->limits.min)
        || !quantities_equal(left->limits.max, right->limits.max)
        || left->case_count != right->case_count
        || !verifications_equal(left, right)
        || left->mandatory != right->mandatory) {
        return false;
    }
    for (size_t i = 0U; i < left->case_count && i < CP_REQ_MAX_CASES; ++i) {
        if (!operating_cases_equal(&left->cases[i], &right->cases[i])) {
            return false;
        }
    }
    return true;
}

static bool traces_equal(const CpResolutionTrace *left,
                         const CpResolutionTrace *right)
{
    return (bool)(strcmp(left->requirement_id, right->requirement_id) == 0
                  && strcmp(left->source_reference,
                            right->source_reference) == 0
                  && strcmp(left->source_excerpt,
                            right->source_excerpt) == 0
                  && strcmp(left->subject, right->subject) == 0
                  && left->point == right->point
                  && strcmp(left->condition_name, right->condition_name) == 0
                  && quantities_equal(left->min, right->min)
                  && quantities_equal(left->max, right->max)
                  && left->resolved_mode == right->resolved_mode
                  && strcmp(left->resolution_source,
                            right->resolution_source) == 0);
}

static void set_trace_sentinel(CpResolutionTrace *trace)
{
    copy_text(trace->requirement_id, sizeof trace->requirement_id, "SENTINEL");
    copy_text(trace->source_reference, sizeof trace->source_reference,
              "sentinel#ref");
    copy_text(trace->source_excerpt, sizeof trace->source_excerpt,
              "sentinel excerpt");
    copy_text(trace->subject, sizeof trace->subject, "sentinel subject");
    trace->point = CP_OPERATING_TRANSIENT;
    copy_text(trace->condition_name, sizeof trace->condition_name,
              "sentinel condition");
    trace->min = q_value(9, 0, CP_UNIT_V);
    trace->max = q_value(9, 0, CP_UNIT_V);
    trace->resolved_mode = CP_LOAD_MODE_PEAK;
    copy_text(trace->resolution_source, sizeof trace->resolution_source,
              "sentinel:source");
}

static void test_ac4_resolution_name_collision(TestState *state)
{
    CpRequirement requirement;
    CpRequirement snapshot;
    CpRequirementReport report;
    CpResolutionTrace trace;
    CpResolutionTrace saved_trace;
    build_ambiguous_load_requirement(state, &requirement);
    add_quantity(state, &requirement.cases[0], "load_mode",
                 q_value(1, 0, CP_UNIT_V), q_value(1, 0, CP_UNIT_V));
    snapshot = requirement;
    set_trace_sentinel(&trace);
    saved_trace = trace;
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 1U
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE,
                             "PWR-01")
               && !report_has(&report, CP_REQ_ISSUE_DUPLICATE_CONDITION,
                              "PWR-01") ? 1 : 0,
               "AC4 collision case is valid except for ambiguity");
    check_cond(state, !cp_requirement_resolve_load_mode(&requirement,
                                                        CP_OPERATING_NOMINAL,
                                                        CP_LOAD_MODE_CONTINUOUS,
                                                        "engineer:review-1",
                                                        &report, &trace)
               && report_has(&report, CP_REQ_ISSUE_DUPLICATE_CONDITION,
                             "PWR-01")
               && requirements_equal(&requirement, &snapshot)
               && traces_equal(&trace, &saved_trace) ? 1 : 0,
               "AC4 resolution refuses load_mode collision without mutation or trace");
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 1U
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE,
                             "PWR-01")
               && !report_has(&report, CP_REQ_ISSUE_DUPLICATE_CONDITION,
                              "PWR-01")
               && requirement.cases[0].condition_count == 4U ? 1 : 0,
               "AC4 colliding case stays ambiguous without a duplicate name");
}

typedef struct {
    const char *first_name;
    CpLoadMode first_mode;
    const char *second_name;
    CpLoadMode second_mode;
    bool with_load;
} ModeCase;

static void build_two_mode_requirement(TestState *state,
                                       CpRequirement *requirement,
                                       const char *first_name,
                                       CpLoadMode first_mode,
                                       const char *second_name,
                                       CpLoadMode second_mode,
                                       bool with_load)
{
    build_valid_power_requirement(state, requirement);
    CpOperatingCase *operating_case = &requirement->cases[0];
    operating_case->condition_count = 0U;
    add_quantity(state, operating_case, "input", q_value(24, 0, CP_UNIT_V),
                 q_value(24, 0, CP_UNIT_V));
    add_quantity(state, operating_case, "ambient", q_value(25, 0, CP_UNIT_DEGC),
                 q_value(25, 0, CP_UNIT_DEGC));
    if (with_load) {
        add_quantity(state, operating_case, "load", q_value(2, 0, CP_UNIT_A),
                     q_value(2, 0, CP_UNIT_A));
    }
    add_load_mode_as(state, operating_case, first_name, first_mode);
    add_load_mode_as(state, operating_case, second_name, second_mode);
}

static void check_multiple_mode_case(TestState *state,
                                     const char *first_name,
                                     CpLoadMode first_mode,
                                     const char *second_name,
                                     CpLoadMode second_mode, bool with_load)
{
    CpRequirement requirement;
    CpRequirement snapshot;
    CpRequirementReport report;
    CpQuestionList questions;
    CpResolutionTrace trace;
    CpResolutionTrace saved_trace;
    build_two_mode_requirement(state, &requirement, first_name, first_mode,
                               second_name, second_mode, with_load);
    snapshot = requirement;
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 1U
               && report_has(&report, CP_REQ_ISSUE_MULTIPLE_LOAD_MODE,
                             "PWR-01")
               && !report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE,
                              "PWR-01")
               ? 1 : 0,
               "AC4 N1 multiple load-mode conditions rejected by order and value");
    check_cond(state,
               !cp_requirement_case_is_load_ambiguous(&requirement.cases[0])
               ? 1 : 0,
               "AC4 N1 multiple load-mode conditions are not a question case");
    check_cond(state, !cp_requirement_questions(&requirement, &questions)
               && questions.count == 0U && !questions.truncated ? 1 : 0,
               "AC4 N1 question query refuses multiple load-mode conditions");
    set_trace_sentinel(&trace);
    saved_trace = trace;
    check_cond(state, !cp_requirement_resolve_load_mode(
                          &requirement, CP_OPERATING_NOMINAL,
                          CP_LOAD_MODE_CONTINUOUS, "engineer:review-1",
                          &report, &trace)
               && report_has(&report, CP_REQ_ISSUE_MULTIPLE_LOAD_MODE,
                             "PWR-01")
               && requirements_equal(&requirement, &snapshot)
               && traces_equal(&trace, &saved_trace) ? 1 : 0,
               "AC4 N1 resolution refuses multiple load-mode conditions cleanly");
}

static void test_ac4_multiple_load_mode_conditions_rejected(TestState *state)
{
    static const ModeCase mode_cases[] = {
        {"mode_a", CP_LOAD_MODE_CONTINUOUS, "mode_b",
         CP_LOAD_MODE_UNSPECIFIED, false},
        {"mode_b", CP_LOAD_MODE_UNSPECIFIED, "mode_a",
         CP_LOAD_MODE_CONTINUOUS, false},
        {"mode_a", CP_LOAD_MODE_UNSPECIFIED, "mode_b",
         CP_LOAD_MODE_UNSPECIFIED, false},
        {"mode_a", CP_LOAD_MODE_CONTINUOUS, "mode_b", CP_LOAD_MODE_PEAK,
         false},
        {"mode_b", CP_LOAD_MODE_PEAK, "mode_a", CP_LOAD_MODE_CONTINUOUS,
         false},
        {"mode_a", CP_LOAD_MODE_CONTINUOUS, "mode_b",
         CP_LOAD_MODE_UNSPECIFIED, true},
        {"mode_b", CP_LOAD_MODE_UNSPECIFIED, "mode_a",
         CP_LOAD_MODE_CONTINUOUS, true}
    };
    for (size_t i = 0U; i < sizeof mode_cases / sizeof mode_cases[0]; ++i) {
        const ModeCase *item = &mode_cases[i];
        check_multiple_mode_case(state, item->first_name, item->first_mode,
                                 item->second_name, item->second_mode,
                                 item->with_load);
    }
}

static void build_two_matching_ambiguous(TestState *state,
                                         CpRequirement *requirement,
                                         const char *first_ref,
                                         const char *first_excerpt,
                                         const char *second_ref,
                                         const char *second_excerpt)
{
    build_ambiguous_load_requirement(state, requirement);
    copy_text(requirement->sources[0].reference,
              sizeof requirement->sources[0].reference, first_ref);
    copy_text(requirement->sources[0].excerpt,
              sizeof requirement->sources[0].excerpt, first_excerpt);
    copy_text(requirement->sources[1].reference,
              sizeof requirement->sources[1].reference, second_ref);
    copy_text(requirement->sources[1].excerpt,
              sizeof requirement->sources[1].excerpt, second_excerpt);
}

static void expect_ambiguous_source_refusal(TestState *state,
                                            const CpRequirement *input)
{
    CpRequirement requirement = *input;
    CpRequirement snapshot = requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    CpResolutionTrace trace;
    CpResolutionTrace saved_trace;
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 2U
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_SOURCE, "PWR-01")
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE,
                             "PWR-01") ? 1 : 0,
               "AC4 N2 validation refuses multiple matching sources by order");
    check_cond(state, !cp_requirement_questions(&requirement, &questions)
               && questions.count == 0U && !questions.truncated ? 1 : 0,
               "AC4 N2 question query refuses multiple matching sources");
    set_trace_sentinel(&trace);
    saved_trace = trace;
    check_cond(state, !cp_requirement_resolve_load_mode(
                          &requirement, CP_OPERATING_NOMINAL,
                          CP_LOAD_MODE_CONTINUOUS, "engineer:review-1",
                          &report, &trace)
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_SOURCE,
                             "PWR-01")
               && requirements_equal(&requirement, &snapshot)
               && traces_equal(&trace, &saved_trace) ? 1 : 0,
               "AC4 N2 resolution refuses multiple matching sources cleanly");
}

static void test_ac4_multiple_matching_sources_refused(TestState *state)
{
    static const char *const refs[] = {"supply#load", "thermal#load", "load",
                                       "brief#load"};
    static const char *const excerpts[] = {
        "The supply shall deliver 2 A.",
        "The thermal load shall draw 2 A.",
        "The load shall draw 2 A.",
        "The supply shall deliver 2 A."
    };
    static const size_t pairs[4][2] = {{0U, 1U}, {1U, 0U}, {2U, 3U}, {3U, 2U}};
    for (size_t i = 0U; i < 4U; ++i) {
        const size_t *pair = pairs[i];
        CpRequirement requirement;
        build_two_matching_ambiguous(state, &requirement, refs[pair[0]],
                                     excerpts[pair[0]], refs[pair[1]],
                                     excerpts[pair[1]]);
        expect_ambiguous_source_refusal(state, &requirement);
    }
}

static void test_ac4_embedded_hash_multiple_sources(TestState *state)
{
    static const char *const refs[2] = {"brief#a#b", "other#a#b"};
    static const char *const excerpts[2] = {
        "The brief shall state the load mode.",
        "The other clause shall state the load mode."
    };
    for (size_t i = 0U; i < 2U; ++i) {
        CpRequirement requirement;
        size_t second = 1U - i;
        build_hash_condition_requirement(state, &requirement, "a#b", refs[i]);
        copy_text(requirement.sources[0].reference,
                  sizeof requirement.sources[0].reference, refs[i]);
        copy_text(requirement.sources[0].excerpt,
                  sizeof requirement.sources[0].excerpt, excerpts[i]);
        copy_text(requirement.sources[1].reference,
                  sizeof requirement.sources[1].reference, refs[second]);
        copy_text(requirement.sources[1].excerpt,
                  sizeof requirement.sources[1].excerpt, excerpts[second]);
        expect_ambiguous_source_refusal(state, &requirement);
    }
}

static void test_ac4_resolved_multiple_matching_sources(TestState *state)
{
    static const char *const refs[2] = {"supply#load", "thermal#load"};
    static const char *const excerpts[2] = {
        "The supply shall deliver 2 A.",
        "The thermal load shall draw 2 A."
    };
    for (size_t i = 0U; i < 2U; ++i) {
        CpRequirement requirement;
        CpRequirement snapshot;
        CpRequirementReport report;
        CpQuestionList questions;
        CpResolutionTrace trace;
        CpResolutionTrace saved_trace;
        size_t second = 1U - i;
        build_valid_power_requirement(state, &requirement);
        copy_text(requirement.sources[0].reference,
                  sizeof requirement.sources[0].reference, refs[i]);
        copy_text(requirement.sources[0].excerpt,
                  sizeof requirement.sources[0].excerpt, excerpts[i]);
        requirement.source_count = 2U;
        copy_text(requirement.sources[1].reference,
                  sizeof requirement.sources[1].reference, refs[second]);
        copy_text(requirement.sources[1].excerpt,
                  sizeof requirement.sources[1].excerpt, excerpts[second]);
        snapshot = requirement;
        check_cond(state, !cp_requirement_validate_one(&requirement, &report)
                   && report.count == 1U
                   && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_SOURCE,
                                 "PWR-01")
                   && !report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE,
                                  "PWR-01") ? 1 : 0,
                   "AC4 N2 resolved case rejects multiple matching sources");
        check_cond(state, cp_requirement_questions(&requirement, &questions)
                   && questions.count == 0U && !questions.truncated ? 1 : 0,
                   "AC4 N2 resolved source ambiguity reports no question");
        set_trace_sentinel(&trace);
        saved_trace = trace;
        check_cond(state, !cp_requirement_resolve_load_mode(
                              &requirement, CP_OPERATING_NOMINAL,
                              CP_LOAD_MODE_PEAK, "engineer:review-2",
                              &report, &trace)
                   && report_has(&report, CP_REQ_ISSUE_NOT_AMBIGUOUS,
                                 "PWR-01")
                   && requirements_equal(&requirement, &snapshot)
                   && traces_equal(&trace, &saved_trace) ? 1 : 0,
                   "AC4 N2 resolved source ambiguity keeps not_ambiguous");
    }
}

static void test_ac4_default_mode_source_ambiguity(TestState *state)
{
    CpRequirement requirement;
    CpRequirement snapshot;
    CpRequirementReport report;
    CpQuestionList questions;
    CpResolutionTrace trace;
    CpResolutionTrace saved_trace;
    build_ambiguous_load_requirement(state, &requirement);
    requirement.source_count = 3U;
    copy_text(requirement.sources[0].reference,
              sizeof requirement.sources[0].reference, "brief#load");
    copy_text(requirement.sources[0].excerpt,
              sizeof requirement.sources[0].excerpt,
              "The supply shall deliver 2 A.");
    copy_text(requirement.sources[1].reference,
              sizeof requirement.sources[1].reference, "a#load_mode");
    copy_text(requirement.sources[1].excerpt,
              sizeof requirement.sources[1].excerpt, "Mode clause A.");
    copy_text(requirement.sources[2].reference,
              sizeof requirement.sources[2].reference, "b#load_mode");
    copy_text(requirement.sources[2].excerpt,
              sizeof requirement.sources[2].excerpt, "Mode clause B.");
    snapshot = requirement;
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 1U
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE,
                             "PWR-01")
               && !report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_SOURCE,
                              "PWR-01") ? 1 : 0,
               "AC4 N2 default mode edge starts with only load ambiguity");
    check_cond(state, cp_requirement_questions(&requirement, &questions)
               && questions.count == 1U
               && strcmp(questions.items[0].source_reference, "brief#load")
                    == 0 ? 1 : 0,
               "AC4 N2 default mode edge cites the unique load clause");
    set_trace_sentinel(&trace);
    saved_trace = trace;
    check_cond(state, !cp_requirement_resolve_load_mode(
                          &requirement, CP_OPERATING_NOMINAL,
                          CP_LOAD_MODE_CONTINUOUS, "engineer:review-1",
                          &report, &trace)
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_SOURCE,
                             "PWR-01")
               && requirements_equal(&requirement, &snapshot)
               && traces_equal(&trace, &saved_trace) ? 1 : 0,
               "AC4 N2 resolution refuses ambiguous default load_mode name");
}

static void test_ac4_unique_default_mode_source_control(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    CpResolutionTrace trace;
    build_ambiguous_load_requirement(state, &requirement);
    copy_text(requirement.sources[0].reference,
              sizeof requirement.sources[0].reference, "brief#load");
    copy_text(requirement.sources[0].excerpt,
              sizeof requirement.sources[0].excerpt,
              "The supply shall deliver 2 A.");
    copy_text(requirement.sources[1].reference,
              sizeof requirement.sources[1].reference, "brief#load_mode");
    copy_text(requirement.sources[1].excerpt,
              sizeof requirement.sources[1].excerpt,
              "State whether the load is continuous or peak.");
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 1U
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE,
                             "PWR-01")
               && !report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_SOURCE,
                              "PWR-01") ? 1 : 0,
               "AC4 N2 unique default mode source keeps load ambiguity");
    check_cond(state, cp_requirement_questions(&requirement, &questions)
               && questions.count == 1U
               && strcmp(questions.items[0].source_reference, "brief#load")
                    == 0 ? 1 : 0,
               "AC4 N2 unique default mode source cites load clause");
    check_cond(state, cp_requirement_resolve_load_mode(
                          &requirement, CP_OPERATING_NOMINAL,
                          CP_LOAD_MODE_CONTINUOUS, "engineer:review-1",
                          &report, &trace)
               && strcmp(trace.source_reference, "brief#load") == 0
               && cp_requirement_validate_one(&requirement, &report) ? 1 : 0,
               "AC4 N2 unique default mode source resolves valid requirement");
}

static void test_ac4_question_refusal_clears_partial_list(TestState *state)
{
    CpRequirement requirement;
    CpQuestionList questions;
    build_two_ambiguous_cases(state, &requirement);
    check_cond(state, cp_requirement_questions(&requirement, &questions)
               && questions.count == 2U ? 1 : 0,
               "AC4 N1 two valid ambiguous cases report two questions");
    add_load_mode_as(state, &requirement.cases[1], "mode_a",
                     CP_LOAD_MODE_CONTINUOUS);
    add_load_mode_as(state, &requirement.cases[1], "mode_b",
                     CP_LOAD_MODE_UNSPECIFIED);
    check_cond(state, !cp_requirement_questions(&requirement, &questions)
               && questions.count == 0U && !questions.truncated ? 1 : 0,
               "AC4 N1 later multiple-mode case clears earlier question");
}

static void test_ac4_source_refusal_clears_partial_list(TestState *state)
{
    CpRequirement requirement;
    CpQuestionList questions;
    build_two_ambiguous_cases(state, &requirement);
    CpCondition *mode = &requirement.cases[1].conditions[1];
    copy_text(mode->name, sizeof mode->name, "m#x");
    mode->kind = CP_CONDITION_LOAD_MODE;
    mode->load_mode = CP_LOAD_MODE_UNSPECIFIED;
    mode->min.unit = CP_UNIT_NONE;
    mode->max.unit = CP_UNIT_NONE;
    requirement.source_count = 3U;
    copy_text(requirement.sources[0].reference,
              sizeof requirement.sources[0].reference, "brief#load");
    copy_text(requirement.sources[0].excerpt,
              sizeof requirement.sources[0].excerpt,
              "The supply shall deliver 2 A.");
    copy_text(requirement.sources[1].reference,
              sizeof requirement.sources[1].reference, "a#m#x");
    copy_text(requirement.sources[1].excerpt,
              sizeof requirement.sources[1].excerpt, "Mode clause A.");
    copy_text(requirement.sources[2].reference,
              sizeof requirement.sources[2].reference, "b#m#x");
    copy_text(requirement.sources[2].excerpt,
              sizeof requirement.sources[2].excerpt, "Mode clause B.");
    check_cond(state, !cp_requirement_questions(&requirement, &questions)
               && questions.count == 0U && !questions.truncated ? 1 : 0,
               "AC4 N2 later ambiguous source clears earlier question");
}

static void test_ac4_two_ambiguous_questions(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    build_two_ambiguous_cases(state, &requirement);
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 2U
               && cp_requirement_questions(&requirement, &questions)
               && questions.count == 2U
               && strcmp(questions.items[0].prompt,
                         "PWR-01 (brief#load): is the 2 A load continuous or peak?")
                    == 0
               && strcmp(questions.items[1].prompt,
                         "PWR-01 (brief#load): is the 3 A load continuous or peak?")
                    == 0
               && questions.items[1].point == CP_OPERATING_TRANSIENT ? 1 : 0,
               "AC4 two ambiguous cases report both questions");
}

static void test_ac4_resolution_preserves_other_questions(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    CpResolutionTrace trace;
    CpOperatingCase transient_snapshot;
    build_two_ambiguous_cases(state, &requirement);
    transient_snapshot = requirement.cases[1];
    check_bool(state, cp_requirement_resolve_load_mode(&requirement,
                                                       CP_OPERATING_NOMINAL,
                                                       CP_LOAD_MODE_CONTINUOUS,
                                                       "engineer:review-1",
                                                       &report, &trace),
               "AC4 nominal resolution succeeds with another open case");
    check_cond(state,
               !cp_requirement_case_is_load_ambiguous(&requirement.cases[0])
               && requirement.cases[0].condition_count == 4U
               && requirement.cases[0].conditions[3].load_mode
                    == CP_LOAD_MODE_CONTINUOUS
               && operating_cases_equal(&requirement.cases[1],
                                        &transient_snapshot)
               && trace.point == CP_OPERATING_NOMINAL
               && strcmp(trace.source_reference, "brief#load") == 0
               && strcmp(trace.condition_name, "load") == 0
               && trace.min.value_micro
                    == q_value(2, 0, CP_UNIT_A).value_micro
               && trace.resolved_mode == CP_LOAD_MODE_CONTINUOUS ? 1 : 0,
               "AC4 nominal resolution leaves the transient case unchanged");
    check_cond(state, cp_requirement_questions(&requirement, &questions)
               && questions.count == 1U
               && questions.items[0].point == CP_OPERATING_TRANSIENT
               && strcmp(questions.items[0].source_reference, "brief#load") == 0
               && strcmp(questions.items[0].source_excerpt,
                         "The supply shall deliver 2 A.") == 0
               && strcmp(questions.items[0].condition_name, "load") == 0
               && questions.items[0].min.value_micro
                    == q_value(3, 0, CP_UNIT_A).value_micro
               && strcmp(questions.items[0].prompt,
                         "PWR-01 (brief#load): is the 3 A load continuous or peak?")
                    == 0 ? 1 : 0,
               "AC4 resolution preserves the other case question");
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 1U
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE,
                             "PWR-01")
               && !report_has(&report, CP_REQ_ISSUE_DUPLICATE_CONDITION,
                              "PWR-01") ? 1 : 0,
               "AC4 resolved nominal case leaves only transient ambiguous");
}

static void test_ac4_resolve_all_cases_valid(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    CpResolutionTrace trace;
    build_two_ambiguous_cases(state, &requirement);
    check_cond(state, cp_requirement_resolve_load_mode(&requirement,
                                                       CP_OPERATING_NOMINAL,
                                                       CP_LOAD_MODE_CONTINUOUS,
                                                       "engineer:review-1",
                                                       &report, &trace)
               && cp_requirement_resolve_load_mode(&requirement,
                                                   CP_OPERATING_TRANSIENT,
                                                   CP_LOAD_MODE_PEAK,
                                                   "engineer:review-2",
                                                   &report, &trace)
               && requirement.cases[0].conditions[3].load_mode
                    == CP_LOAD_MODE_CONTINUOUS
               && requirement.cases[1].conditions[3].load_mode
                    == CP_LOAD_MODE_PEAK
               && trace.point == CP_OPERATING_TRANSIENT
               && trace.resolved_mode == CP_LOAD_MODE_PEAK
               && strcmp(trace.resolution_source, "engineer:review-2") == 0
               ? 1 : 0,
               "AC4 both resolutions succeed and update their own cases");
    check_cond(state, cp_requirement_validate_one(&requirement, &report)
               && report.ok && report.count == 0U
               && cp_requirement_questions(&requirement, &questions)
               && questions.count == 0U ? 1 : 0,
               "AC4 resolving both cases yields a valid requirement");
}

static void test_ac4_explicit_unspecified_mode(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpQuestionList questions;
    CpResolutionTrace trace;
    build_valid_power_requirement(state, &requirement);
    requirement.cases[0].conditions[3].load_mode = CP_LOAD_MODE_UNSPECIFIED;
    check_cond(state, cp_requirement_case_is_load_ambiguous(&requirement.cases[0])
               && cp_requirement_questions(&requirement, &questions)
               && questions.count == 1U ? 1 : 0,
               "AC4 explicit unspecified load mode asks a question");
    check_cond(state, cp_requirement_resolve_load_mode(&requirement,
                                                       CP_OPERATING_NOMINAL,
                                                       CP_LOAD_MODE_PEAK,
                                                       "engineer:review-3",
                                                       &report, &trace)
               && requirement.cases[0].condition_count == 4U
               && requirement.cases[0].conditions[3].load_mode
                    == CP_LOAD_MODE_PEAK
               && trace.resolved_mode == CP_LOAD_MODE_PEAK
               && cp_requirement_validate_one(&requirement, &report) ? 1 : 0,
               "AC4 explicit unspecified mode is updated in place");
    build_valid_power_requirement(state, &requirement);
    check_cond(state, cp_requirement_questions(&requirement, &questions)
               && questions.count == 0U ? 1 : 0,
               "AC4 continuous load condition has no question");
}

static void test_boundary_min_only_limit(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpRequirementResult result;
    CpMeasuredPoint point;
    build_valid_power_requirement(state, &requirement);
    requirement.limits.has_max = false;
    check_bool(state, cp_requirement_validate_one(&requirement, &report),
               "limits min-only requirement is valid");
    point = measured(CP_OPERATING_NOMINAL, q_value(4, 700000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_FAIL
               && result.reason == CP_EVIDENCE_REASON_BELOW_MIN ? 1 : 0,
               "limits min-only below minimum fails");
    point = measured(CP_OPERATING_NOMINAL, q_value(4, 750000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_PASS ? 1 : 0,
               "limits min-only equal minimum passes");
    point = measured(CP_OPERATING_NOMINAL, q_value(8, 0, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_PASS ? 1 : 0,
               "limits min-only above minimum passes");
}

static void test_boundary_max_only_limit(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpRequirementResult result;
    CpMeasuredPoint point;
    build_valid_power_requirement(state, &requirement);
    requirement.limits.has_min = false;
    check_bool(state, cp_requirement_validate_one(&requirement, &report),
               "limits max-only requirement is valid");
    point = measured(CP_OPERATING_NOMINAL, q_value(5, 300000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_FAIL
               && result.reason == CP_EVIDENCE_REASON_ABOVE_MAX ? 1 : 0,
               "limits max-only above maximum fails");
    point = measured(CP_OPERATING_NOMINAL, q_value(5, 250000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_PASS ? 1 : 0,
               "limits max-only equal maximum passes");
    point = measured(CP_OPERATING_NOMINAL, q_value(4, 0, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_PASS ? 1 : 0,
               "limits max-only below maximum passes");
}

static void test_boundary_limit_equality_and_units(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpRequirementResult result;
    CpMeasuredPoint point;
    build_valid_power_requirement(state, &requirement);
    point = measured(CP_OPERATING_NOMINAL, q_value(4, 750000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_PASS ? 1 : 0,
               "limits equal minimum passes");
    point = measured(CP_OPERATING_NOMINAL, q_value(5, 250000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_PASS ? 1 : 0,
               "limits equal maximum passes");
    point = measured(CP_OPERATING_NOMINAL, q_value(5000, 0, CP_UNIT_MV));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_PASS ? 1 : 0,
               "measured 5000 mV passes V limits");
    requirement.limits.min = q_value(4750, 0, CP_UNIT_MV);
    requirement.limits.max = q_value(5, 250000, CP_UNIT_V);
    check_bool(state, cp_requirement_validate_one(&requirement, &report),
               "mixed mV and V limit bounds are valid");
    point = measured(CP_OPERATING_NOMINAL, q_value(4, 740000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U, &result)
               && result.state == CP_EVIDENCE_FAIL
               && result.reason == CP_EVIDENCE_REASON_BELOW_MIN ? 1 : 0,
               "measured value below mixed-unit minimum fails");
}

static void test_boundary_transient_only_failure(TestState *state)
{
    CpRequirement requirement;
    CpRequirementResult result;
    CpMeasuredPoint points[3];
    build_three_point_requirement(state, &requirement);
    points[0] = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    points[1] = measured(CP_OPERATING_WORST_CASE,
                         q_value(5, 100000, CP_UNIT_V));
    points[2] = measured(CP_OPERATING_TRANSIENT,
                         q_value(5, 300000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, points, 3U, &result)
               && result.state == CP_EVIDENCE_FAIL
               && result.reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && result.cases[0].state == CP_EVIDENCE_PASS
               && result.cases[1].state == CP_EVIDENCE_PASS
               && result.cases[2].state == CP_EVIDENCE_FAIL
               && result.cases[2].reason == CP_EVIDENCE_REASON_ABOVE_MAX ? 1 : 0,
               "transient-only failure is not hidden by passing cases");
}

static void test_boundary_evidence_capacity(TestState *state)
{
    CpRequirement requirement;
    CpRequirementResult result;
    CpMeasuredPoint points[CP_REQ_MAX_EVIDENCE + 1U];
    build_valid_power_requirement(state, &requirement);
    for (size_t i = 0U; i < CP_REQ_MAX_EVIDENCE; ++i) {
        points[i] = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    }
    check_cond(state, cp_requirement_evaluate(&requirement, points,
                                              CP_REQ_MAX_EVIDENCE, &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[0].reason
                    == CP_EVIDENCE_REASON_DUPLICATE_MEASUREMENT ? 1 : 0,
               "evidence at capacity is accepted and duplicate is NOT CHECKED");
    points[CP_REQ_MAX_EVIDENCE] = points[0];
    check_cond(state, !cp_requirement_evaluate(&requirement, points,
                                               CP_REQ_MAX_EVIDENCE + 1U,
                                               &result) ? 1 : 0,
               "evidence above capacity is rejected");
    check_cond(state, !cp_requirement_evaluate(&requirement, NULL, 1U,
                                               &result) ? 1 : 0,
               "null evidence with nonzero count is rejected");
}

static void test_boundary_report_truncation(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    build_valid_power_requirement(state, &requirement);
    requirement.limits.has_min = false;
    requirement.limits.has_max = false;
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && !report.truncated && report.count == 1U && !report.ok ? 1 : 0,
               "single diagnostic report is complete");
    build_valid_power_requirement(state, &requirement);
    requirement.case_count = CP_REQ_MAX_CASES;
    for (size_t c = 0U; c < CP_REQ_MAX_CASES; ++c) {
        requirement.cases[c].condition_count = 0U;
        requirement.cases[c].point = (CpOperatingPoint)c;
        for (size_t k = 0U; k < CP_REQ_MAX_CONDITIONS; ++k) {
            add_quantity(state, &requirement.cases[c], "",
                         q_value(1, 0, CP_UNIT_V), q_value(1, 0, CP_UNIT_V));
        }
    }
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.truncated && !report.ok
               && report.count == CP_REQ_MAX_DIAGNOSTICS ? 1 : 0,
               "report truncates after the diagnostic capacity");
}

static void test_boundary_validation_negatives(TestState *state)
{
    CpRequirement requirement;
    build_valid_power_requirement(state, &requirement);
    requirement.source_count = 2U;
    requirement.sources[1] = requirement.sources[0];
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_DUPLICATE_SOURCE,
                            "PWR-01", "AC2 duplicate source reference is rejected");
    build_valid_power_requirement(state, &requirement);
    requirement.subject[0] = (char)1;
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_INVALID_SUBJECT,
                            "PWR-01", "AC2 nonprintable subject is invalid");
    build_valid_power_requirement(state, &requirement);
    requirement.measurement = CP_MEASUREMENT_COUNT;
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_INVALID_MEASUREMENT, "PWR-01",
                            "AC2 out-of-range measurement is invalid");
    build_valid_power_requirement(state, &requirement);
    requirement.limits.min.value_micro = INT64_MAX;
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_VALUE_OVERFLOW,
                            "PWR-01", "AC2 overflowing limit value is rejected");
    build_valid_power_requirement(state, &requirement);
    copy_text(requirement.cases[0].conditions[0].name,
              sizeof requirement.cases[0].conditions[0].name, "bad name");
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_INVALID_CONDITION,
                            "PWR-01", "AC2 invalid condition name is rejected");
    build_valid_power_requirement(state, &requirement);
    requirement.cases[0].point = CP_OPERATING_COUNT;
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_INVALID_OPERATING_POINT, "PWR-01",
                            "AC2 invalid operating point is rejected");
    build_valid_power_requirement(state, &requirement);
    copy_text(requirement.verifications[0].name,
              sizeof requirement.verifications[0].name, "");
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_MISSING_VERIFICATION_NAME, "PWR-01",
                            "AC2 empty verification name is missing");
    build_valid_power_requirement(state, &requirement);
    copy_text(requirement.verifications[0].name,
              sizeof requirement.verifications[0].name, "bad name");
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_INVALID_VERIFICATION, "PWR-01",
                            "AC2 invalid verification name is rejected");
    build_valid_power_requirement(state, &requirement);
    requirement.cases[0].conditions[0].name[0] = '\0';
    expect_validation_issue(state, &requirement,
                            CP_REQ_ISSUE_MISSING_CONDITION_NAME, "PWR-01",
                            "AC2 empty condition name is missing");
}

static void set_requirement_id(CpRequirement *requirement, unsigned value)
{
    char id[CP_REQ_ID_CAP] = {0};
    copy_text(id, sizeof id, "REQ-");
    id[4] = (char)('0' + (int)((value / 10U) % 10U));
    id[5] = (char)('0' + (int)(value % 10U));
    id[6] = '\0';
    copy_text(requirement->id, sizeof requirement->id, id);
}

static void test_set_capacity(TestState *state)
{
    CpRequirementSet set;
    CpRequirement requirement;
    CpRequirementReport report;
    cp_requirement_set_init(&set);
    bool all_added = true;
    for (unsigned i = 0U; i < CP_REQ_MAX_REQUIREMENTS; ++i) {
        build_valid_power_requirement(state, &requirement);
        set_requirement_id(&requirement, i);
        if (!cp_requirement_set_add(&set, &requirement, &report)) {
            all_added = false;
            break;
        }
    }
    check_cond(state, all_added
               && set.requirement_count == CP_REQ_MAX_REQUIREMENTS ? 1 : 0,
               "limits accepts a full requirement set");
    build_valid_power_requirement(state, &requirement);
    set_requirement_id(&requirement, CP_REQ_MAX_REQUIREMENTS);
    check_cond(state, !cp_requirement_set_add(&set, &requirement, &report)
               && report_has(&report, CP_REQ_ISSUE_LIMIT_EXCEEDED,
                             requirement.id)
               && set.requirement_count == CP_REQ_MAX_REQUIREMENTS ? 1 : 0,
               "limits rejects an extra requirement");
}

static void test_count_limits(TestState *state)
{
    CpRequirement requirement;
    build_valid_power_requirement(state, &requirement);
    requirement.cases[0].condition_count = CP_REQ_MAX_CONDITIONS + 1U;
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_TOO_MANY_ITEMS,
                            "PWR-01", "limits rejects condition count above cap");
    build_valid_power_requirement(state, &requirement);
    requirement.case_count = CP_REQ_MAX_CASES + 1U;
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_TOO_MANY_ITEMS,
                            "PWR-01", "limits rejects case count above cap");
    build_valid_power_requirement(state, &requirement);
    requirement.source_count = CP_REQ_MAX_SOURCES + 1U;
    expect_validation_issue(state, &requirement, CP_REQ_ISSUE_TOO_MANY_ITEMS,
                            "PWR-01", "limits rejects source count above cap");
}

static void test_resolution_capacity(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpResolutionTrace trace;
    build_valid_power_requirement(state, &requirement);
    for (unsigned i = 0U; i < 8U; ++i) {
        char name[8] = {0};
        copy_text(name, sizeof name, "spare0");
        name[5] = (char)('0' + (int)i);
        add_quantity(state, &requirement.cases[0], name,
                     q_value(1, 0, CP_UNIT_V), q_value(1, 0, CP_UNIT_V));
    }
    CpCondition *slot = &requirement.cases[0].conditions[3];
    copy_text(slot->name, sizeof slot->name, "budget");
    slot->kind = CP_CONDITION_QUANTITY;
    slot->min = q_value(1, 0, CP_UNIT_V);
    slot->max = q_value(1, 0, CP_UNIT_V);
    slot->load_mode = CP_LOAD_MODE_UNSPECIFIED;
    check_cond(state,
               cp_requirement_case_is_load_ambiguous(&requirement.cases[0])
               && requirement.cases[0].condition_count
                    == CP_REQ_MAX_CONDITIONS ? 1 : 0,
               "limits capacity case is full and ambiguous");
    check_cond(state, !cp_requirement_resolve_load_mode(&requirement,
                                                        CP_OPERATING_NOMINAL,
                                                        CP_LOAD_MODE_CONTINUOUS,
                                                        "engineer:review-4",
                                                        &report, &trace)
               && report_has(&report, CP_REQ_ISSUE_LIMIT_EXCEEDED, "PWR-01")
               && requirement.cases[0].condition_count
                    == CP_REQ_MAX_CONDITIONS
               && cp_requirement_case_is_load_ambiguous(&requirement.cases[0])
               ? 1 : 0,
               "limits resolution does not exceed condition capacity");
}

static void test_issue_names_and_invalid_argument_diagnostics(TestState *state)
{
    CpRequirement requirement;
    CpRequirementSet set;
    CpRequirementReport report;
    CpResolutionTrace trace;
    build_valid_power_requirement(state, &requirement);
    cp_requirement_set_init(&set);
    check_cond(state, strcmp(cp_requirement_issue_name(
                                 CP_REQ_ISSUE_INVALID_ARGUMENT),
                             "invalid_argument") == 0
               && strcmp(cp_requirement_issue_name(
                             CP_REQ_ISSUE_MULTIPLE_LOAD_MODE),
                         "multiple_load_mode") == 0
               && strcmp(cp_requirement_issue_name(
                             CP_REQ_ISSUE_AMBIGUOUS_SOURCE),
                         "ambiguous_source") == 0 ? 1 : 0,
               "N4 issue names match documented codes");
    check_cond(state, !cp_requirement_validate_one(NULL, &report)
               && !report.ok && report.count == 1U
               && report.items[0].issue == CP_REQ_ISSUE_INVALID_ARGUMENT ? 1 : 0,
               "N4 null requirement validation reports invalid_argument");
    check_cond(state, !cp_requirement_set_validate(NULL, &report)
               && !report.ok && report.count == 1U
               && report.items[0].issue == CP_REQ_ISSUE_INVALID_ARGUMENT ? 1 : 0,
               "N4 null set validation reports invalid_argument");
    check_cond(state, !cp_requirement_set_add(NULL, &requirement, &report)
               && !report.ok && report.count == 1U
               && report.items[0].issue == CP_REQ_ISSUE_INVALID_ARGUMENT ? 1 : 0,
               "N4 null set add reports invalid_argument");
    check_cond(state, !cp_requirement_set_add(&set, NULL, &report)
               && !report.ok && report.count == 1U
               && report.items[0].issue == CP_REQ_ISSUE_INVALID_ARGUMENT
               && set.requirement_count == 0U ? 1 : 0,
               "N4 null requirement add reports invalid_argument");
    check_cond(state, !cp_requirement_resolve_load_mode(
                          NULL, CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS,
                          "engineer:review-1", &report, &trace)
               && !report.ok && report.count == 1U
               && report.items[0].issue == CP_REQ_ISSUE_INVALID_ARGUMENT ? 1 : 0,
               "N4 null resolution requirement reports invalid_argument");
}

static void test_mandatory_field_and_issue_classes(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    build_valid_power_requirement(state, &requirement);
    requirement.mandatory = false;
    check_bool(state, cp_requirement_validate_one(&requirement, &report),
               "N1 explicit false mandatory is valid");
    requirement.has_mandatory = false;
    requirement.mandatory = true;
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 1U
               && report_has(&report, CP_REQ_ISSUE_MISSING_MANDATORY, "PWR-01")
               && strcmp(report.items[0].detail, "mandatory") == 0 ? 1 : 0,
               "N1 unset mandatory is missing information by ID");
    check_cond(state, strcmp(cp_requirement_issue_name(
                                 CP_REQ_ISSUE_MISSING_MANDATORY),
                             "missing_mandatory") == 0
               && strcmp(cp_requirement_issue_name(
                             CP_REQ_ISSUE_DUPLICATE_RESOLUTION),
                         "duplicate_resolution") == 0
               && strcmp(cp_requirement_issue_name(
                             CP_REQ_ISSUE_CONFLICTING_RESOLUTION),
                         "conflicting_resolution") == 0 ? 1 : 0,
               "new issue names match documented codes");
    for (int code = 0; code <= (int)CP_REQ_ISSUE_INVALID_OMISSION;
         ++code) {
        CpRequirementIssue issue = (CpRequirementIssue)code;
        const char *name = cp_requirement_issue_name(issue);
        bool missing = (bool)(strncmp(name, "missing_", 8U) == 0
                              || issue == CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE);
        check_bool(state,
                   (bool)(cp_requirement_issue_is_missing(issue) == missing),
                   "issue class agrees with the issue name");
    }
}

/* A typed caller can mark an omitted mode. Its resolution gives the mode. */
static void test_omitted_mode_resolution(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpResolutionTrace trace;
    build_two_ambiguous_cases(state, &requirement);
    requirement.case_count = 1U;
    CpCondition *mode = &requirement.cases[0].conditions[0];
    copy_text(mode->name, sizeof mode->name, "mode");
    mode->kind = CP_CONDITION_LOAD_MODE;
    mode->load_mode = CP_LOAD_MODE_UNSPECIFIED;
    mode->omitted = (unsigned)CP_OMIT_MODE;
    requirement.cases[0].condition_count = 1U;
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 1U && report.has_missing
               && !report.has_invalid
               && report.items[0].issue == CP_REQ_ISSUE_MISSING_LOAD_MODE
               ? 1 : 0, "omitted mode is one missing item");
    check_cond(state, cp_requirement_resolve_load_mode(&requirement,
                   requirement.cases[0].point, CP_LOAD_MODE_PEAK,
                   "engineer:review-1", &report, &trace)
               && cp_requirement_validate_one(&requirement, &report)
               && !report.has_missing ? 1 : 0,
               "resolution supplies the omitted mode");
}

/* The structures of a requirement that have an omission mask. */
typedef enum {
    MASK_LIMITS = 0,
    MASK_CASE = 1,
    MASK_QUANTITY = 2,
    MASK_MODE = 3,
    MASK_VERIFICATION = 4,
    MASK_TARGET_COUNT = 5
} MaskTarget;

typedef enum {
    SHAPE_VALID = 0,
    SHAPE_NO_UNITS = 1,
    SHAPE_REVERSED = 2,
    SHAPE_COUNT = 3
} MaskShape;

typedef struct {
    MaskTarget target;
    MaskShape shape;
    unsigned mask;
} MaskCase;

/* The documented rule, stated apart from the tables of the engine. */
typedef struct {
    unsigned applies;
    unsigned min_unit;
    unsigned max_unit;
    unsigned range;
    const char *detail;
} MaskOracle;

enum {
    MASK_BIT_COUNT = 22, /* 21 defined bits and the first undefined bit. */
    MASK_UNDEFINED = 1 << 21
};

static MaskOracle mask_oracle(MaskTarget target)
{
    const MaskOracle limits = {
        (unsigned)CP_OMIT_UNIT | (unsigned)CP_OMIT_MIN_VALUE
            | (unsigned)CP_OMIT_MIN_UNIT | (unsigned)CP_OMIT_MAX_VALUE
            | (unsigned)CP_OMIT_MAX_UNIT,
        (unsigned)CP_OMIT_UNIT | (unsigned)CP_OMIT_MIN_UNIT,
        (unsigned)CP_OMIT_UNIT | (unsigned)CP_OMIT_MAX_UNIT,
        (unsigned)CP_OMIT_MIN_VALUE | (unsigned)CP_OMIT_MAX_VALUE,
        "limits.omitted"};
    const MaskOracle operating_case = {(unsigned)CP_OMIT_POINT, 0U, 0U, 0U,
                                       "case.omitted"};
    const MaskOracle method = {(unsigned)CP_OMIT_KIND, 0U, 0U, 0U,
                               "verification.omitted"};
    const unsigned both = (unsigned)CP_OMIT_UNIT | (unsigned)CP_OMIT_VALUE
        | (unsigned)CP_OMIT_VALUE_UNIT;
    MaskOracle condition = {
        (unsigned)CP_OMIT_ANY_BOUND | (unsigned)CP_OMIT_KIND
            | (unsigned)CP_OMIT_MODE,
        both | (unsigned)CP_OMIT_MIN | (unsigned)CP_OMIT_MIN_UNIT,
        both | (unsigned)CP_OMIT_MAX | (unsigned)CP_OMIT_MAX_UNIT,
        (unsigned)CP_OMIT_VALUE | (unsigned)CP_OMIT_MIN
            | (unsigned)CP_OMIT_MAX | (unsigned)CP_OMIT_MIN_VALUE
            | (unsigned)CP_OMIT_MAX_VALUE | (unsigned)CP_OMIT_VALUE_VALUE,
        "condition.omitted"};
    if (target == MASK_LIMITS) {
        return limits;
    }
    if (target == MASK_CASE) {
        return operating_case;
    }
    if (target == MASK_VERIFICATION) {
        return method;
    }
    if (target == MASK_MODE) {
        /* The shape is on the load condition, which has no mask here. */
        condition.min_unit = 0U;
        condition.max_unit = 0U;
        condition.range = 0U;
    }
    return condition;
}

static void set_mask(CpRequirement *requirement, const MaskCase *item)
{
    const MaskTarget target = item->target;
    const unsigned mask = item->mask;
    if (target == MASK_LIMITS) {
        requirement->limits.omitted = mask;
    } else if (target == MASK_CASE) {
        requirement->cases[0].omitted = mask;
    } else if (target == MASK_QUANTITY) {
        requirement->cases[0].conditions[1].omitted = mask;
    } else if (target == MASK_MODE) {
        requirement->cases[0].conditions[3].omitted = mask;
    } else {
        requirement->verifications[0].omitted = mask;
    }
}

static void build_masked_requirement(TestState *state, const MaskCase *item,
                                     CpRequirement *requirement)
{
    build_valid_power_requirement(state, requirement);
    set_mask(requirement, item);
    CpCondition *load = &requirement->cases[0].conditions[1];
    CpQuantity *min = item->target == MASK_LIMITS ? &requirement->limits.min
                                                  : &load->min;
    CpQuantity *max = item->target == MASK_LIMITS ? &requirement->limits.max
                                                  : &load->max;
    if (item->shape == SHAPE_NO_UNITS) {
        min->unit = CP_UNIT_NONE;
        max->unit = CP_UNIT_NONE;
    } else if (item->shape == SHAPE_REVERSED) {
        min->value_micro = max->value_micro + INT64_C(1000000);
    }
}

static bool report_has_detail(const CpRequirementReport *report,
                              CpRequirementIssue issue, const char *detail)
{
    for (size_t i = 0U; i < report->count && i < CP_REQ_MAX_DIAGNOSTICS; ++i) {
        if (report->items[i].issue == issue
            && strcmp(report->items[i].requirement_id, "PWR-01") == 0
            && strcmp(report->items[i].detail, detail) == 0) {
            return true;
        }
    }
    return false;
}

static void check_mask_item(TestState *state, bool condition,
                            const MaskCase *item, const char *label)
{
    static const char digits[] = "0123456789abcdef";
    check_bool(state, condition, label);
    if (condition) {
        return;
    }
    /* Name the structure, the shape and the mask in hexadecimal. */
    char text[] = "  structure 0 shape 0 mask 00000000\n";
    text[12] = digits[(unsigned)item->target & 15U];
    text[20] = digits[(unsigned)item->shape & 15U];
    for (unsigned i = 0U; i < 8U; ++i) {
        text[27U + i] = digits[(item->mask >> (28U - 4U * i)) & 15U];
    }
    if (fputs(text, stderr) == EOF) {
        state->failures++;
    }
}

/* A shape diagnostic is absent only when a bit of the same structure explains
 * it. */
static void check_mask_diagnostics(TestState *state, const MaskCase *item,
                                   const CpRequirementReport *report)
{
    const MaskOracle oracle = mask_oracle(item->target);
    bool limits = (bool)(item->target == MASK_LIMITS);
    bool no_units = (bool)(item->shape == SHAPE_NO_UNITS);
    bool foreign = (bool)((item->mask & ~oracle.applies) != 0U);
    check_mask_item(state,
        (bool)(report_has_detail(report, CP_REQ_ISSUE_INVALID_OMISSION,
                                 oracle.detail) == foreign),
        item, "a bit that does not apply is invalid");
    check_mask_item(state,
        (bool)(report_has_detail(report, CP_REQ_ISSUE_MISSING_UNIT,
                                 limits ? "limits.min" : "condition.min")
               == (no_units && (item->mask & oracle.min_unit) == 0U)),
        item, "an unset minimum unit is reported or explained");
    check_mask_item(state,
        (bool)(report_has_detail(report, CP_REQ_ISSUE_MISSING_UNIT,
                                 limits ? "limits.max" : "condition.max")
               == (no_units && (item->mask & oracle.max_unit) == 0U)),
        item, "an unset maximum unit is reported or explained");
    bool reversed = (bool)(item->shape == SHAPE_REVERSED
                           && (item->mask & oracle.range) == 0U);
    check_mask_item(state,
        (bool)(report_has_detail(report, CP_REQ_ISSUE_CONTRADICTORY_RANGE,
                                 limits ? "limits.range" : "condition.range")
               == reversed),
        item, "a reversed range is reported or explained");
    check_mask_item(state,
        (bool)(report->has_invalid == (foreign || reversed)
               && report->has_missing
                   == (no_units || (item->mask & oracle.applies) != 0U)),
        item, "class flags follow the mask and the shape");
}

/* Any set bit, and any unset unit or reversed range, gives a failing report,
 * a refused set item and NOT CHECKED. */
static void check_masked_requirement(TestState *state, const MaskCase *item)
{
    static CpRequirementSet set;
    CpRequirement requirement;
    CpRequirementReport report;
    CpRequirementResult result;
    CpMeasuredPoint point = measured(CP_OPERATING_NOMINAL,
                                     q_value(5, 0, CP_UNIT_V));
    bool expect_ok = (bool)(item->mask == 0U && item->shape == SHAPE_VALID);
    build_masked_requirement(state, item, &requirement);
    bool valid = cp_requirement_validate_one(&requirement, &report);
    check_mask_item(state, (bool)(valid == expect_ok
                                  && report.ok == expect_ok),
                    item, "validation follows the mask");
    check_mask_diagnostics(state, item, &report);
    cp_requirement_set_init(&set);
    bool added = cp_requirement_set_add(&set, &requirement, &report);
    check_mask_item(state, (bool)(added == expect_ok
                                  && set.requirement_count
                                      == (expect_ok ? 1U : 0U)),
                    item, "set add follows the mask");
    bool evaluated = cp_requirement_evaluate(&requirement, &point, 1U,
                                             &result);
    CpEvidenceState expected = expect_ok ? CP_EVIDENCE_PASS
                                         : CP_EVIDENCE_NOT_CHECKED;
    check_mask_item(state, (bool)(evaluated && result.state == expected
                                  && result.case_count
                                      == (expect_ok ? 1U : 0U)),
                    item, "evaluation follows the mask");
}

static void check_masks(TestState *state, MaskCase item)
{
    item.mask = 0U;
    check_masked_requirement(state, &item);
    for (unsigned bit = 0U; bit < (unsigned)MASK_BIT_COUNT; ++bit) {
        item.mask = 1U << bit;
        check_masked_requirement(state, &item);
        item.mask |= (unsigned)MASK_UNDEFINED;
        check_masked_requirement(state, &item);
    }
    item.mask = ~0U;
    check_masked_requirement(state, &item);
}

static void test_omission_masks(TestState *state)
{
    for (int target = 0; target < (int)MASK_TARGET_COUNT; ++target) {
        for (int shape = 0; shape < (int)SHAPE_COUNT; ++shape) {
            const MaskCase item = {(MaskTarget)target, (MaskShape)shape, 0U};
            check_masks(state, item);
        }
    }
}

static const unsigned trace_member_bits = (unsigned)CP_OMIT_UNIT
    | (unsigned)CP_OMIT_MIN | (unsigned)CP_OMIT_MAX | (unsigned)CP_OMIT_VALUE
    | (unsigned)CP_OMIT_MIN_VALUE | (unsigned)CP_OMIT_MIN_UNIT
    | (unsigned)CP_OMIT_MAX_VALUE | (unsigned)CP_OMIT_MAX_UNIT
    | (unsigned)CP_OMIT_MODE | (unsigned)CP_OMIT_POINT | (unsigned)CP_OMIT_ID
    | (unsigned)CP_OMIT_SOURCE_REFERENCE | (unsigned)CP_OMIT_SOURCE_EXCERPT
    | (unsigned)CP_OMIT_SUBJECT | (unsigned)CP_OMIT_CONDITION_NAME
    | (unsigned)CP_OMIT_RESOLUTION_SOURCE;

/* Each set bit refuses the trace. The bits of one bound do not hide a conflict
 * in the other bound. */
static void check_masked_trace(TestState *state, const CpRequirementSet *set,
                               const CpResolutionTrace *stored, unsigned mask)
{
    const unsigned both = (unsigned)CP_OMIT_UNIT | (unsigned)CP_OMIT_VALUE;
    const unsigned min_bits = both | (unsigned)CP_OMIT_MIN
        | (unsigned)CP_OMIT_MIN_VALUE | (unsigned)CP_OMIT_MIN_UNIT;
    const unsigned max_bits = both | (unsigned)CP_OMIT_MAX
        | (unsigned)CP_OMIT_MAX_VALUE | (unsigned)CP_OMIT_MAX_UNIT;
    const unsigned unread = (unsigned)CP_OMIT_ID | (unsigned)CP_OMIT_POINT;
    CpResolutionTrace trace = *stored;
    CpRequirementReport report;
    trace.omitted = mask;
    bool foreign = (bool)((mask & ~trace_member_bits) != 0U);
    check_cond(state, !cp_resolution_traces_validate(set, &trace, 1U, &report)
               && report_has_detail(&report, CP_REQ_ISSUE_INVALID_OMISSION,
                                    "resolution.omitted") == foreign
               && report.has_invalid == foreign
               && report.has_missing
                   == ((mask & trace_member_bits) != 0U) ? 1 : 0,
               "masked trace is refused");
    trace.min = q_value(1, 0, CP_UNIT_A);
    bool conflict = (bool)((mask & (min_bits | unread)) == 0U);
    check_cond(state, !cp_resolution_traces_validate(set, &trace, 1U, &report)
               && report_has_detail(&report,
                                    CP_REQ_ISSUE_CONFLICTING_RESOLUTION,
                                    "resolution.bounds") == conflict ? 1 : 0,
               "only a minimum bit explains a different minimum");
    trace.min = stored->min;
    trace.max = q_value(9, 0, CP_UNIT_A);
    conflict = (bool)((mask & (max_bits | unread)) == 0U);
    check_cond(state, !cp_resolution_traces_validate(set, &trace, 1U, &report)
               && report_has_detail(&report,
                                    CP_REQ_ISSUE_CONFLICTING_RESOLUTION,
                                    "resolution.bounds") == conflict ? 1 : 0,
               "only a maximum bit explains a different maximum");
}

static void test_omission_trace_masks(TestState *state)
{
    static CpRequirementSet set;
    CpRequirement requirement;
    CpRequirementReport report;
    CpResolutionTrace traces[2];
    build_ambiguous_load_requirement(state, &requirement);
    check_bool(state, cp_requirement_resolve_load_mode(&requirement,
                   CP_OPERATING_NOMINAL, CP_LOAD_MODE_PEAK,
                   "engineer:review-1", &report, &traces[0]),
               "trace mask setup resolves");
    cp_requirement_set_init(&set);
    check_bool(state, cp_requirement_set_add(&set, &requirement, &report),
               "trace mask setup is a valid set");
    check_bool(state, cp_resolution_traces_validate(&set, traces, 1U,
                                                    &report),
               "trace without a mask is valid");
    for (unsigned bit = 0U; bit < (unsigned)MASK_BIT_COUNT; ++bit) {
        check_masked_trace(state, &set, &traces[0], 1U << bit);
        check_masked_trace(state, &set, &traces[0],
                           (1U << bit) | (unsigned)MASK_UNDEFINED);
    }
    /* A trace that omits its ID or its point does not claim the case. */
    traces[1] = traces[0];
    for (int i = 0; i < 2; ++i) {
        traces[0].omitted = i == 0 ? (unsigned)CP_OMIT_ID
                                   : (unsigned)CP_OMIT_POINT;
        check_cond(state, !cp_resolution_traces_validate(&set, traces, 2U,
                                                         &report)
                   && !report_has(&report, CP_REQ_ISSUE_DUPLICATE_RESOLUTION,
                                  NULL) ? 1 : 0,
                   "omitted trace identity does not claim a case");
    }
}

/* Refuse a resolution with one issue. Keep the requirement and the trace. */
static void expect_resolution_refused(TestState *state,
                                      const CpRequirement *original,
                                      CpOperatingPoint point,
                                      CpRequirementIssue issue)
{
    CpRequirement requirement = *original;
    CpRequirementReport report;
    CpResolutionTrace trace = {0};
    CpResolutionTrace sentinel = {0};
    set_trace_sentinel(&trace);
    set_trace_sentinel(&sentinel);
    check_cond(state, !cp_requirement_resolve_load_mode(&requirement, point,
                          CP_LOAD_MODE_PEAK, "engineer:review-1", &report,
                          &trace)
               && !report.ok && report_has(&report, issue, "PWR-01") ? 1 : 0,
               "omitted member refuses the resolution");
    check_cond(state, requirements_equal(&requirement, original)
               && traces_equal(&trace, &sentinel) ? 1 : 0,
               "refused resolution keeps the requirement and the trace");
}

static void expect_questions_refused(TestState *state,
                                     const CpRequirement *requirement)
{
    CpQuestionList list;
    check_cond(state, !cp_requirement_questions(requirement, &list)
               && list.count == 0U && !list.truncated ? 1 : 0,
               "omitted member gives no question that states it");
}

/* A case that omits its point is not the nominal case, although its zero value
 * equals CP_OPERATING_NOMINAL. */
static void test_omitted_point_resolution(TestState *state)
{
    CpRequirement requirement;
    build_ambiguous_load_requirement(state, &requirement);
    requirement.cases[0].omitted = (unsigned)CP_OMIT_POINT;
    for (int point = 0; point < (int)CP_OPERATING_COUNT; ++point) {
        requirement.cases[0].point = (CpOperatingPoint)point;
        for (int asked = 0; asked < (int)CP_OPERATING_COUNT; ++asked) {
            expect_resolution_refused(state, &requirement,
                                      (CpOperatingPoint)asked,
                                      CP_REQ_ISSUE_UNKNOWN_CASE);
        }
        expect_questions_refused(state, &requirement);
    }
    for (size_t omitted = 0U; omitted < 2U; ++omitted) {
        CpRequirementReport report;
        CpResolutionTrace trace;
        build_two_ambiguous_cases(state, &requirement);
        requirement.cases[omitted].point = CP_OPERATING_NOMINAL;
        requirement.cases[omitted].omitted = (unsigned)CP_OMIT_POINT;
        requirement.cases[1U - omitted].point = CP_OPERATING_NOMINAL;
        expect_questions_refused(state, &requirement);
        const CpRequirement before = requirement;
        check_cond(state, cp_requirement_resolve_load_mode(&requirement,
                              CP_OPERATING_NOMINAL, CP_LOAD_MODE_PEAK,
                              "engineer:review-1", &report, &trace)
                   && operating_cases_equal(&requirement.cases[omitted],
                                            &before.cases[omitted])
                   && requirement.cases[1U - omitted].condition_count == 4U
                   && trace.point == CP_OPERATING_NOMINAL
                   && quantities_equal(trace.min,
                          before.cases[1U - omitted].conditions[1].min)
                   ? 1 : 0,
                   "resolution changes only the stated nominal case");
        /* The stated case is now resolved. The other case is not a target. */
        expect_resolution_refused(state, &requirement, CP_OPERATING_NOMINAL,
                                  CP_REQ_ISSUE_NOT_AMBIGUOUS);
    }
}

/* A question and a trace state the load bounds. An omitted bound has a zero
 * value that the input did not give. */
static void test_omitted_members_of_target_case(TestState *state)
{
    CpRequirement requirement;
    for (unsigned bit = 0U; bit < (unsigned)MASK_BIT_COUNT; ++bit) {
        const unsigned mask = 1U << bit;
        const bool condition_bit =
            (bool)((mask & mask_oracle(MASK_QUANTITY).applies) != 0U);
        build_ambiguous_load_requirement(state, &requirement);
        requirement.cases[0].conditions[1].omitted = mask;
        expect_questions_refused(state, &requirement);
        CpRequirementIssue issue = CP_REQ_ISSUE_INVALID_OMISSION;
        if (condition_bit) {
            CpRequirementReport report;
            check_bool(state, !cp_requirement_validate_one(&requirement,
                                                           &report),
                       "omitted load member fails validation");
            issue = report.items[0].issue;
        }
        expect_resolution_refused(state, &requirement, CP_OPERATING_NOMINAL,
                                  issue);
        if (mask == (unsigned)CP_OMIT_POINT) {
            continue;
        }
        requirement.cases[0].conditions[1].omitted = 0U;
        requirement.cases[0].omitted = mask;
        expect_questions_refused(state, &requirement);
        expect_resolution_refused(state, &requirement, CP_OPERATING_NOMINAL,
                                  CP_REQ_ISSUE_INVALID_OMISSION);
    }
}

/* A set bit takes precedence over the member. The mode is not stated, so the
 * question is open and a resolution gives the mode. */
static void test_omitted_mode_with_value(TestState *state)
{
    CpRequirement requirement;
    CpRequirementReport report;
    CpResolutionTrace trace;
    CpQuestionList list;
    build_valid_power_requirement(state, &requirement);
    CpCondition *mode = &requirement.cases[0].conditions[3];
    mode->omitted = (unsigned)CP_OMIT_MODE;
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.count == 1U
               && report_has_detail(&report, CP_REQ_ISSUE_MISSING_LOAD_MODE,
                                    "condition.mode")
               && cp_requirement_questions(&requirement, &list)
               && list.count == 1U ? 1 : 0,
               "marked mode is missing although it has a value");
    check_cond(state, cp_requirement_resolve_load_mode(&requirement,
                          CP_OPERATING_NOMINAL, CP_LOAD_MODE_PEAK,
                          "engineer:review-1", &report, &trace)
               && mode->load_mode == CP_LOAD_MODE_PEAK && mode->omitted == 0U
               && cp_requirement_validate_one(&requirement, &report) ? 1 : 0,
               "resolution replaces the marked mode");
    /* A mode bit on a quantity does not explain an open load mode. */
    build_ambiguous_load_requirement(state, &requirement);
    requirement.cases[0].conditions[0].omitted = (unsigned)CP_OMIT_MODE;
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report_has(&report, CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE,
                             "PWR-01")
               && report_has(&report, CP_REQ_ISSUE_MISSING_LOAD_MODE,
                             "PWR-01") ? 1 : 0,
               "mode bit on a quantity keeps the open question");
}

static void run_omission_tests(TestState *state)
{
    test_omitted_mode_resolution(state);
    test_omission_masks(state);
    test_omission_trace_masks(state);
    test_omitted_point_resolution(state);
    test_omitted_members_of_target_case(state);
    test_omitted_mode_with_value(state);
}

static void build_partial_two_case_requirement(TestState *state,
                                               CpRequirement *requirement,
                                               bool transient_first)
{
    CpRequirementReport report;
    CpResolutionTrace trace;
    build_two_ambiguous_cases(state, requirement);
    bool resolved = cp_requirement_resolve_load_mode(requirement,
        CP_OPERATING_NOMINAL, CP_LOAD_MODE_CONTINUOUS,
        "engineer:review-1", &report, &trace);
    check_bool(state, resolved,
               "O3 partial requirement resolves nominal case");
    if (resolved && transient_first) {
        CpOperatingCase swap = requirement->cases[0];
        requirement->cases[0] = requirement->cases[1];
        requirement->cases[1] = swap;
    }
}

static void check_partial_failure_pass(TestState *state,
                                       const CpRequirement *requirement)
{
    CpRequirementResult result;
    CpMeasuredPoint point =
        measured(CP_OPERATING_NOMINAL, q_value(5, 400000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_FAIL
               && result.reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && result.case_count == 2U
               && result.cases[0].point == CP_OPERATING_NOMINAL
               && result.cases[0].state == CP_EVIDENCE_FAIL
               && result.cases[0].reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && result.cases[0].has_measured
               && result.cases[1].point == CP_OPERATING_TRANSIENT
               && result.cases[1].state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && !result.cases[1].has_measured ? 1 : 0,
               "O3 resolved case failure survives unresolved ambiguity");
    point = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && result.case_count == 2U
               && result.cases[0].state == CP_EVIDENCE_PASS
               && result.cases[1].state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE ? 1 : 0,
               "O3 passing resolved case does not hide ambiguity");
}

static void check_partial_missing_ambiguous(TestState *state,
                                            const CpRequirement *requirement)
{
    CpRequirementResult result;
    CpMeasuredPoint point;
    check_cond(state, cp_requirement_evaluate(requirement, NULL, 0U, &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && result.case_count == 2U
               && result.cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && result.cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE ? 1 : 0,
               "O3 missing resolved case reports first missing reason");
    point = measured(CP_OPERATING_TRANSIENT, q_value(5, 400000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && result.case_count == 2U
               && result.cases[0].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT
               && result.cases[1].state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && !result.cases[1].has_measured ? 1 : 0,
               "O3 evidence on ambiguous case is never evaluated");
    point = measured(CP_OPERATING_TRANSIENT, q_value(5, 0, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[1].state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[1].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && !result.cases[1].has_measured ? 1 : 0,
               "O3 passing evidence on ambiguous case cannot pass it");
}

static void test_evaluation_partial_ambiguity_cases(TestState *state)
{
    CpRequirement requirement;
    build_partial_two_case_requirement(state, &requirement, false);
    check_partial_failure_pass(state, &requirement);
    check_partial_missing_ambiguous(state, &requirement);
}

static void check_reversed_missing_pass_fail(TestState *state,
                                             const CpRequirement *requirement)
{
    CpRequirementResult result;
    CpMeasuredPoint point;
    check_cond(state, cp_requirement_evaluate(requirement, NULL, 0U, &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && result.case_count == 2U
               && result.cases[0].point == CP_OPERATING_TRANSIENT
               && result.cases[0].state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[0].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && result.cases[1].point == CP_OPERATING_NOMINAL
               && result.cases[1].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT ? 1 : 0,
               "O3 reversed cases keep first missing reason");
    point = measured(CP_OPERATING_NOMINAL, q_value(5, 400000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_FAIL
               && result.reason == CP_EVIDENCE_REASON_ABOVE_MAX
               && result.cases[0].state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[1].state == CP_EVIDENCE_FAIL ? 1 : 0,
               "O3 reversed failure overrides earlier ambiguity");
    point = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && result.cases[0].state == CP_EVIDENCE_NOT_CHECKED
               && result.cases[1].state == CP_EVIDENCE_PASS ? 1 : 0,
               "O3 reversed pass stays NOT CHECKED");
}

static void check_reversed_ambiguity_resolution(TestState *state,
                                                CpRequirement *requirement)
{
    CpRequirementResult result;
    CpMeasuredPoint point =
        measured(CP_OPERATING_TRANSIENT, q_value(5, 400000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && result.cases[0].reason
                    == CP_EVIDENCE_REASON_AMBIGUOUS_LOAD_MODE
               && !result.cases[0].has_measured
               && result.cases[1].reason
                    == CP_EVIDENCE_REASON_MISSING_MEASUREMENT ? 1 : 0,
               "O3 reversed ignores evidence on ambiguous case");
    CpRequirementReport report;
    CpResolutionTrace trace;
    check_cond(state, cp_requirement_resolve_load_mode(requirement,
        CP_OPERATING_TRANSIENT, CP_LOAD_MODE_PEAK, "engineer:review-2",
        &report, &trace) ? 1 : 0,
        "O3 second resolution completes reversed requirement");
    CpMeasuredPoint both[2];
    both[0] = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    both[1] = measured(CP_OPERATING_TRANSIENT, q_value(5, 200000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(requirement, both, 2U, &result)
               && result.state == CP_EVIDENCE_PASS
               && result.case_count == 2U
               && result.cases[0].state == CP_EVIDENCE_PASS
               && result.cases[1].state == CP_EVIDENCE_PASS ? 1 : 0,
               "O3 fully resolved reversed requirement evaluates both cases");
    both[1] = measured(CP_OPERATING_TRANSIENT, q_value(5, 400000, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(requirement, both, 2U, &result)
               && result.state == CP_EVIDENCE_FAIL
               && result.reason == CP_EVIDENCE_REASON_ABOVE_MAX ? 1 : 0,
               "O3 fully resolved reversed requirement keeps failure");
}

static void test_evaluation_partial_ambiguity_reversed(TestState *state)
{
    CpRequirement requirement;
    build_partial_two_case_requirement(state, &requirement, true);
    check_reversed_missing_pass_fail(state, &requirement);
    check_reversed_ambiguity_resolution(state, &requirement);
}

static void test_evaluation_partial_ambiguity_fail_closed(TestState *state)
{
    CpRequirement requirement;
    CpRequirementResult result;
    CpMeasuredPoint point =
        measured(CP_OPERATING_NOMINAL, q_value(5, 400000, CP_UNIT_V));
    build_partial_two_case_requirement(state, &requirement, false);
    requirement.subject[0] = '\0';
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_INVALID_REQUIREMENT
               && result.case_count == 0U ? 1 : 0,
               "O3 unrelated missing subject fails closed over ambiguity");
    build_partial_two_case_requirement(state, &requirement, false);
    requirement.cases[0].conditions[0].min.unit = CP_UNIT_NONE;
    requirement.cases[0].conditions[0].max.unit = CP_UNIT_NONE;
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_MISSING_UNIT
               && result.case_count == 0U ? 1 : 0,
               "O3 unknown unit beside ambiguity fails closed with reason");
    build_partial_two_case_requirement(state, &requirement, false);
    add_quantity(state, &requirement.cases[0], "conflict",
                 q_value(5, 0, CP_UNIT_V), q_value(3, 0, CP_UNIT_V));
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_INVALID_REQUIREMENT
               && result.case_count == 0U ? 1 : 0,
               "O3 contradictory condition fails closed beside ambiguity");
    CpRequirement truncated;
    build_valid_power_requirement(state, &truncated);
    truncated.case_count = CP_REQ_MAX_CASES;
    for (size_t c = 0U; c < CP_REQ_MAX_CASES; ++c) {
        truncated.cases[c].condition_count = 0U;
        truncated.cases[c].point = (CpOperatingPoint)c;
        for (size_t k = 0U; k < CP_REQ_MAX_CONDITIONS; ++k) {
            add_quantity(state, &truncated.cases[c], "",
                         q_value(1, 0, CP_UNIT_V), q_value(1, 0, CP_UNIT_V));
        }
    }
    check_cond(state, cp_requirement_evaluate(&truncated, &point, 1U, &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_INVALID_REQUIREMENT
               && result.case_count == 0U ? 1 : 0,
               "O3 truncated validation report fails closed");
}

static void fill_invalid_conditions(TestState *state,
                                    CpOperatingCase *operating_case,
                                    size_t target)
{
    for (size_t i = operating_case->condition_count;
         i < target && i < CP_REQ_MAX_CONDITIONS; ++i) {
        add_quantity(state, operating_case, "",
                     q_value(1, 0, CP_UNIT_V), q_value(1, 0, CP_UNIT_V));
    }
}

static void test_evaluation_partial_ambiguity_truncation(TestState *state)
{
    CpRequirement requirement;
    CpRequirementResult result;
    CpMeasuredPoint point =
        measured(CP_OPERATING_NOMINAL, q_value(5, 400000, CP_UNIT_V));
    CpRequirementReport report;
    build_partial_two_case_requirement(state, &requirement, false);
    fill_invalid_conditions(state, &requirement.cases[0],
                            CP_REQ_MAX_CONDITIONS);
    fill_invalid_conditions(state, &requirement.cases[1],
                            CP_REQ_MAX_CONDITIONS);
    requirement.case_count = CP_REQ_MAX_CASES;
    requirement.cases[2].point = CP_OPERATING_WORST_CASE;
    requirement.cases[2].condition_count = 0U;
    fill_invalid_conditions(state, &requirement.cases[2],
                            CP_REQ_MAX_CONDITIONS);
    requirement.sources[1] = requirement.sources[0];
    requirement.verifications[0].stages = 0U;
    requirement.verifications[1].stages = 0U;
    check_cond(state, !cp_requirement_validate_one(&requirement, &report)
               && report.truncated ? 1 : 0,
               "O3 truncated ambiguity report builds");
    check_cond(state, cp_requirement_evaluate(&requirement, &point, 1U,
                                              &result)
               && result.state == CP_EVIDENCE_NOT_CHECKED
               && result.reason == CP_EVIDENCE_REASON_INVALID_REQUIREMENT
               && result.case_count == 0U ? 1 : 0,
               "O3 truncated report beside ambiguity fails closed");
}

/* Fill every field with a passing or failing earlier result before the call. */
static void fill_earlier_result(CpRequirementResult *result,
                                CpEvidenceState earlier)
{
    cp_requirement_result_init(result);
    result->state = earlier;
    result->reason = earlier == CP_EVIDENCE_FAIL ? CP_EVIDENCE_REASON_ABOVE_MAX
                                                 : CP_EVIDENCE_REASON_NONE;
    result->requirement_id[0] = 'X';
    result->case_count = CP_REQ_MAX_CASES;
    for (size_t i = 0U; i < CP_REQ_MAX_CASES; ++i) {
        result->cases[i].state = earlier;
        result->cases[i].has_measured = true;
        result->cases[i].measured.value_micro = 1;
    }
}

static void check_rejected_result(TestState *state,
                                  const CpRequirementResult *result,
                                  const char *id, const char *message)
{
    bool cases_clear = true;
    for (size_t i = 0U; i < CP_REQ_MAX_CASES; ++i) {
        if (result->cases[i].state != CP_EVIDENCE_NOT_CHECKED
            || result->cases[i].has_measured
            || result->cases[i].measured.value_micro != 0) {
            cases_clear = false;
        }
    }
    check_cond(state, result->state == CP_EVIDENCE_NOT_CHECKED
                   && result->reason == CP_EVIDENCE_REASON_INVALID_REQUIREMENT
                   && result->case_count == 0U && cases_clear
                   && strcmp(result->requirement_id, id) == 0 ? 1 : 0,
               message);
}

static void test_evaluation_invalid_arguments_clear_result(TestState *state)
{
    static const CpEvidenceState earlier[] = {CP_EVIDENCE_PASS,
                                              CP_EVIDENCE_FAIL};
    CpRequirement requirement;
    CpMeasuredPoint points[CP_REQ_MAX_EVIDENCE + 1U] = {0};
    build_valid_power_requirement(state, &requirement);
    points[0] = measured(CP_OPERATING_NOMINAL, q_value(5, 0, CP_UNIT_V));
    for (size_t i = 0U; i < sizeof earlier / sizeof earlier[0]; ++i) {
        CpRequirementResult result;
        fill_earlier_result(&result, earlier[i]);
        check_cond(state, !cp_requirement_evaluate(NULL, points, 1U, &result)
                       ? 1 : 0, "null requirement accepted");
        check_rejected_result(state, &result, "",
                              "null requirement kept an earlier result");
        fill_earlier_result(&result, earlier[i]);
        check_cond(state, !cp_requirement_evaluate(&requirement, NULL, 1U,
                                                   &result) ? 1 : 0,
                   "null evidence accepted");
        check_rejected_result(state, &result, requirement.id,
                              "null evidence kept an earlier result");
        fill_earlier_result(&result, earlier[i]);
        check_cond(state, !cp_requirement_evaluate(&requirement, points,
                       CP_REQ_MAX_EVIDENCE + 1U, &result) ? 1 : 0,
                   "evidence over budget accepted");
        check_rejected_result(state, &result, requirement.id,
                              "over-budget evidence kept an earlier result");
        fill_earlier_result(&result, earlier[i]);
        check_cond(state, cp_requirement_evaluate(&requirement, points, 1U,
                                                  &result)
                       && result.state == CP_EVIDENCE_PASS
                       && result.case_count == 1U ? 1 : 0,
                   "valid arguments after an earlier result");
    }
}

static void run_evaluation_tests(TestState *state)
{
    test_evaluation_partial_ambiguity_cases(state);
    test_evaluation_partial_ambiguity_reversed(state);
    test_evaluation_partial_ambiguity_fail_closed(state);
    test_evaluation_partial_ambiguity_truncation(state);
    test_evaluation_invalid_arguments_clear_result(state);
}

int main(void)
{
    TestState state = {0};
    test_ac1_accepts_typed_requirement(&state);
    test_ac1_units_and_measurements(&state);
    test_ac2_units_and_ranges(&state);
    test_ac2_quantity_compare_dimensions(&state);
    test_ac2_quantity_compare_bounds(&state);
    test_ac2_mixed_dimension_load_prompt(&state);
    test_ac2_rejects_bad_units_ranges_and_duplicates(&state);
    test_ac2_missing_fields_part1(&state);
    test_ac2_missing_fields_part2(&state);
    test_ac2_evaluation_states(&state);
    test_ac2_invalid_requirement_evaluation(&state);
    test_ac3_nominal_does_not_satisfy_others(&state);
    test_ac3_order_and_edge_cases(&state);
    test_ac4_question_and_unresolved_state(&state);
    test_ac4_resolution_rejections(&state);
    test_ac4_resolution_and_trace(&state);
    test_ac4_question_source_order_independent(&state);
    test_ac4_custom_load_mode_condition_name(&state);
    test_ac4_custom_mode_beside_load_current(&state);
    test_ac4_embedded_hash_condition_name(&state);
    test_boundary_embedded_hash_length(&state);
    test_ac4_missing_source_clause_fallback(&state);
    test_ac4_resolution_name_collision(&state);
    test_ac4_multiple_load_mode_conditions_rejected(&state);
    test_ac4_multiple_matching_sources_refused(&state);
    test_ac4_embedded_hash_multiple_sources(&state);
    test_ac4_resolved_multiple_matching_sources(&state);
    test_ac4_default_mode_source_ambiguity(&state);
    test_ac4_unique_default_mode_source_control(&state);
    test_ac4_question_refusal_clears_partial_list(&state);
    test_ac4_source_refusal_clears_partial_list(&state);
    test_ac4_two_ambiguous_questions(&state);
    test_ac4_resolution_preserves_other_questions(&state);
    test_ac4_resolve_all_cases_valid(&state);
    test_ac4_explicit_unspecified_mode(&state);
    test_boundary_min_only_limit(&state);
    test_boundary_max_only_limit(&state);
    test_boundary_limit_equality_and_units(&state);
    test_boundary_transient_only_failure(&state);
    test_boundary_evidence_capacity(&state);
    test_boundary_report_truncation(&state);
    test_boundary_validation_negatives(&state);
    test_set_capacity(&state);
    test_count_limits(&state);
    test_resolution_capacity(&state);
    test_issue_names_and_invalid_argument_diagnostics(&state);
    test_mandatory_field_and_issue_classes(&state);
    run_omission_tests(&state);
    run_evaluation_tests(&state);
    if (state.failures != 0) {
        return 1;
    }
    if (puts("PASS requirements") == EOF) {
        return 1;
    }
    return 0;
}
