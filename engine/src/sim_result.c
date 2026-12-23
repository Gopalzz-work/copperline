#include "sim_result.h"
#include <math.h>
#include "text.h"

static bool refuse(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
            "Correct the test file or the requirements file, and run the command again.");
    }
    return false;
}

const char *cp_sim_reason_name(CpSimReason reason)
{
    static const char *const names[CP_SIM_REASON_COUNT] = {
        "none", "below_min", "above_max", "event_missing", "not_run",
        "missing_model", "compile_error", "not_converged", "invalid_value",
        "unsupported", "timeout", "output_limit", "tool_failure",
        "missing_coverage", "ambiguous_load_mode", "insufficient_resolution"};
    return (int)reason >= 0 && reason < CP_SIM_REASON_COUNT
        ? names[reason] : "unknown";
}

/* Report */

void cp_sim_report_reset(CpSimReport *report, const char *operation, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *solver)
{
    if (report != NULL) {
        cp_zero_bytes(report, sizeof *report);
        (void)cp_copy(report->operation, sizeof report->operation, operation);
        (void)cp_copy(report->solver, sizeof report->solver, solver);
    }
}

bool cp_sim_add_input(CpSimReport *report, const CpSimInput *input)
{
    if (report == NULL || input == NULL
        || report->input_count >= (size_t)CP_SIM_MAX_INPUTS) {
        return false;
    }
    report->inputs[report->input_count] = *input;
    report->input_count++;
    return true;
}

bool cp_sim_add_note(CpSimReport *report, const char *code, const char *text) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (report == NULL) {
        return false;
    }
    for (size_t i = 0U; i < report->note_count; ++i) {
        if (cp_text_is(report->notes[i].code, code)) {
            return true;
        }
    }
    if (report->note_count >= (size_t)CP_SIM_MAX_NOTES) {
        return false;
    }
    CpSimNote *note = &report->notes[report->note_count];
    if (!cp_copy(note->code, sizeof note->code, code)
        || !cp_copy(note->text, sizeof note->text, text)) {
        return false;
    }
    report->note_count++;
    return true;
}

bool cp_sim_add_port(CpSimReport *report, const CpSimPort *port)
{
    if (report == NULL || port == NULL
        || report->port_count >= (size_t)CP_SIM_MAX_PORTS) {
        return false;
    }
    report->ports[report->port_count] = *port;
    report->port_count++;
    return true;
}

bool cp_sim_add_assumption(CpSimReport *report, const char *text)
{
    if (report == NULL
        || report->assumption_count >= (size_t)CP_SIM_MAX_ASSUMPTIONS
        || !cp_copy(report->assumptions[report->assumption_count],
                    sizeof report->assumptions[0], text)) {
        return false;
    }
    report->assumption_count++;
    return true;
}

bool cp_sim_add_file(CpSimRun *run, const CpSimFile *file)
{
    if (run == NULL || file == NULL
        || run->file_count >= (size_t)CP_SIM_MAX_FILES) {
        return false;
    }
    run->files[run->file_count] = *file;
    run->file_count++;
    return true;
}

const CpQuantity *cp_sim_setting(const CpSimRun *run, CpSimSettingKind kind,
                                 const char *name)
{
    for (size_t i = 0U; run != NULL && i < run->setting_count; ++i) {
        if (run->settings[i].kind == kind
            && cp_text_is(run->settings[i].name, name)) {
            return &run->settings[i].value;
        }
    }
    return NULL;
}

/* Tests */

static bool states_method(const CpRequirement *requirement, const char *method)
{
    for (size_t i = 0U; i < requirement->verification_count; ++i) {
        const CpVerificationMethod *v = &requirement->verifications[i];
        if (v->kind == CP_VERIFICATION_SIMULATION
            && cp_text_is(v->name, method)) {
            return true;
        }
    }
    return false;
}

