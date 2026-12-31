#include "index_sort.h"
#include "schem_values.h"
#include "spice_deck.h"
#include "text.h"

/* Bind the parts of a bench to the netlist of KiCad. The physical pin decides,
 * never the order of a list. */

enum { MAX_FIXED_TERMINALS = 3, LARGE_FIXED = 1000000, NAMES_CAP = 72 };

typedef struct {
    const CpBench *bench;
    const CpSnapshot *s;
    const CpSpiceLibrary *library;
    CpDeckCircuit *circuit;
    CpSimReport *report;
    CpError *error;
} Binder;

typedef struct {
    const char *one;
    const char *two;
    const char *three;
    const char *four;
} Words;

static bool put_words(char *out, size_t cap, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                      const Words *words)
{
    CpText text;
    cp_text_init(&text, out, cap);
    cp_text_add(&text, subject);
    cp_text_add(&text, words->one);
    cp_text_add(&text, words->two);
    cp_text_add(&text, words->three);
    cp_text_add(&text, words->four);
    return (bool)!text.failed;
}

/* The bench does not agree with the design. */
static bool fail(const Binder *b, const char *reason, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                 const Words *words)
{
    char message[CP_ERROR_CAP];
    if (b->error->status == CP_STATUS_OK) {
        cp_error_set(b->error, CP_STATUS_INPUT, "invalid_input", reason,
            put_words(message, sizeof message, subject, words)
                ? message : "A part of the bench does not agree with the design.",
            "Compare the bench with the schematic and the model, correct the bench, and run the command again.");
    }
    return false;
}

static bool limit(const Binder *b, const char *subject)
{
    static const Words words = {
        ": The circuit exceeds a documented budget of the simulation.", "", "",
        ""};
    return fail(b, "limit_exceeded", subject, &words);
}

/* A part has no usable model. The first problem stays. */
static void block(const Binder *b, CpSimReason reason, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                  const Words *words)
{
    CpDeckCircuit *c = b->circuit;
    if (c->problem[0] == '\0') {
        c->reason = reason;
        if (!put_words(c->problem, sizeof c->problem, subject, words)) {
            (void)put_words(c->problem, sizeof c->problem, subject,
                &(Words){" has no usable model.", "", "", ""});
        }
    }
}

/* Identity */

static int find_reference(const CpSnapshot *s, const char *reference)
{
    for (size_t i = 0U; i < s->component_count; ++i) {
        if (cp_text_is(cp_snap_text(s, s->components[i].reference),
                       reference)) {
            return (int)i;
        }
    }
    return CP_SNAP_NONE;
}

static bool has_unit(const CpSnapComponent *component, size_t unit)
{
    return (bool)(unit >= component->units.start
                  && unit - component->units.start < component->units.count);
}

/* The path decides which symbol a reference of the bench is. */
static bool find_component(const Binder *b, const CpBenchPart *p, size_t *out)
{
    const CpSnapshot *s = b->s;
    const int found = find_reference(s, p->reference);
    if (found < 0) {
        return fail(b, "unknown_part", p->reference, &(Words){
            ": The design has no part with this reference.", "", "", ""});
    }
    const CpSnapComponent *component = &s->components[found];
    const int unit = cp_snap_find_unit(s, b->circuit->unit_order, p->path);
    if (unit < 0 || !has_unit(component, (size_t)unit)) {
        const char *actual = component->units.count == 0U ? "unknown"
            : cp_snap_text(s, s->units[component->units.start].path);
        return fail(b, "other_part", p->reference, &(Words){
            ": This reference belongs to another symbol than the bench states. Its path in the design is ",
            actual, ".", ""});
    }
    *out = (size_t)found;
    return true;
}

/* Pins */

