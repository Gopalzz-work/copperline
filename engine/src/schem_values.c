#include "schem_values.h"
#include "schem_text.h"
#include "text.h"

/* The part numbers and values of the circuit. No statement is lost: each one
 * is the source of the value, equal to it, overridden by the plan with a
 * reason, or listed as not compared. */

#define COUNT_OF(items) (sizeof(items) / sizeof((items)[0]))

enum { MAX_EXPONENT = 99 };

/* Amounts */

typedef struct {
    const char *text;
    int power;
    CpAmountUnit unit;
} Mark;

static const Mark prefixes[] = {
    {"p", -12, CP_AMOUNT_ANY}, {"n", -9, CP_AMOUNT_ANY},
    {"u", -6, CP_AMOUNT_ANY}, {"\xC2\xB5", -6, CP_AMOUNT_ANY},
    {"\xCE\xBC", -6, CP_AMOUNT_ANY}, {"m", -3, CP_AMOUNT_ANY},
    {"k", 3, CP_AMOUNT_ANY}, {"K", 3, CP_AMOUNT_ANY},
    {"M", 6, CP_AMOUNT_ANY}, {"G", 9, CP_AMOUNT_ANY},
    {"R", 0, CP_AMOUNT_OHM}};

/* A longer text is before its own start. */
static const Mark units[] = {
    {"ohms", 0, CP_AMOUNT_OHM}, {"ohm", 0, CP_AMOUNT_OHM},
    {"Ohm", 0, CP_AMOUNT_OHM}, {"\xCE\xA9", 0, CP_AMOUNT_OHM},
    {"\xE2\x84\xA6", 0, CP_AMOUNT_OHM}, {"F", 0, CP_AMOUNT_FARAD},
    {"Hz", 0, CP_AMOUNT_HERTZ}, {"H", 0, CP_AMOUNT_HENRY}};

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static size_t mark_at(const char *text, const Mark *mark)
{
    size_t i = 0U;
    while (mark->text[i] != '\0' && text[i] == mark->text[i]) {
        i++;
    }
    return mark->text[i] == '\0' ? i : 0U;
}

/* Add the digits at the start of the text. A digit after the point lowers the
 * exponent. Return their number. */
static size_t take_digits(CpAmount *a, const char *text, bool fraction)
{
    size_t i = 0U;
    for (; is_digit(text[i]) && a->count < (size_t)CP_AMOUNT_DIGITS; ++i) {
        a->exponent -= fraction ? 1 : 0;
        if (a->count > 0U || text[i] != '0') {
            a->digits[a->count] = text[i];
            a->count++;
        }
    }
    return i;
}

/* The shortest form, so that equal numbers have equal digits. */
static bool settle(CpAmount *a)
{
    while (a->count > 0U && a->digits[a->count - 1U] == '0') {
        a->count--;
        a->exponent++;
    }
    if (a->count == 0U) {
        a->exponent = 0;
    }
    return (bool)(a->count < (size_t)CP_AMOUNT_DIGITS
                  && a->exponent <= (int)MAX_EXPONENT
                  && a->exponent >= -(int)MAX_EXPONENT);
}

/* The digits with an optional fraction. Return the bytes, or 0. */
static size_t take_decimal(CpAmount *a, const char *text)
{
    size_t at = take_digits(a, text, false);
    if (at == 0U || text[at] != '.') {
        return at;
    }
    size_t more = take_digits(a, &text[at + 1U], true);
    return more == 0U ? 0U : at + 1U + more;
}

static size_t take_power(CpAmount *a, const char *text)
{
    size_t at = 0U;
    int power = 0;
    if (text[0] != 'e' && text[0] != 'E') {
        return 0U;
    }
    bool negative = (bool)(text[1] == '-');
    at = negative || text[1] == '+' ? 2U : 1U;
    for (; is_digit(text[at]) && power <= (int)MAX_EXPONENT; ++at) {
        power = power * 10 + (text[at] - '0');
    }
    a->exponent += negative ? -power : power;
    return at;
}

bool cp_amount_from_number(const char *text, CpAmountUnit unit, CpAmount *out)
{
    if (text == NULL || out == NULL) {
        return false;
    }
    cp_zero_bytes(out, sizeof *out);
    out->unit = unit;
    size_t at = take_decimal(out, text);
    if (at == 0U) {
        return false;
    }
    at += take_power(out, &text[at]);
    return (bool)(text[at] == '\0' && settle(out));
}

static const Mark *find_mark(const char *text, const Mark *marks, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (mark_at(text, &marks[i]) > 0U) {
            return &marks[i];
        }
    }
    return NULL;
}

