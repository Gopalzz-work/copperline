#include "spice_deck.h"
#include "text.h"

/* The input of ngspice. Its names are numbers of the bench and the netlist, and
 * no text of a user goes into it. The models come from the model reader, which
 * permits only known statements. */

typedef struct {
    const CpBench *bench;
    const CpDeckCircuit *circuit;
    const CpSpiceLibrary *library;
    const CpBenchTest *test;
    const CpSimRun *run;
    CpText text;
    bool bad;
} Deck;

static bool fail(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
            "Make the test bench smaller, or correct the values of its tests.");
    }
    return false;
}

/* Numbers */

/* The power of ten between this unit and the SI unit. */
static int unit_power(CpUnit unit)
{
    static const int base[] = {0, -6, -6, 0, -6, -6, -12, -6, 0, -9};
    CpDimension dimension = CP_DIM_NONE;
    const CpQuantity one = {INT64_C(1), unit};
    int64_t scale = 0;
    int power = 0;
    if (!cp_unit_dimension(unit, &dimension)
        || !cp_quantity_canonical(&one, &scale)) {
        return 0;
    }
    while (scale >= 10) {
        scale /= 10;
        power++;
    }
    return power + base[dimension];
}

/* The exact value in SI units: an integer and a power of ten. */
static void put_quantity(Deck *d, const CpQuantity *q, bool negative)
{
    const bool minus = (bool)((q->value_micro < 0) != negative
                              && q->value_micro != 0);
    const uint64_t size = q->value_micro < 0
        ? (uint64_t)(-(q->value_micro + 1)) + 1U : (uint64_t)q->value_micro;
    const int power = unit_power(q->unit) - 6;
    d->bad = (bool)(d->bad || q->unit == CP_UNIT_NONE);
    cp_text_add(&d->text, minus ? " -" : " ");
    cp_text_uint(&d->text, (unsigned long long)size);
    if (size != 0U) {
        cp_text_char(&d->text, 'e');
        cp_text_add(&d->text, power < 0 ? "-" : "");
        cp_text_uint(&d->text,
                     (unsigned long long)(power < 0 ? -power : power));
    }
}

static void put_value(Deck *d, const CpBenchValue *v, bool negative)
{
    const CpQuantity *q = v->condition[0] == '\0' ? &v->value
        : cp_sim_setting(d->run, CP_SIM_SETTING_CONDITION, v->condition);
    if (q == NULL || !v->present) {
        d->bad = true;
        return;
    }
    put_quantity(d, q, negative);
}

static void put_name(Deck *d, const char *name, size_t index)
{
    cp_text_add(&d->text, name);
    cp_text_uint(&d->text, (unsigned long long)index);
}

/* Nodes */

static void node_name(CpText *text, const CpDeckCircuit *c, size_t net)
{
    if (net == c->ground) {
        cp_text_char(text, '0');
        return;
    }
    cp_text_char(text, 'n');
    cp_text_uint(text, (unsigned long long)net + 1ULL);
}

static void put_node(Deck *d, size_t net)
{
    cp_text_char(&d->text, ' ');
    node_name(&d->text, d->circuit, net);
}

/* Parts */

/* The value of a part in this run: its corner, or the nominal value. A resistor
 * of 0 ohm has 1 mohm, because ngspice cannot divide by zero. */
static void put_part_value(Deck *d, size_t index)
{
    static const CpQuantity smallest = {INT64_C(1000000), CP_UNIT_MOHM};
    const CpQuantity *q = cp_sim_setting(d->run, CP_SIM_SETTING_TOLERANCE,
                                         d->bench->parts[index].reference);
    q = q == NULL ? &d->circuit->parts[index].value : q;
    put_quantity(d, d->bench->parts[index].kind == CP_BENCH_RESISTOR
                        && q->value_micro == 0 ? &smallest : q, false);
}

