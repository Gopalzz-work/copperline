#include "spice_deck.h"
#include "text.h"

/* The limits of the evidence that the bench, the netlist and the requirements
 * show together. A note does not change a result. */

enum {
    LIST_CAP = 112,
    LIST_ROOM = 14,
    /* The other notes of a report need the rest of its 32 places. */
    MAX_PIN_NOTES = 16,
    NET_TEXT = 60
};

static const char others[] = ", and others";

/* Names with a comma between them. more is true if the text has no room for
 * another one. */
typedef struct {
    char text[LIST_CAP];
    bool more;
} List;

static void list_add(List *list, const char *name)
{
    CpText text;
    char next[LIST_CAP];
    if (list->more) {
        return;
    }
    cp_text_init(&text, next, sizeof next - (size_t)LIST_ROOM);
    cp_text_add(&text, list->text);
    cp_text_add(&text, list->text[0] == '\0' ? "" : ", ");
    cp_text_add(&text, name);
    if (text.failed) {
        list->more = true;
        (void)cp_append(list->text, sizeof list->text, others);
        return;
    }
    (void)cp_copy(list->text, sizeof list->text, next);
}

/* One note names all items, because a report has each code one time. */
static bool list_note(CpSimReport *report, const char *code, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *message, const List *list)
{
    char full[CP_SIM_DETAIL_CAP];
    CpText text;
    if (list->text[0] == '\0') {
        return true;
    }
    cp_text_init(&text, full, sizeof full);
    cp_text_add(&text, message);
    cp_text_add(&text, list->text);
    cp_text_char(&text, '.');
    return (bool)(!text.failed && cp_sim_add_note(report, code, full));
}

/* A long name keeps its end, which has the name in the last sheet, or the name of
 * the file. */
static void put_end(CpText *text, const char *name)
{
    size_t length = 0U;
    size_t start = 0U;
    while (name[length] != '\0') {
        length++;
    }
    if (length > (size_t)NET_TEXT) {
        start = length - (size_t)NET_TEXT;
        cp_text_add(text, "...");
    }
    /* Do not start in a character of UTF-8. */
    while (((unsigned char)name[start] & 0xC0U) == 0x80U) {
        start++;
    }
    cp_text_add(text, &name[start]);
}

/* Pins */

typedef struct {
    const CpBench *bench;
    const CpSnapshot *s;
    CpDeckCircuit *circuit;
} View;

static const CpSnapPin *pin_of(const View *v, size_t part,
                               const CpBenchTerminal *t)
{
    const int found = cp_snap_find_pin(v->s, v->circuit->pin_order,
                                       v->circuit->parts[part].component,
                                       t->pin);
    return found < 0 ? NULL : &v->s->pins[found];
}

/* True if KiCad gives both pins the same function, or none. */
static bool same_function(const View *v, size_t part, // NOLINT(bugprone-easily-swappable-parameters)
                          const CpBenchTerminal *a, const CpBenchTerminal *c)
{
    char left[CP_ERROR_CAP];
    char right[CP_ERROR_CAP];
    const CpSnapPin *first = pin_of(v, part, a);
    const CpSnapPin *second = pin_of(v, part, c);
    return (bool)(first != NULL && second != NULL
        && cp_text_is(cp_deck_function(cp_snap_text(v->s, first->function),
                                       a->pin, left),
                      cp_deck_function(cp_snap_text(v->s, second->function),
                                       c->pin, right)));
}

/* True if a later pin of the part has this function and another terminal. */
static bool has_double(const View *v, size_t part, size_t pin) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBenchPart *p = &v->bench->parts[part];
    const CpBenchTerminal *t = &v->bench->terminals[p->first_terminal];
    for (size_t k = pin + 1U; k < p->terminal_count; ++k) {
        if (!cp_deck_same_name(t[pin].terminal, t[k].terminal)
            && same_function(v, part, &t[pin], &t[k])) {
            return true;
        }
    }
    return false;
}

/* The function of a pin is the only proof that the netlist has for the
 * terminal of the bench. */
