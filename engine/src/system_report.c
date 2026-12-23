#include "system_report.h"
#include <string.h>
#include "text.h"

static bool too_large(CpError *error)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
            "The scenario has more items than one report can have.",
            "Divide the scenario into smaller scenarios, and run the command for each of them.");
    }
    return false;
}

/* Inputs and ports */

typedef struct {
    const char *role;
    const char *name;
    const char *hash;
    const char *revision;
} InputText;

static bool add_inputs(CpSimReport *report, const CpSystemReportInput *in)
{
    const CpSystemScenario *s = in->scenario;
    const InputText items[] = {
        {"scenario", in->file, in->digest, ""},
        {"circuit", s->circuit, in->current->circuit, ""},
        {"requirements", s->requirements, in->current->requirements, ""},
        {"model", s->model_file, in->current->model, s->model_revision}};
    bool good = true;
    for (size_t i = 0U; i < sizeof items / sizeof items[0] && good; ++i) {
        CpSimInput input;
        cp_zero_bytes(&input, sizeof input);
        good = (bool)(cp_copy(input.role, sizeof input.role, items[i].role)
            && cp_copy(input.name, sizeof input.name, items[i].name)
            && cp_copy(input.hash, sizeof input.hash, items[i].hash)
            && cp_copy(input.revision, sizeof input.revision, items[i].revision)
            && cp_sim_add_input(report, &input));
    }
    return good;
}

/* Add pins until the text has no place for one more pin and the mark. The mark
 * shows how many pins are only in the scenario. */
static bool list_pins(const CpSystemPort *port, char *out, size_t cap)
{
    enum { MARK = 24, ONE_PIN = CP_CIRCUIT_ID_CAP + CP_CIRCUIT_PIN_TEXT_CAP };
    CpText text;
    size_t done = 0U;
    cp_text_init(&text, out, cap);
    while (done < port->pin_count
           && text.len + (size_t)ONE_PIN + (size_t)MARK < cap) {
        cp_text_add(&text, done == 0U ? "" : ", ");
        cp_text_add(&text, port->pins[done].component);
        cp_text_add(&text, ".");
        cp_text_add(&text, port->pins[done].pin);
        done++;
    }
    if (done < port->pin_count) {
        cp_text_add(&text, " and ");
        cp_text_uint(&text, (unsigned long long)(port->pin_count - done));
        cp_text_add(&text, " more pins");
    }
    return (bool)!text.failed;
}

static bool add_ports(CpSimReport *report, const CpSystemScenario *s)
{
    bool good = true;
    for (size_t i = 0U; i < s->port_count && good; ++i) {
        const CpSystemPort *from = &s->ports[i];
        CpSimPort port;
        cp_zero_bytes(&port, sizeof port);
        good = (bool)(cp_copy(port.name, sizeof port.name, from->name)
            && cp_copy(port.model, sizeof port.model, s->model_name)
            && cp_copy(port.variable, sizeof port.variable, from->variable)
            && cp_copy(port.unit, sizeof port.unit, cp_unit_name(from->unit))
            && cp_copy(port.net, sizeof port.net, from->net)
            && list_pins(from, port.pins, sizeof port.pins)
            && cp_sim_add_port(report, &port));
    }
    return good;
}

/* Assumptions */

static bool has_assumption(const CpSimReport *report, const char *text)
{
    for (size_t i = 0U; i < report->assumption_count; ++i) {
        if (cp_text_is(report->assumptions[i], text)) {
            return true;
        }
    }
    return false;
}

/* A fixed value of a parameter is an assumption of the scenario. If the report
 * has no place for each of them, a note tells that. */
static bool add_parameter(CpSimReport *report, const CpSystemParameter *p)
{
    char line[CP_SIM_DETAIL_CAP];
    char value[CP_NAME_CAP];
    CpText text;
    if (!cp_quantity_format(&p->value, value, sizeof value)) {
        return false;
    }
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, "Parameter ");
    cp_text_add(&text, p->name);
    cp_text_add(&text, " = ");
    cp_text_add(&text, value);
    cp_text_add(&text, ". Source: ");
    cp_text_add(&text, p->source);
    return (bool)((!text.failed
                   && (has_assumption(report, line)
                       || cp_sim_add_assumption(report, line)))
                  || cp_sim_add_note(report, "parameters_in_scenario",
                      "The list of assumptions does not have each fixed parameter. Read the scenario."));
}