/* The name comes from the model reader, not from the bench. */
static void put_model(Deck *d, const CpBenchPart *p)
{
    const int found = cp_spice_library_find(d->library, (size_t)p->model,
                                            p->model_name);
    if (found == CP_SPICE_NONE) {
        d->bad = true;
        return;
    }
    cp_text_char(&d->text, ' ');
    cp_text_add(&d->text, d->library->definitions[found].name);
}

static void put_part(Deck *d, size_t index)
{
    static const char *const names[] = {"r_p", "c_p", "l_p", "d_p", "q_p",
                                        "x_p"};
    const CpBenchPart *p = &d->bench->parts[index];
    const CpDeckPart *part = &d->circuit->parts[index];
    if (!part->used) {
        return;
    }
    put_name(d, names[p->kind], index);
    for (size_t i = 0U; i < part->net_count; ++i) {
        put_node(d, d->circuit->nets[part->first_net + i]);
    }
    if (p->kind <= CP_BENCH_INDUCTOR) {
        put_part_value(d, index);
    } else {
        put_model(d, p);
    }
    cp_text_char(&d->text, '\n');
}

/* Stimuli */

static const char *const element_names[] = {"v_s", "i_s", "r_s", "c_s"};

/* A pulse with a period that does not end in the simulation. Without a width,
 * it does not go back either. */
static void put_step(Deck *d, const CpBenchElement *e, bool negative)
{
    cp_text_add(&d->text, " pulse(");
    put_value(d, &e->from, negative);
    put_value(d, &e->value, negative);
    put_value(d, &e->delay, false);
    put_value(d, &e->rise, false);
    put_value(d, &e->rise, false);
    if (e->width.present) {
        put_value(d, &e->width, false);
    } else {
        cp_text_add(&d->text, " 1e12");
    }
    cp_text_add(&d->text, " 1e13 )");
}

/* A voltage source has its ends exchanged, so that a current that it delivers
 * is positive in the result file. */
static void put_element(Deck *d, const CpDeckEnds *ends, size_t index)
{
    const CpBenchElement *e = &d->test->elements[index];
    const bool swap = (bool)(e->kind == CP_BENCH_VOLTAGE_SOURCE);
    const bool source = (bool)(swap || e->kind == CP_BENCH_CURRENT_LOAD);
    put_name(d, element_names[e->kind], index);
    put_node(d, swap ? ends->minus[index] : ends->plus[index]);
    put_node(d, swap ? ends->plus[index] : ends->minus[index]);
    cp_text_add(&d->text, source ? " dc" : "");
    put_value(d, &e->value, swap);
    if (e->ac.present) {
        cp_text_add(&d->text, " ac");
        put_value(d, &e->ac, swap);
    }
    if (e->step) {
        put_step(d, e, swap);
    }
    cp_text_char(&d->text, '\n');
}

/* Analysis */

static void put_analysis(Deck *d)
{
    const CpBenchTest *t = d->test;
    if (t->analysis == CP_BENCH_OPERATING_POINT) {
        cp_text_add(&d->text, ".op\n");
        return;
    }
    if (t->analysis == CP_BENCH_AC) {
        cp_text_add(&d->text, ".ac dec ");
        cp_text_uint(&d->text, t->per_decade);
        put_value(d, &t->start, false);
        put_value(d, &t->stop, false);
    } else {
        cp_text_add(&d->text, ".tran");
        put_value(d, &t->step, false);
        put_value(d, &t->stop, false);
        cp_text_add(&d->text, " 0");
        put_value(d, &t->step, false);
    }
    cp_text_char(&d->text, '\n');
}

