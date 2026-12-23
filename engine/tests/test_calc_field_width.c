/* Unit tests for the trace width of a target impedance. */
#include <math.h>
#include <stdio.h>
#include "../src/calc_field_width.h"
#include "../src/text.h"

static int failures = 0;
static CpFieldWork work;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s\n", label);
    }
}

static const CpFieldGoal goal_50 = {50.0, 0.1, 100000, 1000000};

static CpFieldTrace outer_trace(void)
{
    const CpFieldTrace trace = {
        .width_lower_nm = 390000, .width_upper_nm = 370000,
        .thickness_nm = 35000, .lower = {{200000, 4.3}}, .lower_count = 1U,
        .frequency_low_hz = 2e8, .frequency_high_hz = 5e9
    };
    return trace;
}

/* Between two planes in one material. The calculation is then fast. */
static CpFieldTrace inner_trace(void)
{
    const CpFieldTrace trace = {
        .width_lower_nm = 170000, .width_upper_nm = 160000,
        .thickness_nm = 17000, .lower = {{200000, 4.2}}, .lower_count = 1U,
        .upper = {{200000, 4.2}}, .upper_count = 1U, .upper_plane = true,
        .side_permittivity = 4.2, .frequency_low_hz = 5e8,
        .frequency_high_hz = 5e9
    };
    return trace;
}

/* The verdict for one width, from a calculation of its own. */
static CpCalcVerdict verdict_at(CpFieldTrace trace, const CpFieldGoal *goal,
                                int32_t width)
{
    CpFieldLine line;
    const CpCalcBounds bounds = {
        CP_CALC_OHM, true, true, goal->impedance * (1.0 - goal->tolerance),
        goal->impedance * (1.0 + goal->tolerance)
    };
    trace.width_upper_nm += width - trace.width_lower_nm;
    trace.width_lower_nm = width;
    (void)cp_field_line(&trace, &work, &line);
    return cp_calc_judge(&line.impedance, &bounds);
}

/* All widths from low to high pass. A width that is 1 % outside does not. */
static void check_found(const CpFieldTrace *trace, const CpFieldGoal *goal,
                        const char *label)
{
    CpFieldWidth width;
    check(cp_field_width(trace, goal, &work, &width), label);
    check((bool)(width.state == CP_FIELD_WIDTH_FOUND
                 && width.reason == CP_CALC_REASON_NONE
                 && fabs(width.line.impedance.value - goal->impedance)
                        <= 0.001 * goal->impedance), label);
    check((bool)(width.low_nm < width.width_nm && width.width_nm < width.high_nm),
          label);
    check(verdict_at(*trace, goal, width.low_nm) == CP_CALC_VERDICT_PASS, label);
    check(verdict_at(*trace, goal, width.high_nm) == CP_CALC_VERDICT_PASS, label);
    check(verdict_at(*trace, goal, width.low_nm - width.low_nm / 100)
              != CP_CALC_VERDICT_PASS, label);
    check(verdict_at(*trace, goal, width.high_nm + width.high_nm / 100)
              != CP_CALC_VERDICT_PASS, label);
}

static void test_found(void)
{
    CpFieldTrace trace = outer_trace();
    check_found(&trace, &goal_50, "50 ohm");
    trace = inner_trace();
    trace.pair_gap_nm = 150000;
    const CpFieldGoal goal = {90.0, 0.1, 100000, 400000};
    check_found(&trace, &goal, "90 ohm between two traces");
}

/* The range of the search limits the result. */
static void test_ends(void)
{
    const CpFieldTrace trace = inner_trace();
    CpFieldGoal goal = {53.1, 0.1, 147000, 153000};
    CpFieldWidth width;
    check((bool)(cp_field_width(&trace, &goal, &work, &width)
                 && width.low_nm == 147000 && width.high_nm == 153000
                 && width.width_nm > 147000 && width.width_nm < 153000),
          "all widths pass");
    goal.width_min_nm = 155000;
    goal.width_max_nm = 160000;
    check((bool)(cp_field_width(&trace, &goal, &work, &width)
                 && width.width_nm == 155000 && width.high_nm == 160000),
          "the narrowest width is nearest to the target");
    goal.width_min_nm = 140000;
    goal.width_max_nm = 145000;
    check((bool)(cp_field_width(&trace, &goal, &work, &width)
                 && width.width_nm == 145000 && width.low_nm == 140000),
          "the widest width is nearest to the target");
}

/* A width at which the model is not valid is not permitted. */
static void test_model_range(void)
{
    CpFieldTrace trace = inner_trace();
    const CpFieldGoal goal = {25.0, 0.25, 300000, 1500000};
    CpFieldWidth width;
    trace.frequency_high_hz = 1.25e10;
    /* The width, the thickness and three times the height are 0.1 wavelengths. */
    const double widest = 0.1 * 299792458.0 / (sqrt(4.2) * 1.25e10) * 1e9 - 617000.0;
    check((bool)(cp_field_width(&trace, &goal, &work, &width)
                 && (double)width.high_nm <= widest
                 && (double)width.high_nm >= 0.99 * widest),
          "the range of the model limits the width");
}