static CpSimTest *new_test(CpSimReport *report, const char *id, // NOLINT(bugprone-easily-swappable-parameters)
                           const CpRequirement *requirement, const char *method,
                           CpError *error)
{
    if (report->test_count >= (size_t)CP_SIM_MAX_TESTS) {
        (void)refuse(error, "limit_exceeded", "There are too many tests.");
        return NULL;
    }
    CpSimTest *test = &report->tests[report->test_count];
    cp_zero_bytes(test, sizeof *test);
    if (!cp_copy(test->id, sizeof test->id, id)
        || !cp_copy(test->requirement, sizeof test->requirement,
                    requirement->id)
        || !cp_copy(test->method, sizeof test->method, method)
        || !cp_copy(test->subject, sizeof test->subject,
                    requirement->subject)) {
        (void)refuse(error, "limit_exceeded", "A name of a test is too long.");
        return NULL;
    }
    test->measurement = requirement->measurement;
    test->limits = requirement->limits;
    test->first_run = report->run_count;
    report->test_count++;
    return test;
}

static CpSimRun *new_run(CpSimReport *report, CpOperatingPoint point,
                         CpSimReason reason, CpError *error)
{
    if (report->run_count >= (size_t)CP_SIM_MAX_RUNS) {
        (void)refuse(error, "limit_exceeded",
                     "The corners of the tests need too many runs.");
        return NULL;
    }
    CpSimRun *run = &report->runs[report->run_count];
    cp_zero_bytes(run, sizeof *run);
    run->test = report->test_count - 1U;
    run->point = point;
    run->state = CP_EVIDENCE_NOT_CHECKED;
    run->reason = reason;
    report->run_count++;
    report->tests[run->test].run_count++;
    return run;
}

/* Bit i of corner selects min or max of ranged value i. */
typedef struct {
    unsigned corner;
    unsigned ranged;
} Corner;

static bool add_value(CpSimRun *run, CpSimSettingKind kind, const char *name,
                      const CpQuantity range[2], Corner *corner)
{
    int order = 0;
    CpSimSetting *setting = &run->settings[run->setting_count];
    if (!cp_quantity_compare(&range[0], &range[1], &order)
        || !cp_copy(setting->name, sizeof setting->name, name)) {
        return false;
    }
    setting->kind = kind;
    setting->value = range[0];
    if (order != 0) {
        setting->value = range[(corner->corner >> corner->ranged) & 1U];
        corner->ranged++;
    }
    run->setting_count++;
    return true;
}

static bool add_load_mode(CpSimRun *run, const CpCondition *condition)
{
    CpSimSetting *setting = &run->settings[run->setting_count];
    setting->kind = CP_SIM_SETTING_LOAD_MODE;
    setting->load_mode = condition->load_mode;
    run->setting_count++;
    return cp_copy(setting->name, sizeof setting->name, condition->name);
}

/* Set the values of one corner. The counts fit: the loader of the
 * requirements and add_case check them. */
static bool set_corner(CpSimRun *run, const CpOperatingCase *item,
                       const CpSimTestRequest *request, Corner *corner)
{
    const bool nominal = (bool)(item->point == CP_OPERATING_NOMINAL);
    bool good = true;
    for (size_t i = 0U; i < item->condition_count && good; ++i) {
        const CpCondition *c = &item->conditions[i];
        const CpQuantity range[2] = {c->min, c->max};
        good = c->kind == CP_CONDITION_QUANTITY
            ? add_value(run, CP_SIM_SETTING_CONDITION, c->name, range, corner)
            : add_load_mode(run, c);
    }
    for (size_t i = 0U; i < request->tolerance_count && good; ++i) {
        const CpSimTolerance *t = &request->tolerances[i];
        const CpQuantity range[2] = {nominal ? t->nominal : t->min,
                                     nominal ? t->nominal : t->max};
        good = add_value(run, CP_SIM_SETTING_TOLERANCE, t->name, range, corner);
    }
    return good;
}

static bool add_case(CpSimReport *report, const CpSimTestRequest *request,
                     const CpOperatingCase *item, CpError *error)
{
    const CpSimReason reason = cp_requirement_case_is_load_ambiguous(item)
        ? CP_SIM_REASON_AMBIGUOUS_LOAD_MODE : CP_SIM_REASON_NOT_RUN;
    unsigned corners = 1U;
    for (unsigned i = 0U; i < corners; ++i) {
        CpSimRun *run = new_run(report, item->point, reason, error);
        Corner corner = {i, 0U};
        if (run == NULL) {
            return false;
        }
        if (!set_corner(run, item, request, &corner)) {
            return refuse(error, "invalid_range",
                          "The range of a condition or a tolerance is not valid.");
        }
        if (corner.ranged > (unsigned)CP_SIM_MAX_RANGED) {
            return refuse(error, "limit_exceeded",
                "An operating case has more than six values with a range.");
        }
        corners = 1U << corner.ranged;
    }
    return true;
}