static bool make_names(const CpDeckCircuit *circuit, const CpBenchTest *test,
                       const CpDeckEnds *ends, CpDeckNames *names)
{
    CpText plus;
    CpText minus;
    cp_text_init(&plus, names->plus, sizeof names->plus);
    cp_text_init(&minus, names->minus, sizeof names->minus);
    names->has_minus = false;
    if (test->measure.current) {
        cp_text_add(&plus, "i(v_s");
        cp_text_uint(&plus, (unsigned long long)test->measure.source);
        cp_text_char(&plus, ')');
        return (bool)!plus.failed;
    }
    cp_text_add(&plus, "v(");
    node_name(&plus, circuit, ends->measure_plus);
    cp_text_char(&plus, ')');
    if (ends->measure_minus != circuit->ground) {
        names->has_minus = true;
        cp_text_add(&minus, "v(");
        node_name(&minus, circuit, ends->measure_minus);
        cp_text_char(&minus, ')');
    }
    return (bool)(!plus.failed && !minus.failed);
}

static const CpDeckEnds *find_ends(const CpBench *bench,
                                   const CpDeckCircuit *circuit,
                                   const CpBenchTest *test)
{
    for (size_t i = 0U; i < bench->test_count; ++i) {
        if (&bench->tests[i] == test) {
            return &circuit->ends[i];
        }
    }
    return NULL;
}

bool cp_deck_names(const CpBench *bench, const CpDeckCircuit *circuit,
                   const CpBenchTest *test, CpDeckNames *names,
                   CpError *error)
{
    if (bench == NULL || circuit == NULL || names == NULL || error == NULL) {
        return false;
    }
    const CpDeckEnds *ends = find_ends(bench, circuit, test);
    return (bool)((ends != NULL && make_names(circuit, test, ends, names))
                  || fail(error, "invalid_measurement",
                          "The measurement of a test cannot be named."));
}

/* Deck */

static void put_temperature(Deck *d)
{
    cp_text_add(&d->text, ".temp");
    if (d->test->temperature.present) {
        put_value(d, &d->test->temperature, false);
    } else {
        cp_text_add(&d->text, " 27");
    }
    cp_text_char(&d->text, '\n');
}

static void put_deck(Deck *d, const CpDeckEnds *ends, const CpDeckNames *names)
{
    cp_text_add(&d->text, "copperline circuit simulation\n"
        ".options reltol=1e-4 abstol=1e-12 vntol=1e-6\n");
    put_temperature(d);
    for (size_t i = 0U; i < d->bench->part_count; ++i) {
        put_part(d, i);
    }
    for (size_t i = 0U; i < d->test->element_count; ++i) {
        put_element(d, ends, i);
    }
    cp_text_add(&d->text, d->library->text);
    cp_text_add(&d->text, ".save ");
    cp_text_add(&d->text, names->plus);
    cp_text_add(&d->text, names->has_minus ? " " : "");
    cp_text_add(&d->text, names->has_minus ? names->minus : "");
    cp_text_char(&d->text, '\n');
    put_analysis(d);
    cp_text_add(&d->text, ".end\n");
}

bool cp_deck_write(const CpBench *bench, const CpDeckCircuit *circuit,
                   const CpSpiceLibrary *library, const CpBenchTest *test,
                   const CpSimRun *run, char *out, size_t cap, size_t *length,
                   CpError *error)
{
    CpDeckNames names;
    if (bench == NULL || circuit == NULL || library == NULL || test == NULL
        || run == NULL || out == NULL || length == NULL || error == NULL) {
        return false;
    }
    if (circuit->problem[0] != '\0') {
        return fail(error, "missing_model",
                    "The circuit has a part without a usable model.");
    }
    if (!cp_deck_names(bench, circuit, test, &names, error)) {
        return false;
    }
    Deck d = {bench, circuit, library, test, run, {NULL, 0U, 0U, false}, false};
    cp_text_init(&d.text, out, cap);
    put_deck(&d, find_ends(bench, circuit, test), &names);
    if (d.bad) {
        return fail(error, "invalid_value",
                    "A test has a value that this run does not state.");
    }
    if (d.text.failed) {
        return fail(error, "limit_exceeded",
                    "The input of ngspice exceeds its documented size.");
    }
    *length = d.text.len;
    return true;
}