static void test_none(void)
{
    const CpFieldTrace trace = inner_trace();
    CpFieldGoal goal = goal_50;
    CpFieldWidth width;
    goal.impedance = 150.0;
    check((bool)(!cp_field_width(&trace, &goal, &work, &width)
                 && width.state == CP_FIELD_WIDTH_NONE && width.low_nm == 0
                 && width.high_nm == 0), "impedance above the range");
    goal.impedance = 5.0;
    check((bool)(!cp_field_width(&trace, &goal, &work, &width)
                 && width.state == CP_FIELD_WIDTH_NONE), "impedance below the range");
}

static void test_not_checked(void)
{
    CpFieldTrace trace = inner_trace();
    CpFieldGoal goal = goal_50;
    CpFieldWidth width;
    goal.tolerance = 0.01;
    check((bool)(!cp_field_width(&trace, &goal, &work, &width)
                 && width.state == CP_FIELD_WIDTH_NOT_CHECKED
                 && width.reason == CP_CALC_REASON_NONE && width.width_nm > 0
                 && width.low_nm == 0 && width.high_nm == 0),
          "tolerance below the error of the model");
    trace.frequency_low_hz = 0.0;
    check((bool)(!cp_field_width(&trace, &goal_50, &work, &width)
                 && width.state == CP_FIELD_WIDTH_NOT_CHECKED
                 && width.reason == CP_CALC_REASON_MISSING_INPUT
                 && width.subject != NULL
                 && cp_text_is(width.subject, "frequencies of the signal")
                 && width.width_nm > 0), "a width without frequencies can only guide");
    trace = inner_trace();
    trace.frequency_low_hz = 1e6;
    check((bool)(!cp_field_width(&trace, &goal_50, &work, &width)
                 && width.state == CP_FIELD_WIDTH_NOT_CHECKED
                 && width.reason == CP_CALC_REASON_OUTSIDE_MODEL_RANGE),
          "a frequency below the range");
    trace = inner_trace();
    trace.lower[0].permittivity = 0.0;
    check((bool)(!cp_field_width(&trace, &goal_50, &work, &width)
                 && width.state == CP_FIELD_WIDTH_NOT_CHECKED
                 && width.reason == CP_CALC_REASON_MISSING_INPUT
                 && width.width_nm == 0), "no permittivity");
}

static void check_goal(const CpFieldTrace *trace, CpFieldGoal goal, const char *label)
{
    CpFieldWidth width;
    check((bool)(!cp_field_width(trace, &goal, &work, &width)
                 && width.state == CP_FIELD_WIDTH_NOT_CHECKED
                 && width.reason == CP_CALC_REASON_INVALID_INPUT
                 && width.width_nm == 0), label);
}

static void test_goals(void)
{
    CpFieldTrace trace = outer_trace();
    CpFieldWidth width;
    check_goal(&trace, (CpFieldGoal){0.0, 0.1, 100000, 200000}, "no impedance");
    check_goal(&trace, (CpFieldGoal){(double)NAN, 0.1, 100000, 200000}, "NaN");
    check_goal(&trace, (CpFieldGoal){50.0, 0.0, 100000, 200000}, "no tolerance");
    check_goal(&trace, (CpFieldGoal){50.0, 1.0, 100000, 200000}, "tolerance of 1");
    check_goal(&trace, (CpFieldGoal){50.0, 0.1, 0, 200000}, "no width");
    check_goal(&trace, (CpFieldGoal){50.0, 0.1, 200001, 200000}, "no range");
    check_goal(&trace, (CpFieldGoal){50.0, 0.1, 20000, 200000}, "no upper face");
    trace.width_upper_nm = trace.width_lower_nm + 20000;
    check_goal(&trace, (CpFieldGoal){50.0, 0.1, 100000, INT32_MAX}, "largest width");
    trace.width_lower_nm = INT32_MIN;
    trace.width_upper_nm = INT32_MIN;
    check_goal(&trace, goal_50, "negative widths");
    trace.width_lower_nm = 0;
    trace.width_upper_nm = -20000;
    check_goal(&trace, goal_50, "negative upper face");
    trace.width_lower_nm = -20000;
    trace.width_upper_nm = 0;
    check_goal(&trace, goal_50, "negative lower face");
    trace = outer_trace();
    check_goal(NULL, goal_50, "no trace");
    check(!cp_field_width(&trace, NULL, &work, &width), "no goal");
    check(!cp_field_width(&trace, &goal_50, NULL, &width), "no work");
    check(!cp_field_width(&trace, &goal_50, &work, NULL), "no result");
}

int main(void)
{
    test_found();
    test_ends();
    test_model_range();
    test_none();
    test_not_checked();
    test_goals();
    if (failures != 0) {
        printf("%d trace width checks failed\n", failures);
        return 1;
    }
    printf("trace width checks passed\n");
    return 0;
}