static bool wants_point(unsigned points, CpOperatingPoint point)
{
    return (bool)(points == (unsigned)CP_SIM_ALL_POINTS
                  || ((points >> (unsigned)point) & 1U) != 0U);
}

/* Each stated point must be an operating case of the requirement. */
static bool points_known(const CpSimTestRequest *request)
{
    unsigned left = request->points;
    for (size_t i = 0U; i < request->requirement->case_count; ++i) {
        left &= ~(1U << (unsigned)request->requirement->cases[i].point);
    }
    return (bool)(left == 0U);
}

bool cp_sim_add_test(CpSimReport *report, const CpSimTestRequest *request,
                     CpError *error)
{
    if (report == NULL || request == NULL || error == NULL
        || request->requirement == NULL
        || request->tolerance_count > (size_t)CP_SIM_MAX_TOLERANCES) {
        return false;
    }
    const CpRequirement *r = request->requirement;
    if (!states_method(r, request->method)) {
        return refuse(error, "unknown_method",
            "The requirement does not state this verification method with the kind simulation.");
    }
    if (!points_known(request)) {
        return refuse(error, "unknown_operating_point",
                      "The requirement does not have this operating point.");
    }
    if (new_test(report, request->id, r, request->method, error) == NULL) {
        return false;
    }
    for (size_t i = 0U; i < r->case_count; ++i) {
        if (wants_point(request->points, r->cases[i].point)
            && !add_case(report, request, &r->cases[i], error)) {
            return false;
        }
    }
    return true;
}

/* Coverage */

static bool has_prefix(const char *text, const char *prefix)
{
    size_t i = 0U;
    while (prefix[i] != '\0' && text[i] == prefix[i]) {
        i++;
    }
    return (bool)(prefix[i] == '\0');
}

static bool is_covered(const CpSimReport *report, const char *requirement, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *method, CpOperatingPoint point)
{
    for (size_t i = 0U; i < report->run_count; ++i) {
        const CpSimTest *test = &report->tests[report->runs[i].test];
        if (report->runs[i].point == point
            && cp_text_is(test->requirement, requirement)
            && cp_text_is(test->method, method)) {
            return true;
        }
    }
    return false;
}

static bool cover_method(CpSimReport *report, const CpRequirement *r,
                         const char *method, CpError *error)
{
    bool open = false;
    for (size_t i = 0U; i < r->case_count; ++i) {
        const CpOperatingPoint point = r->cases[i].point;
        if (is_covered(report, r->id, method, point)) {
            continue;
        }
        if (!open && new_test(report, "", r, method, error) == NULL) {
            return false;
        }
        open = true;
        if (new_run(report, point, CP_SIM_REASON_MISSING_COVERAGE, error)
            == NULL) {
            return false;
        }
    }
    return true;
}

static bool cover_requirement(CpSimReport *report, const CpRequirement *r,
                              const char *prefix, CpError *error)
{
    for (size_t i = 0U; i < r->verification_count; ++i) {
        const CpVerificationMethod *v = &r->verifications[i];
        if (v->kind == CP_VERIFICATION_SIMULATION && has_prefix(v->name, prefix)
            && !cover_method(report, r, v->name, error)) {
            return false;
        }
    }
    return true;
}

bool cp_sim_add_missing(CpSimReport *report, const CpRequirementSet *set,
                        const char *prefix, CpError *error)
{
    if (report == NULL || set == NULL || prefix == NULL || error == NULL) {
        return false;
    }
    for (size_t i = 0U; i < set->requirement_count; ++i) {
        if (!cover_requirement(report, &set->requirements[i], prefix, error)) {
            return false;
        }
    }
    return true;
}

/* Values */