static void add_ambiguous(const View *v, size_t part, List *list)
{
    const CpBenchPart *p = &v->bench->parts[part];
    for (size_t i = 0U; i < p->terminal_count; ++i) {
        if (has_double(v, part, i)) {
            list_add(list, p->reference);
            return;
        }
    }
}

/* The function and the terminal of a pin, for example 2 '-' = INN. */
static bool put_pin(const View *v, size_t part, const CpBenchTerminal *t,
                    char out[CP_SIM_DETAIL_CAP])
{
    char function[CP_ERROR_CAP];
    const CpSnapPin *pin = pin_of(v, part, t);
    CpText text;
    cp_text_init(&text, out, (size_t)CP_SIM_DETAIL_CAP);
    if (pin == NULL) {
        return false;
    }
    const char *name = cp_deck_function(cp_snap_text(v->s, pin->function),
                                        t->pin, function);
    cp_text_add(&text, t->pin);
    cp_text_add(&text, " '");
    cp_text_add(&text, name);
    cp_text_add(&text, "' = ");
    cp_text_add(&text, t->terminal[0] == '\0' ? "none" : t->terminal);
    return (bool)(text.failed || !cp_deck_same_name(name, t->terminal)
                  || name[0] == '\0');
}

/* The pins of a part whose function is not the name of their terminal, and how
 * many there are. A text without room for all of them says that there are more.
 * The ports of the report have the terminal of each pin. */
static size_t list_pins(const View *v, size_t part, // NOLINT(bugprone-easily-swappable-parameters)
                        char out[CP_SIM_DETAIL_CAP])
{
    const CpBenchPart *p = &v->bench->parts[part];
    char item[CP_SIM_DETAIL_CAP];
    CpText text;
    size_t count = 0U;
    cp_text_init(&text, out, (size_t)(CP_SIM_DETAIL_CAP - LIST_ROOM));
    cp_text_add(&text, "The function of these pins of ");
    cp_text_add(&text, p->reference);
    cp_text_add(&text, " is not the name of their terminal. Compare them with the datasheet: ");
    size_t used = text.len;
    for (size_t i = 0U; i < p->terminal_count; ++i) {
        if (!put_pin(v, part, &v->bench->terminals[p->first_terminal + i],
                     item)) {
            continue;
        }
        cp_text_add(&text, count == 0U ? "" : ", ");
        cp_text_add(&text, item);
        used = text.failed ? used : text.len;
        count++;
    }
    out[used] = '\0';
    (void)cp_append(out, (size_t)CP_SIM_DETAIL_CAP, text.failed ? others : "");
    (void)cp_append(out, (size_t)CP_SIM_DETAIL_CAP, ".");
    return count;
}

/* cp_sim_add_note keeps one note for each code. These notes have one code, and
 * one note for each part. */
static bool add_part_note(CpSimReport *report, const char *text)
{
    if (report->note_count >= (size_t)CP_SIM_MAX_NOTES) {
        return false;
    }
    CpSimNote *note = &report->notes[report->note_count];
    if (!cp_copy(note->code, sizeof note->code, "pin_names_differ")
        || !cp_copy(note->text, sizeof note->text, text)) {
        return false;
    }
    report->note_count++;
    return true;
}

/* Only a person can compare the function + with the terminal inp. */
static bool note_pin_names(const View *v, CpSimReport *report)
{
    char text[CP_SIM_DETAIL_CAP];
    List rest = {{0}, false};
    size_t notes = 0U;
    for (size_t i = 0U; i < v->bench->part_count; ++i) {
        if (!v->circuit->parts[i].used || list_pins(v, i, text) == 0U) {
            continue;
        }
        if (notes >= (size_t)MAX_PIN_NOTES) {
            list_add(&rest, v->bench->parts[i].reference);
        } else if (!add_part_note(report, text)) {
            return false;
        }
        notes++;
    }
    return list_note(report, "pin_names_not_listed",
        "The function of a pin of these parts is also not the name of its terminal. Compare them with the datasheet: ",
        &rest);
}