static bool add_reference(CpSimReport *report, const char *net)
{
    char line[CP_SIM_DETAIL_CAP];
    CpText text;
    if (net[0] == '\0') {
        return true;
    }
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, "Each voltage is relative to the net ");
    cp_text_add(&text, net);
    cp_text_add(&text, ".");
    return (bool)(!text.failed && cp_sim_add_assumption(report, line));
}

static bool add_assumptions(CpSimReport *report, const CpSystemScenario *s)
{
    bool good = true;
    for (size_t i = 0U; i < s->assumption_count && good; ++i) {
        good = cp_sim_add_assumption(report, s->assumptions[i]);
    }
    good = (bool)(good && add_reference(report, s->reference));
    for (size_t t = 0U; t < s->test_count; ++t) {
        const CpSystemTest *test = &s->tests[t];
        for (size_t i = 0U; i < test->parameter_count && good; ++i) {
            good = (bool)(test->parameters[i].condition[0] != '\0'
                          || add_parameter(report, &test->parameters[i]));
        }
    }
    return good;
}

/* Notes */

static bool note_name(CpSimReport *report, const char *name)
{
    char line[CP_SIM_DETAIL_CAP];
    CpText text;
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, "The name of the scenario is ");
    cp_text_add(&text, name);
    cp_text_add(&text, ".");
    return (bool)(!text.failed
                  && cp_sim_add_note(report, "scenario_name", line));
}

static bool note_review(CpSimReport *report, const CpSystemScenario *s)
{
    char line[CP_SIM_DETAIL_CAP];
    CpText text;
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, "The scenario states this reviewer: ");
    cp_text_add(&text, s->reviewer);
    cp_text_add(&text, ". Copperline does not verify the person or the review.");
    return cp_sim_add_note(report, "review_not_verified", text.failed
        ? "The scenario states a reviewer. Copperline does not verify the person or the review."
        : line);
}

static bool note_solver(CpSimReport *report, const CpSystemSolver *solver)
{
    char line[CP_SIM_DETAIL_CAP];
    char stop[CP_NAME_CAP];
    CpText text;
    if (!cp_quantity_format(&solver->stop, stop, sizeof stop)) {
        return false;
    }
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, "Solver ida, stop time ");
    cp_text_add(&text, stop);
    cp_text_add(&text, ", ");
    cp_text_uint(&text, (unsigned long long)solver->intervals);
    cp_text_add(&text, " output intervals, tolerance ");
    cp_text_add(&text, solver->tolerance);
    cp_text_add(&text, ". The tolerance and the times are not evidence for the design.");
    return (bool)(!text.failed
                  && cp_sim_add_note(report, "solver_settings", line));
}

/* A quantity has millionths of its unit. The unit of the stop time can be too
 * large for the step, so the step has the largest unit that is not above it.
 * One millionth of 1 ns is one step of the canonical time. */
static bool output_step(const CpSystemSolver *solver, CpQuantity *size)
{
    static const CpUnit units[] = {CP_UNIT_NS, CP_UNIT_US, CP_UNIT_MS,
                                   CP_UNIT_S};
    int64_t stop = 0;
    if (!cp_quantity_canonical(&solver->stop, &stop)) {
        return false;
    }
    int64_t value = stop / (int64_t)solver->intervals;
    size_t unit = 0U;
    while (unit + 1U < sizeof units / sizeof units[0]
           && value >= INT64_C(1000000000)) {
        value /= 1000;
        unit++;
    }
    size->value_micro = value;
    size->unit = units[unit];
    return true;
}

static bool note_samples(CpSimReport *report, const CpSystemSolver *solver)
{
    char line[CP_SIM_DETAIL_CAP];
    char step[CP_NAME_CAP];
    CpQuantity size = {0, CP_UNIT_NS};
    CpText text;
    if (!output_step(solver, &size)) {
        return false;
    }
    const bool tiny = (bool)(size.value_micro == 0);
    size.value_micro += tiny ? 1 : 0;
    if (!cp_quantity_format(&size, step, sizeof step)) {
        return false;
    }
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, "The output step is ");
    cp_text_add(&text, tiny ? "less than " : "about ");
    cp_text_add(&text, step);
    cp_text_add(&text, ". Between two samples, the measures range, minimum, maximum and final can miss a peak, and a delay can miss a crossing that returns.");
    return (bool)(!text.failed
                  && cp_sim_add_note(report, "between_samples", line));
}