/* The number of units of cp_quantity_canonical in one SI unit. */
static double units_in_si(CpDimension dimension)
{
    switch (dimension) {
    case CP_DIM_VOLTAGE:
    case CP_DIM_CURRENT:
    case CP_DIM_POWER:
    case CP_DIM_RESISTANCE:
    case CP_DIM_INDUCTANCE:
        return 1e6;
    case CP_DIM_CAPACITANCE:
        return 1e12;
    case CP_DIM_TIME:
        return 1e9;
    case CP_DIM_TEMPERATURE:
    case CP_DIM_FREQUENCY:
        return 1.0;
    case CP_DIM_NONE:
    default:
        return 0.0;
    }
}

/* The number of millionths of this unit in one SI unit, or 0. */
static double micro_in_si(CpUnit unit)
{
    const CpQuantity one = {INT64_C(1), unit};
    CpDimension dimension = CP_DIM_NONE;
    int64_t scale = 0;
    if (!cp_unit_dimension(unit, &dimension)
        || !cp_quantity_canonical(&one, &scale) || scale <= 0) {
        return 0.0;
    }
    return units_in_si(dimension) * (double)CP_QUANTITY_SCALE / (double)scale;
}

bool cp_sim_to_si(const CpQuantity *quantity, double *value)
{
    if (quantity == NULL || value == NULL) {
        return false;
    }
    const double scale = micro_in_si(quantity->unit);
    *value = scale > 0.0 ? (double)quantity->value_micro / scale : 0.0;
    return (bool)(scale > 0.0);
}

bool cp_sim_from_si(double value, CpUnit unit, CpQuantity *out)
{
    static const double most = 9.0e18;
    if (out == NULL) {
        return false;
    }
    const double scaled = value * micro_in_si(unit);
    out->value_micro = 0;
    out->unit = unit;
    if (!isfinite(value) || micro_in_si(unit) <= 0.0 || !isfinite(scaled)
        || scaled > most || scaled < -most) {
        return false;
    }
    out->value_micro = (int64_t)round(scaled);
    return true;
}

/* Judgement */

/* The excess over a limit in SI units. A difference below a part in 10^12 is
 * a rounding error of the conversion, and not a violation. */
static double excess(double value, double limit) // NOLINT(bugprone-easily-swappable-parameters)
{
    const double difference = value - limit;
    return fabs(difference) <= fabs(limit) * 1e-12 ? 0.0 : difference;
}

/* How one end of the value lies to the limits. room is the distance to the
 * nearest limit in SI units, and negative for a violation. */
typedef struct {
    CpSimReason reason;
    double room;
} Position;

typedef struct {
    bool usable;
    double min;
    double max;
} Bounds;

static Bounds read_bounds(const CpLimit *limits)
{
    Bounds b = {(bool)(limits->has_min || limits->has_max), 0.0, 0.0};
    if (limits->has_min) {
        b.usable = (bool)(b.usable && cp_sim_to_si(&limits->min, &b.min));
    }
    if (limits->has_max) {
        b.usable = (bool)(b.usable && cp_sim_to_si(&limits->max, &b.max));
    }
    return b;
}

static Position locate(const CpLimit *limits, const Bounds *b, double value)
{
    const double below = limits->has_min ? excess(b->min, value) : -HUGE_VAL;
    const double above = limits->has_max ? excess(value, b->max) : -HUGE_VAL;
    Position p = {CP_SIM_REASON_NONE, -fmax(below, above)};
    if (below > 0.0) {
        p.reason = CP_SIM_REASON_BELOW_MIN;
    } else if (above > 0.0) {
        p.reason = CP_SIM_REASON_ABOVE_MAX;
    }
    return p;
}

/* The limit in the unit of the report. */
static CpQuantity in_unit(const CpQuantity *limit, CpUnit unit)
{
    CpQuantity shown = *limit;
    double value = 0.0;
    return limit->unit != unit && cp_sim_to_si(limit, &value)
        && cp_sim_from_si(value, unit, &shown) ? shown : *limit;
}

/* The value in the report must show the violation, so it is never rounded to
 * the limit or across it. */