/* The part of each net: 0 for none, its index plus one, or several. */
static void find_owners(const View *v)
{
    CpDeckCircuit *c = v->circuit;
    for (size_t i = 0U; i < v->s->pin_count; ++i) {
        const CpSnapPin *pin = &v->s->pins[i];
        size_t *owner = &c->owner[pin->net];
        if (!v->s->components[pin->component].fitted) {
            continue;
        }
        *owner = *owner == 0U || *owner == pin->component + 1U
            ? pin->component + 1U : (size_t)CP_DECK_SEVERAL;
    }
}

static void add_open_pins(const View *v, size_t part, List *list)
{
    const CpBenchPart *p = &v->bench->parts[part];
    for (size_t i = 0U; i < p->terminal_count; ++i) {
        const CpBenchTerminal *t = &v->bench->terminals[p->first_terminal + i];
        const CpSnapPin *pin = pin_of(v, part, t);
        char name[CP_BENCH_REFERENCE_CAP + CP_BENCH_PIN_CAP];
        CpText text;
        if (t->terminal[0] != '\0' || pin == NULL
            || v->circuit->owner[pin->net] != (size_t)CP_DECK_SEVERAL) {
            continue;
        }
        cp_text_init(&text, name, sizeof name);
        cp_text_add(&text, p->reference);
        cp_text_char(&text, '.');
        cp_text_add(&text, t->pin);
        list_add(list, name);
    }
}

static bool in_bench(const View *v, size_t component)
{
    for (size_t i = 0U; i < v->bench->part_count; ++i) {
        if (v->circuit->parts[i].component == component) {
            return true;
        }
    }
    return false;
}

/* The parts on simulated nets that are not fitted and not in the bench. The
 * pins of one part are together in pin_order. */
static void add_unfitted(const View *v, List *list)
{
    size_t last = v->s->component_count;
    for (size_t i = 0U; i < v->s->pin_count; ++i) {
        const CpSnapPin *pin = &v->s->pins[v->circuit->pin_order[i]];
        const CpSnapComponent *c = &v->s->components[pin->component];
        if (pin->component != last && !c->fitted
            && v->circuit->touched[pin->net]
            && !in_bench(v, pin->component)) {
            last = pin->component;
            list_add(list, cp_snap_text(v->s, c->reference));
        }
    }
}

/* Many models have ic=0. The model reader refuses each other value. */
bool cp_deck_note_models(const CpBench *bench, const CpSpiceLibrary *library,
                         CpSimReport *report)
{
    List files = {{0}, false};
    size_t next = 0U;
    if (bench == NULL || library == NULL || report == NULL) {
        return false;
    }
    /* The definitions have the order of the files. */
    for (size_t i = 0U; i < library->definition_count; ++i) {
        const CpSpiceDefinition *d = &library->definitions[i];
        if (d->initial && d->file >= next && d->file < bench->model_count) {
            char name[LIST_CAP];
            CpText text;
            cp_text_init(&text, name, sizeof name);
            put_end(&text, bench->models[d->file].file);
            list_add(&files, name);
            next = d->file + 1U;
        }
    }
    return list_note(report, "initial_condition_unused",
        "These model files have initial conditions of 0. They have no effect, because each run starts from the operating point: ",
        &files);
}

bool cp_deck_note_pins(const CpBench *bench, const CpSnapshot *snapshot,
                       CpDeckCircuit *circuit, CpSimReport *report)
{
    List ambiguous = {{0}, false};
    const View v = {bench, snapshot, circuit};
    List open = {{0}, false};
    List unfitted = {{0}, false};
    if (bench == NULL || snapshot == NULL || circuit == NULL
        || report == NULL) {
        return false;
    }
    find_owners(&v);
    for (size_t i = 0U; i < bench->part_count; ++i) {
        if (circuit->parts[i].used && bench->parts[i].terminal_count > 0U) {
            add_ambiguous(&v, i, &ambiguous);
            add_open_pins(&v, i, &open);
        }
    }
    add_unfitted(&v, &unfitted);
    return (bool)(list_note(report, "ambiguous_pins",
            "KiCad gives the same function, or none, to pins with different terminals. The netlist cannot show if the bench exchanges them: ",
            &ambiguous)
        && note_pin_names(&v, report)
        && list_note(report, "open_pins",
            "The bench gives no terminal of the model for these pins, and another fitted part is on their nets: ",
            &open)
        && list_note(report, "not_fitted",
            "These parts are on simulated nets, but they are not fitted and the bench does not state them: ",
            &unfitted));
}