static bool comment_at(char c)
{
    return (bool)(c == '\0' || c == ' ' || c == '/');
}

/* A prefix, more digits as in 4k7, and a unit. Each one is optional. */
static bool take_marks(CpAmount *a, const char *text, bool whole)
{
    size_t at = 0U;
    const Mark *prefix = find_mark(text, prefixes, COUNT_OF(prefixes));
    if (prefix != NULL) {
        at = mark_at(text, prefix);
        a->unit = prefix->unit;
        if (whole) {
            at += take_digits(a, &text[at], true);
        }
        a->exponent += prefix->power;
    }
    const Mark *unit = find_mark(&text[at], units, COUNT_OF(units));
    if (unit != NULL && a->unit == CP_AMOUNT_ANY) {
        at += mark_at(&text[at], unit);
        a->unit = unit->unit;
    }
    return comment_at(text[at]);
}

bool cp_amount_from_text(const char *text, CpAmount *out)
{
    if (text == NULL || out == NULL) {
        return false;
    }
    cp_zero_bytes(out, sizeof *out);
    size_t at = take_decimal(out, text);
    if (at == 0U) {
        return false;
    }
    bool whole = true;
    for (size_t i = 0U; i < at; ++i) {
        whole = (bool)(whole && text[i] != '.');
    }
    if (text[at] == ' ') {
        /* 4.7 uF, or 10 1%. Other words can be a unit that is not known. */
        at++;
        whole = false;
        if (is_digit(text[at])) {
            return settle(out);
        }
    }
    return (bool)(take_marks(out, &text[at], whole) && settle(out));
}

bool cp_amount_same(const CpAmount *left, const CpAmount *right)
{
    if (left == NULL || right == NULL || left->count != right->count
        || left->exponent != right->exponent
        || (left->unit != right->unit && left->unit != CP_AMOUNT_ANY
            && right->unit != CP_AMOUNT_ANY)) {
        return false;
    }
    size_t i = 0U;
    while (i < left->count && left->digits[i] == right->digits[i]) {
        i++;
    }
    return (bool)(i == left->count);
}

/* The power of three below the first digit, from pico to giga. */
static int scale_of(const CpAmount *a)
{
    int top = a->exponent + (int)a->count - 1;
    int scale = -12;
    while (scale < 9 && top >= scale + 3) {
        scale += 3;
    }
    return a->count == 0U ? 0 : scale;
}

/* The digit at a place, or 0 before the first and after the last one. */
static char digit_at(const CpAmount *amount, int place)
{
    if (place < 0 || place >= (int)amount->count) {
        return '0';
    }
    return amount->digits[place];
}

bool cp_amount_write(const CpAmount *amount, char out[CP_NAME_CAP])
{
    static const char *const names[] = {"p", "n", "u", "m", "", "k", "M", "G"};
    if (amount == NULL || out == NULL) {
        return false;
    }
    CpText text;
    cp_text_init(&text, out, (size_t)CP_NAME_CAP);
    int scale = scale_of(amount);
    /* The number of digits before the point. */
    int whole = (int)amount->count + amount->exponent - scale;
    if (whole <= 0) {
        cp_text_char(&text, '0');
    }
    for (int i = 0; i < whole; ++i) {
        cp_text_char(&text, digit_at(amount, i));
    }
    if (whole < (int)amount->count) {
        cp_text_char(&text, '.');
        for (int i = whole; i < (int)amount->count; ++i) {
            cp_text_char(&text, digit_at(amount, i));
        }
    }
    cp_text_add(&text, names[(scale + 12) / 3]);
    cp_text_add(&text, amount->unit == CP_AMOUNT_HERTZ ? "Hz" : "");
    return (bool)!text.failed;
}

/* Statements */

typedef struct {
    CpSchematic *design;
    const CpSchemPlan *plan;
    CpSchemError *error;
    size_t index;
    const CpPlanComponent *planned;
    const CpCircuitStatement *source; /* The source of the value, or NULL. */
} Values;