static void show_violation(CpQuantity *value, const CpLimit *limits,
                           CpSimReason reason)
{
    const CpUnit unit = value->unit;
    int order = 0;
    if (reason == CP_SIM_REASON_BELOW_MIN
        && cp_quantity_compare(value, &limits->min, &order) && order >= 0) {
        *value = in_unit(&limits->min, unit);
        value->value_micro--;
    } else if (reason == CP_SIM_REASON_ABOVE_MAX
               && cp_quantity_compare(value, &limits->max, &order)
               && order <= 0) {
        *value = in_unit(&limits->max, unit);
        value->value_micro++;
    }
}

/* The margin of a violation is never rounded to 0. */
static void show_margin(CpQuantity *margin, CpSimReason reason)
{
    if (reason != CP_SIM_REASON_NONE && margin->value_micro > -1) {
        margin->value_micro = -1;
    }
}

/* The smaller unit of the limits, so that the rounding loses the least. */
static CpUnit report_unit(const CpLimit *limits)
{
    if (!limits->has_min || !limits->has_max) {
        return limits->has_max ? limits->max.unit : limits->min.unit;
    }
    return micro_in_si(limits->min.unit) > micro_in_si(limits->max.unit)
        ? limits->min.unit : limits->max.unit;
}

static CpSimRun *open_run(CpSimReport *report, size_t run)
{
    return report != NULL && run < report->run_count
        && report->runs[run].test < report->test_count
        ? &report->runs[run] : NULL;
}

static void decide(CpSimRun *run, const Position *low, const Position *high)
{
    run->detail[0] = '\0';
    run->has_measured = true;
    run->has_margin = true;
    run->reason = low->reason;
    run->state = low->reason == CP_SIM_REASON_NONE ? CP_EVIDENCE_PASS
                                                   : CP_EVIDENCE_FAIL;
    if (low->reason != high->reason) {
        run->state = CP_EVIDENCE_NOT_CHECKED;
        run->reason = CP_SIM_REASON_INSUFFICIENT_RESOLUTION;
        (void)cp_copy(run->detail, sizeof run->detail,
            "A limit is inside the uncertainty of the measured value. Use a smaller output step.");
    }
}

void cp_sim_judge_range(CpSimReport *report, size_t run, double low, // NOLINT(bugprone-easily-swappable-parameters)
                        double high)
{
    CpSimRun *item = open_run(report, run);
    if (item == NULL) {
        return;
    }
    const CpLimit *limits = &report->tests[item->test].limits;
    const Bounds bounds = read_bounds(limits);
    if (!bounds.usable) {
        cp_sim_stop(report, run, CP_SIM_REASON_INVALID_VALUE,
                    "The requirement has no usable limit.");
        return;
    }
    if (!isfinite(low) || !isfinite(high) || low > high) {
        cp_sim_stop(report, run, CP_SIM_REASON_INVALID_VALUE,
                    "The measured value is not a finite number.");
        return;
    }
    const Position first = locate(limits, &bounds, low);
    const Position last = locate(limits, &bounds, high);
    const CpUnit unit = report_unit(limits);
    if (!cp_sim_from_si(low, unit, &item->measured)
        || !cp_sim_from_si(high, unit, &item->measured_high)
        || !cp_sim_from_si(fmin(first.room, last.room), unit, &item->margin)) {
        cp_sim_stop(report, run, CP_SIM_REASON_INVALID_VALUE,
                    "The measured value is outside the range of the unit.");
        return;
    }
    show_violation(&item->measured, limits, first.reason);
    show_violation(&item->measured_high, limits, last.reason);
    show_margin(&item->margin, first.room < last.room ? first.reason
                                                      : last.reason);
    decide(item, &first, &last);
}

void cp_sim_judge(CpSimReport *report, size_t run, double value)
{
    cp_sim_judge_range(report, run, value, value);
}

void cp_sim_stop(CpSimReport *report, size_t run, CpSimReason reason, // NOLINT(bugprone-easily-swappable-parameters)
                 const char *detail)
{
    CpSimRun *item = open_run(report, run);
    if (item == NULL) {
        return;
    }
    item->state = CP_EVIDENCE_NOT_CHECKED;
    item->reason = reason;
    item->has_measured = false;
    item->has_margin = false;
    if (!cp_copy(item->detail, sizeof item->detail, detail)) {
        (void)cp_copy(item->detail, sizeof item->detail,
                      "The cause is too long for the report. Read the log.");
    }
}

