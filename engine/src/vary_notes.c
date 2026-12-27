#include "text.h"
#include "vary_run.h"

/* What a study does not show. Each note has its own code, and
 * docs/variation-study.md explains each code. */

enum { LIST_CAP = 160, LIST_ROOM = 16 };

typedef struct {
    CpSimNote *notes;
    size_t count;
    bool failed;
} Notes;

/* Names with a comma between them. A long list ends with "and others". */
typedef struct {
    char text[LIST_CAP];
    bool more;
} List;

static void list_add(List *list, const char *name)
{
    char next[LIST_CAP];
    CpText text;
    if (list->more) {
        return;
    }
    cp_text_init(&text, next, sizeof next - (size_t)LIST_ROOM);
    cp_text_add(&text, list->text);
    cp_text_add(&text, list->text[0] == '\0' ? "" : ", ");
    cp_text_add(&text, name);
    list->more = text.failed;
    (void)(text.failed ? cp_append(list->text, sizeof list->text,
                                   ", and others")
                       : cp_copy(list->text, sizeof list->text, next));
}

static void add(Notes *n, const char *code, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (n->count >= (size_t)CP_VARY_MAX_NOTES) {
        n->failed = true;
        return;
    }
    CpSimNote *note = &n->notes[n->count];
    n->count++;
    n->failed = (bool)(!cp_copy(note->code, sizeof note->code, code)
                       || !cp_copy(note->text, sizeof note->text, message)
                       || n->failed);
}

/* A note about the items of a list. An empty list gives no note. */
static void add_list(Notes *n, const char *code, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                     const List *list)
{
    char out[CP_SIM_DETAIL_CAP];
    CpText text;
    if (list->text[0] == '\0') {
        return;
    }
    cp_text_init(&text, out, sizeof out);
    cp_text_add(&text, message);
    cp_text_add(&text, list->text);
    cp_text_add(&text, ".");
    n->failed = (bool)(n->failed || text.failed);
    add(n, code, out);
}

static void start_list(List *list)
{
    list->text[0] = '\0';
    list->more = false;
}

/* Parts of the bench that keep their nominal value in each sample. */
static void note_fixed_parts(Notes *n, const CpVariation *v)
{
    List list;
    const CpBench *bench = &v->simulation.bench;
    start_list(&list);
    for (size_t i = 0U; i < bench->part_count; ++i) {
        const CpBenchPart *p = &bench->parts[i];
        if (p->has_tolerance && p->tolerance > 0U
            && cp_vary_parameter(&v->run.study, p->reference)
                >= (size_t)CP_VARY_MAX_PARAMETERS) {
            list_add(&list, p->reference);
        }
    }
    add_list(n, "parts_not_varied",
             "Parts with a tolerance that keep their nominal value in the study: ",
             &list);
}

static bool in_vary(const CpBenchTest *test, int part)
{
    for (size_t i = 0U; i < test->tolerance_count; ++i) {
        if (test->tolerances[i] == part) {
            return true;
        }
    }
    return false;
}

/* Parameters that no corner of the test varies. */
static void note_corners(Notes *n, const CpVariation *v)
{
    List list;
    const CpBench *bench = &v->simulation.bench;
    const CpBenchTest *test = &bench->tests[v->test];
    start_list(&list);
    for (size_t i = 0U; i < v->run.study.parameter_count; ++i) {
        const char *name = v->run.study.parameters[i].component;
        if (!in_vary(test, cp_vary_part(bench, name))) {
            list_add(&list, name);
        }
    }
    add_list(n, "corners_not_run",
             "The test of the bench has no corners for these parameters: ",
             &list);
}

/* Parameters whose bounds are narrower than the tolerance of the bench. */
static void note_bounds(Notes *n, const CpVariation *v)
{
    List list;
    const CpSimulation *s = &v->simulation;
    start_list(&list);
    for (size_t i = 0U; i < v->run.study.parameter_count
                        && s->circuit.problem[0] == '\0'; ++i) {
        const CpVaryParameter *p = &v->run.study.parameters[i];
        int low = 1;
        int high = 1;
        CpSimTolerance range;
        if (!cp_deck_tolerance(&s->bench, &s->circuit,
                               cp_vary_part(&s->bench, p->component), &range)
            || !cp_quantity_compare(&p->min, &range.min, &low)
            || !cp_quantity_compare(&p->max, &range.max, &high)
            || low != 0 || high != 0) {
            list_add(&list, p->component);
        }
    }
    add_list(n, "bounds_inside_tolerance",
        "The bounds are narrower than the tolerance of the bench, so no sample is near its ends: ",
        &list);
}