/* The position in pin_order of the first pin of a component. */
static size_t first_pin(const Binder *b, size_t component)
{
    size_t low = 0U;
    size_t high = b->s->pin_count;
    while (low < high) {
        const size_t middle = low + (high - low) / 2U;
        if (b->s->pins[b->circuit->pin_order[middle]].component < component) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low;
}

static const CpSnapPin *pin_at(const Binder *b, size_t component, // NOLINT(bugprone-easily-swappable-parameters)
                               size_t place)
{
    if (place >= b->s->pin_count) {
        return NULL;
    }
    const CpSnapPin *pin = &b->s->pins[b->circuit->pin_order[place]];
    return pin->component == component ? pin : NULL;
}

/* KiCad writes the name of a pin, and in some releases also _ and the number.
 * A pin without a name can have only the number. */
static bool same_function(const char *stated, const char *found, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *number)
{
    size_t i = 0U;
    while (stated[i] != '\0' && stated[i] == found[i]) {
        i++;
    }
    if (stated[i] != '\0') {
        return false;
    }
    return (bool)(found[i] == '\0'
                  || (found[i] == '_' && cp_text_is(&found[i + 1U], number))
                  || (i == 0U && cp_text_is(found, "~")));
}

const char *cp_deck_function(const char *found, const char *number, // NOLINT(bugprone-easily-swappable-parameters)
                             char out[CP_ERROR_CAP])
{
    size_t length = 0U;
    size_t tail = 0U;
    if (!cp_copy(out, (size_t)CP_ERROR_CAP, cp_text_is(found, "~") ? ""
                                                                   : found)) {
        return found;
    }
    while (out[length] != '\0') {
        length++;
    }
    while (number[tail] != '\0') {
        tail++;
    }
    if (length > tail && out[length - tail - 1U] == '_'
        && cp_text_is(&out[length - tail], number)) {
        out[length - tail - 1U] = '\0';
    }
    return out;
}

static bool add_net(const Binder *b, CpDeckPart *part, size_t net,
                    const char *reference)
{
    CpDeckCircuit *c = b->circuit;
    if (c->net_count >= (size_t)CP_DECK_MAX_NODES) {
        return limit(b, reference);
    }
    c->nets[c->net_count] = net;
    c->net_count++;
    part->net_count++;
    c->simulated[net] = true;
    c->touched[net] = (bool)(net != c->ground);
    return true;
}

/* Ports */

static void put_node(CpText *text, const CpDeckCircuit *c, size_t net)
{
    if (net == c->ground) {
        cp_text_char(text, '0');
        return;
    }
    cp_text_char(text, 'n');
    cp_text_uint(text, (unsigned long long)net + 1ULL);
}

/* The kind and the nominal value of a part, as Copperline read it. */
static void put_kind(const Binder *b, size_t index, CpText *text)
{
    static const char *const kinds[] = {"resistor", "capacitor", "inductor"};
    char value[NAMES_CAP];
    cp_text_add(text, kinds[b->bench->parts[index].kind]);
    if (b->circuit->parts[index].has_value
        && cp_quantity_format(&b->circuit->parts[index].value, value,
                              sizeof value)) {
        cp_text_char(text, ' ');
        cp_text_add(text, value);
    }
}

/* One pin of a part, with the element and the node of the ngspice input. */
static bool add_port(const Binder *b, size_t index, const CpSnapPin *pin,
                     const char *terminal)
{
    static const char *const elements[] = {"r", "c", "l", "d", "q", "x"};
    const CpBenchPart *p = &b->bench->parts[index];
    CpSimPort port;
    CpText text;
    cp_zero_bytes(&port, sizeof port);
    cp_text_init(&text, port.model, sizeof port.model);
    if (p->kind <= CP_BENCH_INDUCTOR) {
        put_kind(b, index, &text);
    } else {
        cp_text_add(&text, b->bench->models[p->model].id);
        cp_text_char(&text, ':');
        cp_text_add(&text, p->model_name);
    }
    cp_text_add(&text, " (");
    cp_text_add(&text, elements[p->kind]);
    cp_text_add(&text, "_p");
    cp_text_uint(&text, (unsigned long long)index);
    cp_text_char(&text, ')');
    CpText variable;
    cp_text_init(&variable, port.variable, sizeof port.variable);
    cp_text_add(&variable, terminal);
    cp_text_add(&variable, " (");
    put_node(&variable, b->circuit, pin->net);
    cp_text_char(&variable, ')');
    const char *number = cp_snap_text(b->s, pin->number);
    (void)cp_copy(port.name, sizeof port.name, p->reference);
    if (!put_words(port.pins, sizeof port.pins, p->reference,
                   &(Words){".", number, "", ""})) {
        return limit(b, p->reference);
    }
    if (!cp_copy(port.net, sizeof port.net,
                 cp_snap_text(b->s, b->s->nets[pin->net].name))) {
        (void)cp_copy(port.net, sizeof port.net, "(long name)");
    }
    return (bool)(!text.failed && !variable.failed
                  && cp_sim_add_port(b->report, &port)
                  ? true : limit(b, p->reference));
}

/* Values */

static const CpUnit resistor_units[] = {CP_UNIT_MEGOHM, CP_UNIT_KOHM,
                                        CP_UNIT_OHM, CP_UNIT_MOHM,
                                        CP_UNIT_UOHM};
static const CpUnit capacitor_units[] = {CP_UNIT_F, CP_UNIT_MF, CP_UNIT_UF,
                                         CP_UNIT_NF, CP_UNIT_PF};
static const CpUnit inductor_units[] = {CP_UNIT_H, CP_UNIT_MH, CP_UNIT_UH};

/* digits times ten to the power, if it is an exact 64-bit integer. */
static bool exact_integer(const CpAmount *a, int power, int64_t *out)
{
    int64_t value = 0;
    if (power < 0 || power > 18) {
        return false;
    }
    for (size_t i = 0U; i < a->count + (size_t)power; ++i) {
        const int digit = i < a->count ? a->digits[i] - '0' : 0;
        if (value > (INT64_MAX - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    *out = value;
    return true;
}

/* The largest unit in which the value is exact and at least one. A small value
 * has the smallest unit. The units differ by a factor of 1000. */
static bool amount_quantity(const CpAmount *a, const CpUnit *units,
                            size_t count, int first_power, // NOLINT(bugprone-easily-swappable-parameters)
                            CpQuantity *out)
{
    bool found = false;
    int64_t value = 0;
    for (size_t i = 0U; i < count; ++i) {
        const int power = a->exponent + 6 - first_power + 3 * (int)i;
        if (!exact_integer(a, power, &value)) {
            continue;
        }
        out->value_micro = value;
        out->unit = units[i];
        found = true;
        if (value >= INT64_C(1000000)) {
            return true;
        }
    }
    return found;
}

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

/* The character after the first number. */
static const char *after_number(const char *text)
{
    while (is_digit(text[0]) || text[0] == '.') {
        text++;
    }
    return text;
}

static size_t digit_count(const char *text)
{
    size_t count = 0U;
    while (is_digit(text[count])) {
        count++;
    }
    return count;
}

/* The bytes of the prefix after a number, or 0. The micro sign has two forms,
 * and the sign of a tolerance has the first byte of one of them. */
static size_t prefix_bytes(const char *next)
{
    if ((next[0] >= 'a' && next[0] <= 'z')
        || (next[0] >= 'A' && next[0] <= 'Z')) {
        return 1U;
    }
    return (next[0] == '\xC2' && next[1] == '\xB5')
        || (next[0] == '\xCE' && next[1] == '\xBC') ? 2U : 0U;
}

static bool has_prefix(const char *text)
{
    const char *next = after_number(text);
    return (bool)(prefix_bytes(next[0] == ' ' ? &next[1] : next) > 0U);
}

/* A capacitor of 100 is more probably one of 100 nF than one of 100 F. So the
 * value must have a prefix or a unit, and a value of 1 F or more a unit. 10MF
 * is not ten million farad. The same is true for an inductor. */
static bool is_certain(const char *text, const CpAmount *a)
{
    const int size = (int)a->count + a->exponent;
    return (bool)(a->unit != CP_AMOUNT_ANY ? size <= 4
                                           : has_prefix(text) && size <= 0);
}

/* The second number is a part of the first one, or a size: 1 000 is not 1,
 * 0402 is not 402, and 10k0402 is not 10.0402k. */
static bool is_one_number(const char *text)
{
    const char *next = after_number(text);
    const size_t prefix = prefix_bytes(next);
    if ((text[0] == '0' && is_digit(text[1]))
        || (prefix > 0U && digit_count(&next[prefix]) > 3U)) {
        return false;
    }
    if (next[0] != ' ' && next[0] != ',') {
        return true;
    }
    while (next[0] == ' ' || next[0] == ',') {
        next++;
    }
    return (bool)!is_digit(next[0]);
}

static size_t separator_bytes(const char *text)
{
    size_t at = 0U;
    while (text[at] == ' ' || text[at] == '/' || text[at] == ',') {
        at++;
    }
    return at;
}

/* The bytes of the sign of a tolerance and of one space after it, or 0. */
static size_t sign_bytes(const char *text)
{
    size_t at = 0U;
    if ((text[0] == '\xC2' && text[1] == '\xB1')
        || (text[0] == '+' && text[1] == '-')) {
        at = 2U;
    } else if (text[0] == '+' && text[1] == '/' && text[2] == '-') {
        at = 3U;
    }
    return at > 0U && text[at] == ' ' ? at + 1U : at;
}

/* A power is not the first rating, because 1 / 4 W is one number. */
static bool has_only_ratings(const char *text)
{
    for (unsigned i = 0U; i < 4U; ++i) {
        CpAmount rating;
        size_t rest = 0U;
        text += separator_bytes(text);
        if (text[0] == '\0') {
            return true;
        }
        text += sign_bytes(text);
        if (!cp_amount_from_text(text, &rating, &rest)
            || (rating.unit != CP_AMOUNT_VOLT
                && rating.unit != CP_AMOUNT_PERCENT
                && (rating.unit != CP_AMOUNT_WATT || i == 0U))) {
            return false;
        }
        text += rest;
    }
    return (bool)(text[0] == '\0');
}

/* A number without a prefix and a unit can have them later in the text, as in
 * 10 +-5% kohm. So its value is that of the number alone, and only ratings may
 * follow it. 1/50 V is not 0.02. */
static bool is_bare_value(const char *text, const CpAmount *a)
{
    char number[CP_NAME_CAP];
    const char *end = after_number(text);
    const size_t length = (size_t)(end - text);
    CpAmount alone;
    size_t rest = 0U;
    if (length >= sizeof number) {
        return false;
    }
    for (size_t i = 0U; i < length; ++i) {
        number[i] = text[i];
    }
    number[length] = '\0';
    return (bool)(cp_amount_from_text(number, &alone, &rest)
                  && cp_amount_same(&alone, a) && has_only_ratings(end));
}

/* A value such as 100n without a unit is probably that of a capacitor. */
static bool is_resistance(const CpAmount *a)
{
    return (bool)(a->unit != CP_AMOUNT_ANY || a->count == 0U
                  || (int)a->count + a->exponent > -3);
}

static bool take_amount(const CpBenchPart *p, const CpAmount *a,
                        CpQuantity *out)
{
    if (p->kind == CP_BENCH_RESISTOR) {
        return (bool)((a->unit == CP_AMOUNT_ANY || a->unit == CP_AMOUNT_OHM)
                      && amount_quantity(a, resistor_units, 5U, 6, out));
    }
    if (p->kind == CP_BENCH_CAPACITOR) {
        return (bool)((a->unit == CP_AMOUNT_ANY || a->unit == CP_AMOUNT_FARAD)
                      && a->count > 0U
                      && amount_quantity(a, capacitor_units, 5U, 0, out));
    }
    return (bool)((a->unit == CP_AMOUNT_ANY || a->unit == CP_AMOUNT_HENRY)
                  && a->count > 0U
                  && amount_quantity(a, inductor_units, 3U, 0, out));
}

/* Read the value of the symbol. Return NULL, or the problem. The text after an
 * amount with a prefix or a unit is a comment. */
static const char *read_value(const CpBenchPart *p, const char *text,
                              CpQuantity *out)
{
    CpAmount a;
    size_t rest = 0U;
    if (!cp_amount_from_text(text, &a, &rest) || !is_one_number(text)
        || !take_amount(p, &a, out)
        || (a.unit == CP_AMOUNT_ANY && !has_prefix(text)
            && !is_bare_value(text, &a))) {
        return " has a value that is not a value of this kind of part: ";
    }
    if (p->kind == CP_BENCH_RESISTOR) {
        return is_resistance(&a) ? NULL
            : " has a value below 1 mohm without the unit ohm. The value is: ";
    }
    return is_certain(text, &a) ? NULL
        : " has a value without a sufficient unit. Write it with its unit, for example 100nF. The value is: ";
}

/* Parts */

static bool bind_passive(const Binder *b, size_t index)
{
    CpDeckPart *part = &b->circuit->parts[index];
    const CpBenchPart *p = &b->bench->parts[index];
    const size_t start = first_pin(b, part->component);
    const char *text = cp_snap_text(b->s,
                                    b->s->components[part->component].value);
    const char *problem = read_value(p, text, &part->value);
    size_t count = 0U;
    part->has_value = (bool)(problem == NULL);
    for (const CpSnapPin *pin = pin_at(b, part->component, start); pin != NULL;
         pin = pin_at(b, part->component, start + count)) {
        if (!add_net(b, part, pin->net, p->reference)
            || !add_port(b, index, pin, cp_snap_text(b->s, pin->number))) {
            return false;
        }
        count++;
    }
    if (count != 2U) {
        block(b, CP_SIM_REASON_UNSUPPORTED, p->reference, &(Words){
            " does not have two pins. Use a subcircuit for it.", "", "", ""});
    }
    if (problem != NULL) {
        block(b, CP_SIM_REASON_UNSUPPORTED, p->reference,
              &(Words){problem, text, "", ""});
        return true;
    }
    if (p->kind == CP_BENCH_RESISTOR && part->value.value_micro == 0) {
        return (bool)(cp_sim_add_note(b->report, "zero_resistance",
                          "A resistor of 0 ohm has 1 mohm in the simulation.")
                      || limit(b, p->reference));
    }
    return true;
}

static int lower(char c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

bool cp_deck_same_name(const char *left, const char *right)
{
    size_t i = 0U;
    while (left[i] != '\0' && lower(left[i]) == lower(right[i])) {
        i++;
    }
    return (bool)(left[i] == '\0' && right[i] == '\0');
}

/* The terminals of the model in the order in which ngspice reads them. */
typedef struct {
    const char *names[MAX_FIXED_TERMINALS];
    const CpSpiceLibrary *library;
    size_t first;
    size_t count;
} Terminals;

static const char *terminal_name(const Terminals *t, size_t index)
{
    return t->library != NULL ? t->library->terminals[t->first + index]
                              : t->names[index];
}

static bool type_fits(CpBenchKind kind, CpSpiceType type)
{
    if (kind == CP_BENCH_DIODE) {
        return (bool)(type == CP_SPICE_DIODE);
    }
    if (kind == CP_BENCH_BJT) {
        return (bool)(type == CP_SPICE_NPN || type == CP_SPICE_PNP);
    }
    return (bool)(type == CP_SPICE_SUBCIRCUIT);
}

static bool find_terminals(const Binder *b, const CpBenchPart *p,
                           Terminals *out)
{
    static const Terminals diode = {{"A", "K", NULL}, NULL, 0U, 2U};
    static const Terminals bjt = {{"C", "B", "E"}, NULL, 0U, 3U};
    const char *file = b->bench->models[p->model].file;
    const int found = cp_spice_library_find(b->library, (size_t)p->model,
                                            p->model_name);
    if (found == CP_SPICE_NONE) {
        block(b, CP_SIM_REASON_MISSING_MODEL, p->reference, &(Words){
            " has no model: ", file, " does not define ", p->model_name});
        return false;
    }
    const CpSpiceDefinition *d = &b->library->definitions[found];
    if (!type_fits(p->kind, d->type)) {
        block(b, CP_SIM_REASON_UNSUPPORTED, p->reference, &(Words){
            " has a model of another kind: ", p->model_name, " in ", file});
        return false;
    }
    *out = p->kind == CP_BENCH_DIODE ? diode : bjt;
    if (p->kind == CP_BENCH_SUBCIRCUIT) {
        out->library = b->library;
        out->first = d->first_terminal;
        out->count = d->terminal_count;
    }
    return true;
}

/* Each physical pin of the part is in the bench, with the function that KiCad
 * gives. This says nothing about the terminal of the pin. */
static bool check_pins(const Binder *b, const CpBenchPart *p, size_t component)
{
    char shown[CP_ERROR_CAP];
    size_t count = 0U;
    for (size_t i = 0U; i < p->terminal_count; ++i) {
        const CpBenchTerminal *t = &b->bench->terminals[p->first_terminal + i];
        const int found = cp_snap_find_pin(b->s, b->circuit->pin_order,
                                           component, t->pin);
        if (found < 0) {
            return fail(b, "unknown_pin", p->reference, &(Words){
                ": The part has no pin ", t->pin, " in the design.", ""});
        }
        const char *function = cp_snap_text(b->s, b->s->pins[found].function);
        if (!same_function(t->function, function, t->pin)) {
            return fail(b, "other_function", p->reference, &(Words){
                ": KiCad gives another function for the pin ", t->pin, ": ",
                cp_deck_function(function, t->pin, shown)});
        }
    }
    const size_t start = first_pin(b, component);
    for (const CpSnapPin *pin = pin_at(b, component, start); pin != NULL;
         pin = pin_at(b, component, start + count)) {
        const char *number = cp_snap_text(b->s, pin->number);
        bool stated = false;
        for (size_t i = 0U; i < p->terminal_count && !stated; ++i) {
            stated = cp_text_is(b->bench->terminals[p->first_terminal + i].pin,
                                number);
        }
        if (!stated) {
            return fail(b, "unbound_pin", p->reference, &(Words){
                ": The bench does not state the pin ", number, ".", ""});
        }
        count++;
    }
    return true;
}

static bool check_names(const Binder *b, const CpBenchPart *p,
                        const Terminals *terminals)
{
    for (size_t i = 0U; i < p->terminal_count; ++i) {
        const CpBenchTerminal *t = &b->bench->terminals[p->first_terminal + i];
        bool known = (bool)(t->terminal[0] == '\0');
        for (size_t k = 0U; k < terminals->count && !known; ++k) {
            known = cp_deck_same_name(t->terminal, terminal_name(terminals, k));
        }
        if (!known) {
            return fail(b, "unknown_terminal", p->reference, &(Words){
                ": The model has no terminal ", t->terminal, ".", ""});
        }
    }
    return true;
}

/* The terminal of the model with this name, if it is not the stated one. */
static const char *other_terminal(const Terminals *terminals, // NOLINT(bugprone-easily-swappable-parameters)
                                  const char *name, const char *stated)
{
    for (size_t i = 0U; i < terminals->count; ++i) {
        const char *other = terminal_name(terminals, i);
        if (cp_deck_same_name(name, other)
            && !cp_deck_same_name(stated, other)) {
            return other;
        }
    }
    return NULL;
}

/* The function of a pin of the part, without the number that KiCad adds. */
static const char *function_of(const Binder *b, size_t component, // NOLINT(bugprone-easily-swappable-parameters)
                               const char *pin, char out[CP_ERROR_CAP])
{
    const int found = cp_snap_find_pin(b->s, b->circuit->pin_order, component,
                                       pin);
    return found < 0 ? "" : cp_deck_function(
        cp_snap_text(b->s, b->s->pins[found].function), pin, out);
}

/* True if another pin of the part has this function and this terminal. */
static bool has_twin(const Binder *b, const CpBenchPart *p, size_t component, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *name)
{
    char function[CP_ERROR_CAP];
    for (size_t i = 0U; i < p->terminal_count; ++i) {
        const CpBenchTerminal *t = &b->bench->terminals[p->first_terminal + i];
        if (cp_deck_same_name(t->terminal, name)
            && cp_deck_same_name(function_of(b, component, t->pin, function),
                                 name)) {
            return true;
        }
    }
    return false;
}

/* A pin with the function K must not have the terminal A of a diode, and it
 * must not be without a terminal. So no other pin can have the terminal K,
 * except with K itself on one net. Two pins with the function OUT, for example
 * of two units, are equal in the netlist, and the bench selects one. */
static bool check_functions(const Binder *b, const CpBenchPart *p,
                            size_t component, const Terminals *terminals)
{
    char function[CP_ERROR_CAP];
    for (size_t i = 0U; i < p->terminal_count; ++i) {
        const CpBenchTerminal *t = &b->bench->terminals[p->first_terminal + i];
        const char *name = function_of(b, component, t->pin, function);
        const char *other = other_terminal(terminals, name, t->terminal);
        if (other == NULL
            || (t->terminal[0] == '\0' && has_twin(b, p, component, other))) {
            continue;
        }
        return fail(b, "wrong_terminal", p->reference, &(Words){
            ": The function of the pin ", t->pin,
            t->terminal[0] == '\0'
                ? " is the name of a terminal of the model, but the bench gives it none: "
                : " is the name of another terminal of the model: ", other});
    }
    return true;
}

/* A pin without a terminal has no net in the simulation. The other parts on
 * its net are a part of the design, so the bench must state them. */
static void touch_open_pins(const Binder *b, const CpBenchPart *p,
                            size_t component)
{
    CpDeckCircuit *c = b->circuit;
    for (size_t i = 0U; i < p->terminal_count; ++i) {
        const CpBenchTerminal *t = &b->bench->terminals[p->first_terminal + i];
        const int found = cp_snap_find_pin(b->s, c->pin_order, component,
                                           t->pin);
        if (found >= 0 && t->terminal[0] == '\0') {
            const size_t net = b->s->pins[found].net;
            c->touched[net] = (bool)(net != c->ground);
        }
    }
}

/* All pins of one terminal of the model must be on one net. */
static bool bind_terminal(const Binder *b, size_t index, const char *name)
{
    const CpBenchPart *p = &b->bench->parts[index];
    CpDeckPart *part = &b->circuit->parts[index];
    const CpSnapPin *first = NULL;
    for (size_t i = 0U; i < p->terminal_count; ++i) {
        const CpBenchTerminal *t = &b->bench->terminals[p->first_terminal + i];
        if (!cp_deck_same_name(t->terminal, name)) {
            continue;
        }
        const int found = cp_snap_find_pin(b->s, b->circuit->pin_order,
                                           part->component, t->pin);
        if (found < 0) {
            return false;
        }
        const CpSnapPin *pin = &b->s->pins[found];
        if (first != NULL && first->net != pin->net) {
            return fail(b, "terminal_conflict", p->reference, &(Words){
                ": The pins of the terminal ", name, " are on different nets.",
                ""});
        }
        first = pin;
        if (!add_port(b, index, pin, name)) {
            return false;
        }
    }
    if (first == NULL) {
        return fail(b, "missing_terminal", p->reference, &(Words){
            ": No pin has the terminal ", name, " of the model.", ""});
    }
    return add_net(b, part, first->net, p->reference);
}

static bool bind_model(const Binder *b, size_t index)
{
    const CpBenchPart *p = &b->bench->parts[index];
    CpDeckPart *part = &b->circuit->parts[index];
    Terminals terminals;
    if (!check_pins(b, p, part->component)) {
        return false;
    }
    if (!find_terminals(b, p, &terminals)) {
        return (bool)(b->error->status == CP_STATUS_OK);
    }
    if (!check_names(b, p, &terminals)
        || !check_functions(b, p, part->component, &terminals)) {
        return false;
    }
    touch_open_pins(b, p, part->component);
    for (size_t i = 0U; i < terminals.count; ++i) {
        if (!bind_terminal(b, index, terminal_name(&terminals, i))) {
            return false;
        }
    }
    return true;
}

static bool bind_part(const Binder *b, size_t index)
{
    const CpBenchPart *p = &b->bench->parts[index];
    CpDeckPart *part = &b->circuit->parts[index];
    part->first_net = b->circuit->net_count;
    part->used = (bool)(p->kind != CP_BENCH_OMITTED
                        && b->s->components[part->component].fitted);
    if (!part->used) {
        return true;
    }
    return p->kind <= CP_BENCH_INDUCTOR ? bind_passive(b, index)
                                        : bind_model(b, index);
}

/* Connections of the tests */

static bool point_net(const Binder *b, const CpBenchPoint *point, size_t *net)
{
    if (point->ground) {
        *net = b->circuit->ground;
        return true;
    }
    const CpDeckPart *part = &b->circuit->parts[point->part];
    const int found = cp_snap_find_pin(b->s, b->circuit->pin_order,
                                       part->component, point->pin);
    if (found < 0) {
        return fail(b, "unknown_pin",
            b->bench->parts[point->part].reference, &(Words){
            ": The part has no pin ", point->pin, " in the design.", ""});
    }
    *net = b->s->pins[found].net;
    return true;
}

typedef struct {
    size_t *plus;
    size_t *minus;
} Ends;

/* A stimulus or a measurement on another net says nothing about the circuit.
 * With a part without a model, no test runs, and the nets are not complete. */
static bool is_connected(const Binder *b, size_t net)
{
    return (bool)(b->circuit->simulated[net]
                  || b->circuit->problem[0] != '\0');
}

/* Without a part on it, the ground is not a reference of the circuit. */
static bool check_ground(const Binder *b)
{
    const size_t net = b->circuit->ground;
    return is_connected(b, net) ? true
        : fail(b, "unconnected_ground", "The ground", &(Words){
            ": No terminal of a simulated part is on this net: ",
            cp_snap_text(b->s, b->s->nets[net].name), "", ""});
}

static bool take_ends(const Binder *b, const char *owner, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *reason,
                      const CpBenchPoint *plus, const CpBenchPoint *minus,
                      const Ends *out)
{
    if (!point_net(b, plus, out->plus) || !point_net(b, minus, out->minus)) {
        return false;
    }
    if (*out->plus == *out->minus) {
        return fail(b, "same_net", owner, &(Words){
            ": Both ends of this connection are on one net.", "", "", ""});
    }
    const size_t net = is_connected(b, *out->plus) ? *out->minus : *out->plus;
    return is_connected(b, net) ? true : fail(b, reason, owner, &(Words){
        ": No terminal of a simulated part is on this net: ",
        cp_snap_text(b->s, b->s->nets[net].name), "", ""});
}

static bool bind_measure(const Binder *b, const CpBenchTest *t,
                         CpDeckEnds *ends)
{
    const CpBenchMeasure *m = &t->measure;
    if (m->current) {
        ends->measure_plus = ends->plus[m->source];
        ends->measure_minus = ends->minus[m->source];
        return true;
    }
    if (!take_ends(b, t->id, "unconnected_measurement", &m->plus, &m->minus,
                   &(Ends){&ends->measure_plus, &ends->measure_minus})) {
        return false;
    }
    return ends->measure_plus != b->circuit->ground ? true
        : fail(b, "same_net", t->id, &(Words){
            ": The plus end of the measurement is on the ground.", "", "", ""});
}

/* The voltage source of the test between these two nets, or CP_BENCH_NONE. */
static int source_between(const CpBenchTest *t, const CpDeckEnds *ends,
                          size_t one, size_t two) // NOLINT(bugprone-easily-swappable-parameters)
{
    for (size_t i = 0U; i < t->element_count; ++i) {
        if (t->elements[i].kind == CP_BENCH_VOLTAGE_SOURCE
            && ((ends->plus[i] == one && ends->minus[i] == two)
                || (ends->plus[i] == two && ends->minus[i] == one))) {
            return (int)i;
        }
    }
    return CP_BENCH_NONE;
}

/* An ideal source sets the voltage between its ends. A load between them
 * changes only the current of this source, and a measurement of this voltage
 * gives the value of the bench. */
static bool check_sources(const Binder *b, const CpBenchTest *t,
                          const CpDeckEnds *ends)
{
    for (size_t i = 0U; i < t->element_count; ++i) {
        const int source = source_between(t, ends, ends->plus[i],
                                          ends->minus[i]);
        if (t->elements[i].kind != CP_BENCH_VOLTAGE_SOURCE
            && source != CP_BENCH_NONE
            && !(t->measure.current && t->measure.source == source)) {
            return fail(b, "unused_stimulus", t->elements[i].name, &(Words){
                ": This load is between the ends of the voltage source ",
                t->elements[source].name,
                ", so it has no effect on the measured value.", ""});
        }
    }
    return t->measure.current
            || source_between(t, ends, ends->measure_plus, ends->measure_minus)
                == CP_BENCH_NONE
        ? true : fail(b, "measured_stimulus", t->id, &(Words){
            ": The test measures the voltage of its own voltage source.", "",
            "", ""});
}

static bool bind_test(const Binder *b, size_t index)
{
    const CpBenchTest *t = &b->bench->tests[index];
    CpDeckEnds *ends = &b->circuit->ends[index];
    for (size_t i = 0U; i < t->tolerance_count; ++i) {
        if (!b->circuit->parts[t->tolerances[i]].used) {
            return fail(b, "unknown_part", t->id, &(Words){
                ": The test varies a part that is not fitted: ",
                b->bench->parts[t->tolerances[i]].reference, ".", ""});
        }
    }
    for (size_t i = 0U; i < t->element_count; ++i) {
        const CpBenchElement *e = &t->elements[i];
        if (!take_ends(b, e->name, "unconnected_stimulus", &e->plus, &e->minus,
                       &(Ends){&ends->plus[i], &ends->minus[i]})) {
            return false;
        }
    }
    return (bool)(bind_measure(b, t, ends) && check_sources(b, t, ends));
}

/* Coverage of the circuit */

static bool in_bench(const Binder *b, size_t component)
{
    for (size_t i = 0U; i < b->bench->part_count; ++i) {
        if (b->circuit->parts[i].component == component) {
            return true;
        }
    }
    return false;
}

/* A fitted part on a net of the circuit has an effect that the bench must
 * state. Without it, the simulated circuit is not the design. */
static void find_unlisted(const Binder *b)
{
    for (size_t i = 0U; i < b->s->pin_count; ++i) {
        const CpSnapPin *pin = &b->s->pins[i];
        const CpSnapComponent *c = &b->s->components[pin->component];
        if (b->circuit->problem[0] == '\0' && b->circuit->touched[pin->net]
            && c->fitted && !in_bench(b, pin->component)) {
            block(b, CP_SIM_REASON_MISSING_MODEL,
                  cp_snap_text(b->s, c->reference), &(Words){
                " is on the simulated net ",
                cp_snap_text(b->s, b->s->nets[pin->net].name),
                ", and the bench does not state it.", ""});
        }
    }
}

/* Statements of the report */

static bool state(const Binder *b, const char *text)
{
    return (bool)(cp_sim_add_assumption(b->report, text)
                  || limit(b, "The list of assumptions"));
}

/* True for a part that is left out for the reason of the first part. */
static bool same_group(const Binder *b, size_t first, size_t other)
{
    const CpBenchPart *a = &b->bench->parts[first];
    const CpBenchPart *c = &b->bench->parts[other];
    return (bool)(!b->circuit->parts[other].used
                  && (a->kind == CP_BENCH_OMITTED)
                      == (c->kind == CP_BENCH_OMITTED)
                  && cp_text_is(a->reason, c->reason));
}

static bool state_line(const Binder *b, const char *names, const char *reason) // NOLINT(bugprone-easily-swappable-parameters)
{
    char text[CP_SIM_DETAIL_CAP];
    return (bool)(put_words(text, sizeof text, "Not simulated: ",
                            &(Words){names, ". ", reason, ""})
                  ? state(b, text) : limit(b, names));
}

/* Add a reference to the line. A full line goes to the report first. */
static bool add_name(const Binder *b, char names[NAMES_CAP], // NOLINT(bugprone-easily-swappable-parameters)
                     const char *reference, const char *reason)
{
    char next[NAMES_CAP];
    const char *separator = names[0] == '\0' ? "" : ", ";
    if (!put_words(next, sizeof next, names,
                   &(Words){separator, reference, "", ""})
        && (!state_line(b, names, reason)
            || !cp_copy(next, sizeof next, reference))) {
        return false;
    }
    return cp_copy(names, NAMES_CAP, next);
}

/* One line has the parts with one reason, and more lines if it is too long. */
static bool state_group(const Binder *b, size_t first)
{
    const CpBenchPart *p = &b->bench->parts[first];
    const char *reason = p->kind == CP_BENCH_OMITTED ? p->reason
                                                     : "Not fitted.";
    char names[NAMES_CAP] = {0};
    for (size_t i = 0U; i < b->bench->part_count; ++i) {
        if (same_group(b, first, i)
            && !add_name(b, names, b->bench->parts[i].reference, reason)) {
            return false;
        }
    }
    return state_line(b, names, reason);
}

static bool state_omitted(const Binder *b)
{
    for (size_t i = 0U; i < b->bench->part_count; ++i) {
        bool first = (bool)!b->circuit->parts[i].used;
        for (size_t k = 0U; k < i && first; ++k) {
            first = (bool)!same_group(b, k, i) || b->circuit->parts[k].used;
        }
        if (first && !state_group(b, i)) {
            return false;
        }
    }
    return true;
}

static bool varies(const CpBenchTest *t, size_t part)
{
    for (size_t i = 0U; i < t->tolerance_count; ++i) {
        if (t->tolerances[i] == (int)part) {
            return true;
        }
    }
    return false;
}

static bool state_tolerances(const Binder *b, const CpBenchTest *t)
{
    char text[CP_SIM_DETAIL_CAP];
    for (size_t i = 0U; i < b->bench->part_count; ++i) {
        const CpBenchPart *p = &b->bench->parts[i];
        if (p->tolerance == 0U || !b->circuit->parts[i].used || varies(t, i)) {
            continue;
        }
        return (bool)((put_words(text, sizeof text, "A test does not use the tolerance of each part. For example, ",
                                 &(Words){t->id, " keeps ", p->reference,
                                          " at its nominal value."})
                       && cp_sim_add_note(b->report, "tolerance_not_varied",
                                          text))
                      || limit(b, t->id));
    }
    return true;
}

static bool state_all(const Binder *b)
{
    bool temperature = true;
    for (size_t i = 0U; i < b->bench->assumption_count; ++i) {
        if (!state(b, b->bench->assumptions[i])) {
            return false;
        }
    }
    for (size_t i = 0U; i < b->bench->test_count; ++i) {
        const CpBenchTest *t = &b->bench->tests[i];
        temperature = (bool)(temperature && t->temperature.present);
        if (!state_tolerances(b, t)) {
            return false;
        }
    }
    return (bool)((temperature
                   || state(b, "A test without a temperature uses 27 degC."))
                  && state_omitted(b));
}

/* Bind */

static bool prepare(const Binder *b)
{
    CpDeckCircuit *c = b->circuit;
    cp_zero_bytes(c, sizeof *c);
    cp_index_order(c->pin_order, b->s->pin_count, cp_snap_order_pin, b->s);
    cp_index_order(c->unit_order, b->s->unit_count, cp_snap_order_unit, b->s);
    for (size_t i = 0U; i < b->bench->part_count; ++i) {
        if (!find_component(b, &b->bench->parts[i], &c->parts[i].component)) {
            return false;
        }
    }
    return point_net(b, &b->bench->ground, &c->ground);
}

/* The models of all parts together. The memory of ngspice has no limit. */
static bool check_elements(const Binder *b)
{
    size_t sum = 0U;
    for (size_t i = 0U; i < b->bench->part_count; ++i) {
        const CpBenchPart *p = &b->bench->parts[i];
        const int found = b->circuit->parts[i].used
            && p->kind == CP_BENCH_SUBCIRCUIT
            ? cp_spice_library_find(b->library, (size_t)p->model, p->model_name)
            : CP_SPICE_NONE;
        sum += found == CP_SPICE_NONE
            ? 1U : b->library->definitions[found].expanded;
    }
    return sum <= (size_t)CP_DECK_MAX_ELEMENTS
        ? true : limit(b, "The circuit with the elements of its models");
}

bool cp_deck_bind(const CpBench *bench, const CpSnapshot *snapshot,
                  const CpSpiceLibrary *library, CpDeckCircuit *circuit,
                  CpSimReport *report, CpError *error)
{
    const Binder b = {bench, snapshot, library, circuit, report, error};
    bool used = false;
    if (bench == NULL || snapshot == NULL || library == NULL
        || circuit == NULL || report == NULL || error == NULL
        || !prepare(&b)) {
        return false;
    }
    for (size_t i = 0U; i < bench->part_count; ++i) {
        if (!bind_part(&b, i)) {
            return false;
        }
        used = (bool)(used || circuit->parts[i].used);
    }
    if (!used) {
        block(&b, CP_SIM_REASON_MISSING_MODEL, "The circuit",
              &(Words){" has no simulated part.", "", "", ""});
    }
    if (!check_elements(&b) || !check_ground(&b)) {
        return false;
    }
    for (size_t i = 0U; i < bench->test_count; ++i) {
        if (!bind_test(&b, i)) {
            return false;
        }
    }
    find_unlisted(&b);
    return (bool)(state_all(&b)
                  && ((cp_deck_note_pins(bench, snapshot, circuit, report)
                       && cp_deck_note_models(bench, library, report))
                      || limit(&b, "The list of notes")));
}

/* Tolerance */

/* value * factor / 1000000, rounded away from the nominal value. value is not
 * negative and factor is at most 1500000. */
static bool scale(int64_t value, unsigned factor, bool up, int64_t *out) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t whole = value / LARGE_FIXED;
    const int64_t rest = (value % LARGE_FIXED) * (int64_t)factor;
    if (whole > INT64_MAX / 2 / (int64_t)factor) {
        return false;
    }
    *out = whole * (int64_t)factor + rest / LARGE_FIXED
        + (up && rest % LARGE_FIXED != 0 ? 1 : 0);
    return true;
}

bool cp_deck_tolerance(const CpBench *bench, const CpDeckCircuit *circuit,
                       int part, CpSimTolerance *out)
{
    int64_t canonical = 0;
    if (bench == NULL || circuit == NULL || out == NULL || part < 0
        || (size_t)part >= bench->part_count) {
        return false;
    }
    const CpBenchPart *p = &bench->parts[part];
    const CpQuantity nominal = circuit->parts[part].value;
    out->nominal = nominal;
    out->min = nominal;
    out->max = nominal;
    return (bool)(p->kind <= CP_BENCH_INDUCTOR && nominal.value_micro > 0
        && cp_copy(out->name, sizeof out->name, p->reference)
        && scale(nominal.value_micro, (unsigned)LARGE_FIXED - p->tolerance,
                 false, &out->min.value_micro)
        && scale(nominal.value_micro, (unsigned)LARGE_FIXED + p->tolerance,
                 true, &out->max.value_micro)
        && cp_quantity_canonical(&out->max, &canonical));
}
