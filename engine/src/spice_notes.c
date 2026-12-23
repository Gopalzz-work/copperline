#include "spice_deck.h"
#include "text.h"

/* The limits of the evidence that the bench, the netlist and the requirements
 * show together. A note does not change a result. */

enum { LIST_CAP = 112, LIST_ROOM = 14 };

/* Names with a comma between them. more is true if the text has no room for
 * another one. */
typedef struct {
    char text[LIST_CAP];
    bool more;
} List;

static void list_add(List *list, const char *name)
{
    static const char others[] = ", and others";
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