/* Conditions with a range that have one value in each sample. */
static void note_conditions(Notes *n, const CpVariation *v)
{
    List list;
    const CpSimulation *s = &v->simulation;
    const CpOperatingCase *item = cp_vary_case(
        cp_bench_requirement(&s->document.requirements,
                             s->bench.tests[v->test].requirement),
        v->run.study.point);
    start_list(&list);
    for (size_t i = 0U; item != NULL && i < item->condition_count; ++i) {
        const CpCondition *c = &item->conditions[i];
        int order = 0;
        if (c->kind == CP_CONDITION_QUANTITY
            && (!cp_quantity_compare(&c->min, &c->max, &order)
                || order != 0)) {
            list_add(&list, c->name);
        }
    }
    add_list(n, "conditions_fixed",
        "Conditions with a range that have one value in the study. Only the corners show their ends: ",
        &list);
}

/* A change can also be too small for the unit of the limits. */
static void note_changes(Notes *n, const CpVariation *v)
{
    List list;
    start_list(&list);
    for (size_t i = 0U; i < v->run.study.parameter_count; ++i) {
        const CpVarySensitivity *item = &v->run.sensitivity[i];
        if (item->has_change && item->change.value_micro == 0) {
            list_add(&list, v->run.study.parameters[i].component);
        }
    }
    add_list(n, "no_visible_change",
        "Parameters whose bounds do not change the measured value by a millionth of its unit: ",
        &list);
}

static bool is_ngspice(const char *method)
{
    static const char prefix[] = "ngspice:";
    size_t i = 0U;
    while (prefix[i] != '\0' && method[i] == prefix[i]) {
        i++;
    }
    return (bool)(prefix[i] == '\0');
}

static void list_simulators(List *list, const CpRequirement *r)
{
    for (size_t i = 0U; i < r->verification_count; ++i) {
        if (r->verifications[i].kind == CP_VERIFICATION_SIMULATION
            && !is_ngspice(r->verifications[i].name)) {
            list_add(list, r->verifications[i].name);
        }
    }
}

/* A simulation with another program is not one of the corners. */
static void note_simulators(Notes *n, const CpVariation *v)
{
    List list;
    const CpRequirementSet *set = &v->simulation.document.requirements;
    start_list(&list);
    for (size_t i = 0U; i < set->requirement_count; ++i) {
        list_simulators(&list, &set->requirements[i]);
    }
    add_list(n, "other_simulators",
        "Methods with another simulator did not run, and they stay necessary: ",
        &list);
}

bool cp_vary_notes(const CpVariation *v, CpSimNote notes[CP_VARY_MAX_NOTES],
                   size_t *count)
{
    Notes n = {notes, 0U, false};
    const CpVaryStudy *study = &v->run.study;
    add(&n, "models_only",
        "Each value is from the models of the bench and the stated distributions. It is not a measurement of real parts.");
    add(&n, "distributions_not_verified",
        "Copperline does not verify the distributions, the bounds and their evidence.");
    add(&n, "correlation_not_verified", study->correlated
        ? "The study states the correlation of the parameters. Copperline does not verify it. Each pair without a coefficient is independent."
        : "The study states that the parameters are independent. Copperline does not verify it.");
    add(&n, "one_parameter_at_a_time",
        "The sensitivity changes one parameter at a time, and only to its bounds. It does not show an effect of two parameters together.");
    add(&n, "samples_without_files",
        "The study keeps no files of ngspice for its simulations. The table samples.csv has the values to run a sample again.");
    add(&n, "aging_not_compared",
        "The bounds are inside tolerance_percent of the bench. Copperline did not compare them with the aging and the temperature drift of the parts.");
    note_fixed_parts(&n, v);
    note_corners(&n, v);
    note_bounds(&n, v);
    note_conditions(&n, v);
    note_changes(&n, v);
    note_simulators(&n, v);
    *count = n.count;
    return (bool)!n.failed;
}