static bool add_notes(CpSimReport *report, const CpSystemScenario *s)
{
    return (bool)(note_name(report, s->name)
        && cp_sim_add_note(report, "abstract_model",
            "The model is an abstraction that a person wrote. A pass does not verify the physical circuit, its parts or its layout.")
        && cp_sim_add_note(report, "corners_only",
            "Each run uses the limits of the stated ranges. A value between two corners was not simulated.")
        && note_review(report, s) && note_solver(report, &s->solver)
        && note_samples(report, &s->solver));
}

/* Tests */

static bool test_name(char out[CP_SIM_ID_CAP], const char *prefix, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t index)
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_SIM_ID_CAP);
    cp_text_add(&text, prefix);
    cp_text_uint(&text, (unsigned long long)index + 1ULL);
    return (bool)!text.failed;
}

/* A maximum alone accepts each negative delay. */
static bool note_order(CpSimReport *report, const CpSystemTest *test,
                       const CpRequirement *requirement)
{
    return (bool)(test->measure.kind != CP_SYSTEM_DELAY
        || requirement->limits.has_min
        || cp_sim_add_note(report, "delay_without_minimum",
            "A delay requirement has no minimum, so events in the wrong order also pass. State a minimum of 0 to find a wrong order."));
}

static void add_time(CpText *text, const char *word, const CpQuantity *time) // NOLINT(bugprone-easily-swappable-parameters)
{
    char number[CP_NAME_CAP];
    text->failed = (bool)(!cp_quantity_format(time, number, sizeof number)
                          || text->failed);
    cp_text_add(text, word);
    cp_text_add(text, number);
}

static void add_event(CpText *text, const CpSystemScenario *s,
                      const CpSystemEvent *event)
{
    cp_text_add(text, s->ports[event->port].name);
    add_time(text, event->falls ? " falls_to " : " rises_to ", &event->level);
}

/* What the test measures, with the names of the scenario. The loader checks the
 * kind and the ports. */
static bool describe(const CpSystemScenario *s, const CpSystemMeasure *measure,
                     char out[CP_SIM_DETAIL_CAP])
{
    static const char *const names[] = {
        [CP_SYSTEM_RANGE] = "range of ", [CP_SYSTEM_MAXIMUM] = "maximum of ",
        [CP_SYSTEM_MINIMUM] = "minimum of ",
        [CP_SYSTEM_FINAL] = "last sample of ",
        [CP_SYSTEM_DELAY] = "delay from "};
    CpText text;
    cp_text_init(&text, out, (size_t)CP_SIM_DETAIL_CAP);
    cp_text_add(&text, names[measure->kind]);
    if (measure->kind == CP_SYSTEM_DELAY) {
        if (measure->has_from) {
            add_event(&text, s, &measure->from);
        } else {
            cp_text_add(&text, "the start");
        }
        cp_text_add(&text, " to ");
        add_event(&text, s, &measure->to);
    } else {
        const CpQuantity start = {0, CP_UNIT_S};
        cp_text_add(&text, s->ports[measure->port].name);
        add_time(&text, " from ", measure->has_after ? &measure->after : &start);
        add_time(&text, " to ", measure->has_before ? &measure->before
                                                    : &s->solver.stop);
    }
    return (bool)!text.failed;
}

/* A test that covers no operating point is not added: cp_sim_add_missing
 * reports each point. */
static bool add_tests(CpSimReport *report, const CpSystemReportInput *in,
                      size_t test_of[CP_SIM_MAX_TESTS], CpError *error)
{
    const CpSystemScenario *s = in->scenario;
    for (size_t i = 0U; i < s->test_count; ++i) {
        const CpSystemBoundTest *bound = &in->binding->tests[i];
        char id[CP_SIM_ID_CAP];
        if (!bound->covers || bound->points == 0U) {
            continue;
        }
        const CpSimTestRequest request = {id,
            &in->requirements->requirements[bound->requirement],
            s->tests[i].method, bound->points, NULL, 0U};
        const size_t place = report->test_count;
        if (!note_order(report, &s->tests[i], request.requirement)) {
            return too_large(error);
        }
        if (!test_name(id, "test-", i)
            || !cp_sim_add_test(report, &request, error)) {
            return false;
        }
        if (!describe(s, &s->tests[i].measure,
                      report->tests[place].measured_as)) {
            return too_large(error);
        }
        test_of[place] = i;
    }
    return true;
}