void cp_sim_event_missing(CpSimReport *report, size_t run, double observed) // NOLINT(bugprone-easily-swappable-parameters)
{
    double max = 0.0;
    CpSimRun *item = open_run(report, run);
    if (item == NULL) {
        return;
    }
    const CpLimit *limits = &report->tests[item->test].limits;
    cp_sim_stop(report, run, CP_SIM_REASON_EVENT_MISSING,
        "The event did not occur, and the simulated time is too short to prove a violation.");
    if (limits->has_max && cp_sim_to_si(&limits->max, &max)
        && limits->max.unit >= CP_UNIT_NS && isfinite(observed)
        && observed >= max) {
        item->state = CP_EVIDENCE_FAIL;
        (void)cp_copy(item->detail, sizeof item->detail,
            "The event did not occur in the simulated time, which is longer than the limit.");
    }
}

/* Conclusion */

typedef struct {
    size_t pass;
    size_t fail;
    size_t open;
    bool timeout;
    bool tool;
} Counts;

static void count_run(const CpSimRun *run, Counts *counts)
{
    if (run->state == CP_EVIDENCE_PASS) {
        counts->pass++;
    } else if (run->state == CP_EVIDENCE_FAIL) {
        counts->fail++;
    } else {
        counts->open++;
        counts->timeout = (bool)(counts->timeout
                                 || run->reason == CP_SIM_REASON_TIMEOUT);
        counts->tool = (bool)(counts->tool
            || run->reason == CP_SIM_REASON_TOOL_FAILURE
            || run->reason == CP_SIM_REASON_OUTPUT_LIMIT);
    }
}

/* One failed run decides a test. A test without a run has no result. */
static CpEvidenceState test_state(const CpSimReport *report,
                                  const CpSimTest *test, Counts *all)
{
    Counts own = {0U, 0U, 0U, false, false};
    for (size_t i = 0U; i < test->run_count; ++i) {
        count_run(&report->runs[test->first_run + i], &own);
        count_run(&report->runs[test->first_run + i], all);
    }
    if (own.fail > 0U) {
        return CP_EVIDENCE_FAIL;
    }
    return own.open == 0U && own.pass > 0U ? CP_EVIDENCE_PASS
                                           : CP_EVIDENCE_NOT_CHECKED;
}

static void summarize(CpSimReport *report, const Counts *counts)
{
    CpText text;
    cp_text_init(&text, report->summary, sizeof report->summary);
    if (report->error.status != CP_STATUS_OK) {
        cp_text_add(&text, report->error.message);
        return;
    }
    if (report->run_count == 0U) {
        cp_text_add(&text, "There is no test, so nothing was checked.");
        return;
    }
    cp_text_uint(&text, counts->pass);
    cp_text_add(&text, " of ");
    cp_text_uint(&text, report->run_count);
    cp_text_add(&text, " runs are inside their limits, ");
    cp_text_uint(&text, counts->fail);
    cp_text_add(&text, " violate a limit, and ");
    cp_text_uint(&text, counts->open);
    cp_text_add(&text, " have no result.");
    cp_text_add(&text, report->passed
        ? " This is evidence for the simulated models only, and not an approval."
        : "");
}

CpStatus cp_sim_conclude(CpSimReport *report)
{
    Counts counts = {0U, 0U, 0U, false, false};
    bool all = true;
    if (report == NULL) {
        return CP_STATUS_INTERNAL;
    }
    for (size_t i = 0U; i < report->test_count; ++i) {
        CpSimTest *test = &report->tests[i];
        test->state = test_state(report, test, &counts);
        all = (bool)(all && test->run_count > 0U);
    }
    const bool good = (bool)(report->error.status == CP_STATUS_OK);
    report->complete = (bool)(good && all && report->run_count > 0U
                              && counts.open == 0U);
    report->passed = (bool)(report->complete && counts.fail == 0U);
    summarize(report, &counts);
    if (!good) {
        return report->error.status;
    }
    if (report->passed) {
        return CP_STATUS_OK;
    }
    if (counts.fail == 0U && counts.timeout) {
        return CP_STATUS_TIMEOUT;
    }
    return counts.fail == 0U && counts.tool ? CP_STATUS_TOOL : CP_STATUS_GATE;
}