static CpAmountUnit field_unit(CpCircuitField field)
{
    static const struct {
        CpCircuitField field;
        CpAmountUnit unit;
    } known[] = {
        {CP_FIELD_RESISTANCE, CP_AMOUNT_OHM},
        {CP_FIELD_DISPLAY_RESISTANCE, CP_AMOUNT_OHM},
        {CP_FIELD_CAPACITANCE, CP_AMOUNT_FARAD},
        {CP_FIELD_DISPLAY_CAPACITANCE, CP_AMOUNT_FARAD},
        {CP_FIELD_INDUCTANCE, CP_AMOUNT_HENRY},
        {CP_FIELD_DISPLAY_INDUCTANCE, CP_AMOUNT_HENRY},
        {CP_FIELD_FREQUENCY, CP_AMOUNT_HERTZ},
        {CP_FIELD_DISPLAY_FREQUENCY, CP_AMOUNT_HERTZ}};
    for (size_t i = 0U; i < COUNT_OF(known); ++i) {
        if (known[i].field == field) {
            return known[i].unit;
        }
    }
    return CP_AMOUNT_ANY;
}

static bool is_number(CpCircuitField field)
{
    return (bool)(field >= CP_FIELD_RESISTANCE && field <= CP_FIELD_FREQUENCY);
}

bool cp_schem_field_compared(CpCircuitField field)
{
    return (bool)(field == CP_FIELD_PART_NUMBER
                  || (field >= CP_FIELD_RESISTANCE
                      && field <= CP_FIELD_DISPLAY_VALUE));
}

static bool refuse(const Values *v, const char *field, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *message)
{
    char subject[CP_SCHEM_SUBJECT_CAP];
    CpText text;
    cp_text_init(&text, subject, sizeof subject);
    cp_text_add(&text, v->design->graph.components[v->index]
                           .source_component_id);
    cp_text_add(&text, ": ");
    cp_text_add(&text, field);
    return cp_schem_refuse(v->error, reason, subject, message);
}

/* The one statement of the fields from first to last. Return false for two. */
static bool one_statement(const Values *v, CpCircuitField first, // NOLINT(bugprone-easily-swappable-parameters)
                          CpCircuitField last, const CpCircuitStatement **out)
{
    const CpCircuitGraph *graph = &v->design->graph;
    const CpCircuitComponent *c = &graph->components[v->index];
    *out = NULL;
    for (size_t i = 0U; i < c->statement_count; ++i) {
        const CpCircuitStatement *s = &graph->statements[c->statement_start + i];
        if (s->field < first || s->field > last) {
            continue;
        }
        if (*out != NULL) {
            return refuse(v, cp_circuit_field_name(s->field), "ambiguous_value",
                "The circuit states more than one value. State the value in the plan, with an override for each other value.");
        }
        *out = s;
    }
    return true;
}

/* The value of the plan, a number, a display text, or the orderable ID. */
static bool choose_value(Values *v)
{
    CpSchemComponent *c = &v->design->components[v->index];
    const CpCircuitStatement *s = NULL;
    CpAmount amount;
    c->value_source = CP_VALUE_PLAN;
    if (v->planned->value[0] != '\0') {
        return cp_copy(c->value, sizeof c->value, v->planned->value);
    }
    if (!one_statement(v, CP_FIELD_RESISTANCE, CP_FIELD_FREQUENCY, &s)
        || (s == NULL && !one_statement(v, CP_FIELD_DISPLAY_RESISTANCE,
                                        CP_FIELD_DISPLAY_FREQUENCY, &s))
        || (s == NULL && !one_statement(v, CP_FIELD_DISPLAY_VALUE,
                                        CP_FIELD_DISPLAY_VALUE, &s))) {
        return false;
    }
    if (s == NULL) {
        c->value_source = CP_VALUE_PART;
        return cp_copy(c->value, sizeof c->value,
                       v->design->parts[c->part].orderable_id);
    }
    c->value_source = CP_VALUE_CIRCUIT;
    v->source = s;
    if (is_number(s->field)
        && (!cp_amount_from_number(s->text, field_unit(s->field), &amount)
            || !cp_amount_write(&amount, c->value))) {
        return refuse(v, cp_circuit_field_name(s->field), "unsupported_value",
            "The number is negative, too large or too small, or it has too many digits. State the value in the plan, with an override.");
    }
    if (!is_number(s->field) && (cp_schem_text_problem(s->text) != NULL
                                 || !cp_copy(c->value, sizeof c->value,
                                             s->text))) {
        return refuse(v, cp_circuit_field_name(s->field), "unsupported_text",
            "KiCad gives a special meaning to this text. State the value in the plan, with an override.");
    }
    return true;
}

/* The unit of the one number that the circuit states, or any unit. */
static CpAmountUnit number_unit(const Values *v)
{
    const CpCircuitGraph *graph = &v->design->graph;
    const CpCircuitComponent *c = &graph->components[v->index];
    CpAmountUnit unit = CP_AMOUNT_ANY;
    size_t count = 0U;
    for (size_t i = 0U; i < c->statement_count; ++i) {
        CpCircuitField field = graph->statements[c->statement_start + i].field;
        if (is_number(field)) {
            unit = field_unit(field);
            count++;
        }
    }
    return count == 1U ? unit : CP_AMOUNT_ANY;
}