static bool has_prefix(const char *text)
{
    static const char prefix[] = CP_SYSTEM_METHOD_PREFIX;
    size_t i = 0U;
    while (prefix[i] != '\0' && text[i] == prefix[i]) {
        i++;
    }
    return (bool)(prefix[i] == '\0');
}

/* True if a gap before this one has the same requirement. */
static bool is_repeated(const CpSystemReportInput *in, size_t index)
{
    for (size_t i = 0U; i < index; ++i) {
        if (in->binding->gaps[i] == in->binding->gaps[index]) {
            return true;
        }
    }
    return false;
}

/* Each operating point of a method that needs an omitted behaviour is not
 * checked, and the detail of its runs is that behaviour. */
static bool add_gap_method(CpSimReport *report, const CpSimTestRequest *request,
                           const char *behaviour, CpError *error)
{
    const size_t first = report->run_count;
    if (!cp_sim_add_test(report, request, error)) {
        return false;
    }
    for (size_t i = first; i < report->run_count; ++i) {
        cp_sim_stop(report, i, CP_SIM_REASON_UNSUPPORTED, behaviour);
    }
    return true;
}

static void add_other_methods(CpText *text, const CpRequirement *r)
{
    enum { METHODS_END = 160 };
    size_t named = 0U;
    size_t others = 0U;
    for (size_t i = 0U; i < r->verification_count; ++i) {
        const CpVerificationMethod *v = &r->verifications[i];
        if (v->kind == CP_VERIFICATION_SIMULATION && has_prefix(v->name)) {
            continue;
        }
        others++;
        if (text->len + strlen(v->name) < (size_t)METHODS_END) {
            cp_text_add(text, named == 0U ? " Its other methods: " : ", ");
            cp_text_add(text, v->name);
            named++;
        }
    }
    if (others > named) {
        cp_text_add(text, named == 0U ? " Its other methods: " : " and ");
        cp_text_uint(text, (unsigned long long)(others - named));
        cp_text_add(text, " in the requirements file");
    }
    cp_text_add(text, others == 0U ? " It has no other method." : ".");
}

/* The note says that this check does not cover the requirement, and what can
 * cover it. Only the text of the behaviour can be too long. */
static bool note_gap(CpSimReport *report, const char *id, // NOLINT(bugprone-easily-swappable-parameters)
                     const CpRequirement *r, const char *behaviour)
{
    char line[CP_SIM_DETAIL_CAP];
    CpText text;
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, "This check does not cover ");
    cp_text_add(&text, r->id);
    cp_text_add(&text, ".");
    add_other_methods(&text, r);
    cp_text_add(&text, " Not modelled: ");
    cp_text_add(&text, text.len + strlen(behaviour) < sizeof line
        ? behaviour : "see the scenario.");
    return (bool)(!text.failed && cp_sim_add_note(report, id, line));
}

/* The note is there also when the requirement has no method for this command,
 * and when two behaviours have the same requirement. */
static bool add_gap(CpSimReport *report, const CpSystemReportInput *in,
                    size_t index, CpError *error)
{
    const CpSystemGap *gap = &in->scenario->gaps[index];
    const CpRequirement *r =
        &in->requirements->requirements[in->binding->gaps[index]];
    char id[CP_SIM_ID_CAP];
    if (!test_name(id, "not_modelled_", index)
        || !note_gap(report, id, r, gap->behaviour)) {
        return too_large(error);
    }
    const bool repeated = is_repeated(in, index);
    for (size_t i = 0U; i < r->verification_count && !repeated; ++i) {
        const CpVerificationMethod *v = &r->verifications[i];
        const CpSimTestRequest request = {id, r, v->name,
            (unsigned)CP_SIM_ALL_POINTS, NULL, 0U};
        if (v->kind == CP_VERIFICATION_SIMULATION && has_prefix(v->name)
            && !add_gap_method(report, &request, gap->behaviour, error)) {
            return false;
        }
    }
    return true;
}