/* Requirements */

static bool has_load_mode(const CpOperatingCase *point)
{
    for (size_t i = 0U; i < point->condition_count; ++i) {
        if (point->conditions[i].kind == CP_CONDITION_LOAD_MODE) {
            return true;
        }
    }
    return false;
}

static void list_untoleranced(const CpBench *bench,
                              const CpDeckCircuit *circuit, List *list)
{
    for (size_t i = 0U; i < bench->part_count; ++i) {
        const CpBenchPart *p = &bench->parts[i];
        if (circuit->parts[i].used && p->kind <= CP_BENCH_INDUCTOR
            && !p->has_tolerance) {
            list_add(list, p->reference);
        }
    }
}

bool cp_deck_note_requirements(const CpBench *bench, // NOLINT(bugprone-easily-swappable-parameters)
                               const CpDeckCircuit *circuit,
                               const CpRequirementSet *set,
                               CpSimReport *report)
{
    List modes = {{0}, false};
    List parts = {{0}, false};
    bool corners = false;
    if (bench == NULL || circuit == NULL || set == NULL || report == NULL) {
        return false;
    }
    for (size_t i = 0U; i < bench->test_count; ++i) {
        const CpBenchTest *t = &bench->tests[i];
        const CpRequirement *r = cp_bench_requirement(set, t->requirement);
        bool mode = false;
        for (size_t k = 0U; r != NULL && k < r->case_count; ++k) {
            const bool covered = cp_bench_covers(t, &r->cases[k]);
            mode = (bool)(mode || (covered && has_load_mode(&r->cases[k])));
            corners = (bool)(corners || (covered
                && r->cases[k].point != CP_OPERATING_NOMINAL));
        }
        if (mode) {
            list_add(&modes, t->id);
        }
    }
    if (corners) {
        list_untoleranced(bench, circuit, &parts);
    }
    return (bool)(list_note(report, "load_mode_not_simulated",
            "A condition of the requirement is a load mode. Copperline cannot apply it: the bench must model it. Tests: ",
            &modes)
        && list_note(report, "tolerance_not_stated",
            "The bench states no tolerance for these parts, so each corner uses their nominal values: ",
            &parts));
}

/* Measurement */

static void put_net(CpText *text, const CpSnapshot *s, size_t net)
{
    put_end(text, cp_snap_text(s, s->nets[net].name));
}

bool cp_deck_measured(const CpBench *bench, const CpSnapshot *snapshot,
                      const CpDeckCircuit *circuit, size_t test,
                      char out[CP_SIM_DETAIL_CAP])
{
    CpText text;
    if (bench == NULL || snapshot == NULL || circuit == NULL || out == NULL
        || test >= bench->test_count) {
        return false;
    }
    const CpBenchTest *t = &bench->tests[test];
    const CpDeckEnds *ends = &circuit->ends[test];
    cp_text_init(&text, out, (size_t)CP_SIM_DETAIL_CAP);
    cp_text_add(&text, cp_bench_function_name(t->measure.function));
    if (t->measure.current) {
        cp_text_add(&text, " of the current that ");
        cp_text_add(&text, t->elements[t->measure.source].name);
        cp_text_add(&text, " delivers at ");
        put_net(&text, snapshot, ends->measure_plus);
    } else {
        cp_text_add(&text, " of the voltage from ");
        put_net(&text, snapshot, ends->measure_plus);
        cp_text_add(&text, " to ");
        put_net(&text, snapshot, ends->measure_minus);
    }
    cp_text_add(&text, ". The ground is ");
    put_net(&text, snapshot, circuit->ground);
    cp_text_char(&text, '.');
    return (bool)!text.failed;
}