static bool same_value(const Values *v, const CpCircuitStatement *s)
{
    const char *value = v->design->components[v->index].value;
    CpAmount left;
    CpAmount right;
    if (cp_text_is(s->text, value) && !is_number(s->field)) {
        return true;
    }
    CpAmountUnit unit = field_unit(s->field);
    bool read = is_number(s->field)
        ? cp_amount_from_number(s->text, unit, &left)
        : cp_amount_from_text(s->text, &left);
    if (!read || !cp_amount_from_text(value, &right)) {
        return false;
    }
    if (left.unit == CP_AMOUNT_ANY) {
        left.unit = unit;
    }
    if (right.unit == CP_AMOUNT_ANY) {
        right.unit = number_unit(v);
    }
    return cp_amount_same(&left, &right);
}

/* The index of the override, or the count of the plan. */
static size_t find_override(const Values *v, CpCircuitField field)
{
    for (size_t i = 0U; i < v->planned->override_count; ++i) {
        size_t at = v->planned->override_start + i;
        if (v->plan->overrides[at].field == field) {
            return at;
        }
    }
    return v->plan->override_count;
}

static bool compare_statement(Values *v, size_t at)
{
    const CpCircuitStatement *s = &v->design->graph.statements[at];
    CpSchemStatement *out = &v->design->statements[at];
    const char *name = cp_circuit_field_name(s->field);
    const CpSchemComponent *c = &v->design->components[v->index];
    size_t override = find_override(v, s->field);
    bool stated = (bool)(override < v->plan->override_count);
    out->override = override;
    out->result = CP_STATEMENT_NOT_COMPARED;
    if (!cp_schem_field_compared(s->field)) {
        return true;
    }
    bool same = s->field == CP_FIELD_PART_NUMBER
        ? cp_text_is(s->text, v->design->parts[c->part].orderable_id)
        : same_value(v, s);
    out->result = s == v->source ? CP_STATEMENT_USED : CP_STATEMENT_EQUAL;
    if (same && !stated) {
        return true;
    }
    if (same) {
        return refuse(v, name, "unused_override",
            "The circuit agrees with the project. Remove this override from the plan.");
    }
    if (stated && !cp_text_is(v->plan->overrides[override].circuit, s->text)) {
        return refuse(v, name, "stale_override",
            "The circuit does not state the value that this override names.");
    }
    if (stated) {
        out->result = CP_STATEMENT_OVERRIDDEN;
        return true;
    }
    return s->field == CP_FIELD_PART_NUMBER
        ? refuse(v, name, "part_number_conflict",
            "The circuit states another manufacturer part number than the part record. Correct one of them, or add an override with a reason to the plan.")
        : refuse(v, name, "value_conflict",
            "The circuit states another value than the plan, or than another field. Correct one of them, or add an override with a reason to the plan.");
}

/* Each override of the plan must name a field that the circuit states. */
static bool overrides_apply(const Values *v)
{
    const CpCircuitGraph *graph = &v->design->graph;
    const CpCircuitComponent *c = &graph->components[v->index];
    for (size_t i = 0U; i < v->planned->override_count; ++i) {
        const CpPlanOverride *item =
            &v->plan->overrides[v->planned->override_start + i];
        bool found = false;
        for (size_t k = 0U; k < c->statement_count; ++k) {
            found = (bool)(found || graph->statements[c->statement_start + k]
                                        .field == item->field);
        }
        if (!found) {
            return refuse(v, cp_circuit_field_name(item->field),
                "unused_override", "The circuit does not state this field.");
        }
    }
    return true;
}

bool cp_schem_take_values(CpSchematic *design, const CpSchemPlan *plan,
                          size_t component, CpSchemError *error)
{
    if (design == NULL || plan == NULL
        || component >= design->graph.component_count) {
        return false;
    }
    const CpCircuitComponent *c = &design->graph.components[component];
    size_t planned = cp_schem_plan_component(plan, c->source_component_id);
    if (planned >= plan->component_count) {
        return false;
    }
    Values v = {design, plan, error, component, &plan->components[planned],
                NULL};
    if (!choose_value(&v) || !overrides_apply(&v)) {
        return false;
    }
    for (size_t i = 0U; i < c->statement_count; ++i) {
        if (!compare_statement(&v, c->statement_start + i)) {
            return false;
        }
    }
    return true;
}