bool cp_system_report_fill(CpSimReport *report, const CpSystemReportInput *in,
                           size_t test_of[CP_SIM_MAX_TESTS], CpError *error)
{
    if (report == NULL || in == NULL || test_of == NULL || error == NULL) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)CP_SIM_MAX_TESTS; ++i) {
        test_of[i] = CP_SYSTEM_NO_TEST;
    }
    if (!add_inputs(report, in) || !add_ports(report, in->scenario)
        || !add_assumptions(report, in->scenario)
        || !add_notes(report, in->scenario)) {
        return too_large(error);
    }
    if (!add_tests(report, in, test_of, error)) {
        return false;
    }
    for (size_t i = 0U; i < in->scenario->gap_count; ++i) {
        if (!add_gap(report, in, i, error)) {
            return false;
        }
    }
    return cp_sim_add_missing(report, in->requirements, CP_SYSTEM_METHOD_PREFIX,
                              error);
}

/* Values */

/* A run with a violation has only the end that is outside the limits. So the
 * detail has both ends, as exact decimals in the SI unit. */
static void name_ends(CpSimRun *run, const CpSystemValue *value)
{
    char low[CP_SIM_VALUE_CAP];
    char high[CP_SIM_VALUE_CAP];
    char line[CP_SIM_DETAIL_CAP];
    const char *unit = cp_unit_name(cp_sim_si_unit(value->dimension));
    CpText text;
    if (!cp_sim_value_text(value->low, value->dimension, low, sizeof low)
        || !cp_sim_value_text(value->high, value->dimension, high,
                              sizeof high)) {
        return;
    }
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, "The range is from ");
    cp_text_add(&text, low);
    cp_text_add(&text, " ");
    cp_text_add(&text, unit);
    cp_text_add(&text, " to ");
    cp_text_add(&text, high);
    cp_text_add(&text, " ");
    cp_text_add(&text, unit);
    cp_text_add(&text, ".");
    if (!text.failed) {
        (void)cp_copy(run->detail, sizeof run->detail, line);
    }
}

/* Both ends of a range occur in the run. Thus one end outside the limits is a
 * proved violation, also if the other end is inside. */
static void judge(CpSimReport *report, size_t run, const CpSystemValue *value)
{
    CpSystemEnds ends = {0.0, 0.0};
    if (!cp_system_ends(value, &ends)) {
        cp_sim_stop(report, run, CP_SIM_REASON_INVALID_VALUE,
                    "The measured value cannot be converted.");
        return;
    }
    const CpSimRun *item = &report->runs[run];
    cp_sim_judge_range(report, run, ends.low, ends.high);
    if (!value->both_ends_occur
        || item->reason != CP_SIM_REASON_INSUFFICIENT_RESOLUTION) {
        return;
    }
    cp_sim_judge(report, run, ends.low);
    if (item->state != CP_EVIDENCE_FAIL) {
        cp_sim_judge(report, run, ends.high);
    }
    name_ends(&report->runs[run], value);
}

/* Put what belongs to this run after the cause. A long cause of a run without a
 * value stays alone. */
static void add_detail(CpSimRun *run, const CpSystemMeasure *measure,
                       const CpSystemValue *value)
{
    char line[CP_SIM_DETAIL_CAP];
    CpText text;
    cp_text_init(&text, line, sizeof line);
    cp_text_add(&text, run->detail);
    cp_text_add(&text, run->detail[0] == '\0' ? "" : " ");
    cp_text_add(&text, "Samples in the window: ");
    cp_text_uint(&text, (unsigned long long)value->samples);
    cp_text_add(&text, ".");
    if (measure->kind == CP_SYSTEM_FINAL) {
        cp_text_add(&text, " Only the last sample was judged.");
    }
    if (value->from.seen && value->from.at_start) {
        cp_text_add(&text, " The event from was at the first sample.");
    }
    if (value->to.seen && value->to.at_start) {
        cp_text_add(&text, " The event to was at the first sample.");
    }
    if (!text.failed) {
        (void)cp_copy(run->detail, sizeof run->detail, line);
    }
}

void cp_system_report_value(CpSimReport *report, size_t run,
                            const CpSystemMeasure *measure,
                            const CpSystemValue *value)
{
    double observed = 0.0;
    if (report == NULL || measure == NULL || value == NULL
        || run >= report->run_count) {
        return;
    }
    if (value->outcome == CP_SYSTEM_MEASURED) {
        judge(report, run, value);
    } else if (value->outcome == CP_SYSTEM_EVENT_MISSING
               && cp_sim_steps_to_si(value->observed, CP_DIM_TIME, &observed)) {
        cp_sim_event_missing(report, run, observed);
    } else {
        cp_sim_stop(report, run, value->reason, value->detail);
    }
    add_detail(&report->runs[run], measure, value);
}
