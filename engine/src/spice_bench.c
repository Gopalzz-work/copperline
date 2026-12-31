#include "spice_bench.h"
#include <math.h>
#include "platform/platform.h"
#include "requirements_input.h"
#include "text.h"

#define COUNT_OF(items) (sizeof(items) / sizeof((items)[0]))

/* A list of all omitted parts repeats their reasons, so a reason is short. */
enum { REASON_CAP = 161, HASH_START = 8, HASH_DIGITS = 16, MAX_KEYS = 12 };

typedef struct {
    const CpJsonTree *tree;
    CpBench *bench;
    CpError *error;
} Reader;

static bool fail(const Reader *r, int node, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                 const char *message)
{
    char path[CP_NAME_CAP];
    char out[CP_ERROR_CAP];
    CpText text;
    if (r->error->status != CP_STATUS_OK) {
        return false;
    }
    cp_json_tree_path(r->tree, node, path, sizeof path);
    cp_text_init(&text, out, sizeof out);
    cp_text_add(&text, path);
    cp_text_add(&text, ": ");
    cp_text_add(&text, message);
    cp_error_set(r->error, CP_STATUS_INPUT, "invalid_input", reason,
        text.failed ? message : out,
        "Correct this member of the test bench. The format is in docs/circuit-simulation.md.");
    return false;
}

static bool limit(const Reader *r, int node)
{
    return fail(r, node, "limit_exceeded",
                "This item exceeds a documented budget of the test bench.");
}

static bool malformed(const Reader *r, int node)
{
    return fail(r, node, "malformed_member",
                "This member does not have the documented type.");
}

static bool is_kind(const Reader *r, int node, CpJsonTokenKind kind) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpJsonNode *found = cp_json_tree_node(r->tree, node);
    return (bool)(found != NULL && found->kind == kind);
}

static int member(const Reader *r, int object, const char *key)
{
    return cp_json_tree_member(r->tree, object, key);
}

static bool in_list(const char *key, const char *const *keys, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(key, keys[i])) {
            return true;
        }
    }
    return false;
}

/* The object has each of the first required keys, and no other member than
 * the keys of the list. The list ends with NULL. */
static bool members(const Reader *r, int object, const char *const *keys, // NOLINT(bugprone-easily-swappable-parameters)
                    size_t required)
{
    size_t count = 0U;
    if (!is_kind(r, object, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        return malformed(r, object);
    }
    while (count < (size_t)MAX_KEYS && keys[count] != NULL) {
        count++;
    }
    const CpJsonNode *node = cp_json_tree_node(r->tree, object);
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!in_list(cp_json_tree_key(r->tree, child), keys, count)) {
            return fail(r, child, "unknown_member",
                        "The format has no member with this name here.");
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    for (size_t i = 0U; i < required; ++i) {
        char message[CP_NAME_CAP];
        CpText text;
        if (member(r, object, keys[i]) >= 0) {
            continue;
        }
        cp_text_init(&text, message, sizeof message);
        cp_text_add(&text, "The member ");
        cp_text_add(&text, keys[i]);
        cp_text_add(&text, " is missing.");
        return fail(r, object, "missing_member", message);
    }
    return true;
}

typedef bool (*ReadItem)(const Reader *r, int node);

/* Each item of an array. A member that is absent has no items. */
static bool items(const Reader *r, int object, const char *key, ReadItem read)
{
    const int array = member(r, object, key);
    if (array < 0) {
        return true;
    }
    if (!is_kind(r, array, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        return malformed(r, array);
    }
    const CpJsonNode *node = cp_json_tree_node(r->tree, array);
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read(r, child)) {
            return false;
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

/* Texts */

static bool plain(const Reader *r, int node, char *out, size_t cap)
{
    if (!is_kind(r, node, CP_JSON_TOKEN_STRING)) {
        return malformed(r, node);
    }
    const char *text = cp_json_tree_text(r->tree, node);
    if (!cp_text_clean(text, (size_t)CP_JSON_TREE_MAX_BYTES, CP_TEXT_NAME)
        || text[0] == '\0') {
        return fail(r, node, "invalid_value",
                    "The text is empty or has a control character.");
    }
    return cp_copy(out, cap, text) ? true : limit(r, node);
}

static bool is_name(const char *text)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        const char c = text[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
              || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) {
            return false;
        }
    }
    return true;
}

static bool name(const Reader *r, int node, char *out, size_t cap)
{
    return (bool)(plain(r, node, out, cap)
                  && (is_name(out)
                      || fail(r, node, "invalid_value",
                          "Use only letters, digits and the characters _ - and . in this name.")));
}

/* Values */

static bool number(const Reader *r, int node, CpUnit unit, CpQuantity *out)
{
    if (!is_kind(r, node, CP_JSON_TOKEN_NUMBER)) {
        return malformed(r, node);
    }
    return (bool)(cp_requirements_parse_quantity(cp_json_tree_text(r->tree,
                      node), cp_unit_name(unit), out)
                  || fail(r, node, "invalid_value",
                      "Use a decimal number without an exponent, with at most 13 digits before and 6 digits after the point."));
}

static bool quantity(const Reader *r, int object, CpQuantity *out)
{
    static const char *const keys[] = {"value", "unit", NULL};
    char text[CP_REQ_CONDITION_CAP];
    CpUnit unit = CP_UNIT_NONE;
    if (!members(r, object, keys, 2U)
        || !plain(r, member(r, object, "unit"), text, sizeof text)) {
        return false;
    }
    if (!cp_unit_parse(text, &unit)) {
        return fail(r, member(r, object, "unit"), "unknown_unit",
                    "The unit is not one of the units of the requirements.");
    }
    return number(r, member(r, object, "value"), unit, out);
}

/* A number with a unit, or the name of a condition. */
static bool value(const Reader *r, int object, const char *key,
                  CpBenchValue *out)
{
    static const char *const keys[] = {"condition", NULL};
    const int node = member(r, object, key);
    if (node < 0) {
        return true;
    }
    if (!is_kind(r, node, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        return malformed(r, node);
    }
    out->present = true;
    if (member(r, node, "condition") < 0) {
        return quantity(r, node, &out->value);
    }
    return (bool)(members(r, node, keys, 1U)
                  && plain(r, member(r, node, "condition"), out->condition,
                           sizeof out->condition));
}

/* A value of the analysis. It is the same for each run, so that the number of
 * points has a limit. */
static bool fixed(const Reader *r, int object, const char *key,
                  CpDimension dimension, CpBenchValue *out)
{
    CpDimension found = CP_DIM_NONE;
    const int node = member(r, object, key);
    if (!value(r, object, key, out)) {
        return false;
    }
    if (!out->present) {
        return true;
    }
    if (out->condition[0] != '\0') {
        return fail(r, node, "invalid_value",
                    "This value cannot come from a condition.");
    }
    if (!cp_unit_dimension(out->value.unit, &found) || found != dimension) {
        return fail(r, node, "incompatible_unit",
                    "The unit does not have the dimension of this member.");
    }
    return out->value.value_micro >= 0 ? true
        : fail(r, node, "invalid_value", "The value is negative.");
}

static double fixed_si(const CpBenchValue *v)
{
    double out = 0.0;
    return cp_sim_to_si(&v->value, &out) ? out : 0.0;
}

/* Names */

typedef struct {
    const char *text;
    int value;
} Choice;

static bool choose(const Reader *r, int node, const Choice *choices,
                   size_t count, int *out)
{
    if (!is_kind(r, node, CP_JSON_TOKEN_STRING)) {
        return malformed(r, node);
    }
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(cp_json_tree_text(r->tree, node), choices[i].text)) {
            *out = choices[i].value;
            return true;
        }
    }
    return fail(r, node, "unsupported_value",
                "Copperline does not support this value here.");
}

/* Models */

static bool is_hash(const char *text)
{
    static const char start[] = "fnv1a64:";
    for (size_t i = 0U; i < (size_t)HASH_START; ++i) {
        if (text[i] != start[i]) {
            return false;
        }
    }
    return cp_is_hex(&text[HASH_START], (size_t)HASH_DIGITS,
                     (size_t)HASH_DIGITS);
}

static int find_model(const CpBench *b, const char *id)
{
    for (size_t i = 0U; i < b->model_count; ++i) {
        if (cp_text_is(b->models[i].id, id)) {
            return (int)i;
        }
    }
    return CP_BENCH_NONE;
}

static bool read_model(const Reader *r, int node)
{
    static const char *const keys[] = {"id", "file", "hash", "revision", NULL};
    CpBench *b = r->bench;
    if (b->model_count >= (size_t)CP_BENCH_MAX_MODELS) {
        return limit(r, node);
    }
    CpBenchModel *m = &b->models[b->model_count];
    if (!members(r, node, keys, 4U)
        || !name(r, member(r, node, "id"), m->id, sizeof m->id)
        || !plain(r, member(r, node, "file"), m->file, sizeof m->file)
        || !plain(r, member(r, node, "hash"), m->hash, sizeof m->hash)
        || !plain(r, member(r, node, "revision"), m->revision,
                  sizeof m->revision)) {
        return false;
    }
    if (!cp_is_relative_name(m->file) || !cp_platform_path_ok(m->file)) {
        return fail(r, member(r, node, "file"), "invalid_path",
            "A model file is a relative path below the directory of the bench, without .. in it.");
    }
    if (!is_hash(m->hash)) {
        return fail(r, member(r, node, "hash"), "invalid_value",
                    "The hash is fnv1a64: and 16 hexadecimal digits.");
    }
    if (find_model(b, m->id) != CP_BENCH_NONE) {
        return fail(r, node, "repeated_item", "Two models have this id.");
    }
    b->model_count++;
    return true;
}

/* Parts */

static const Choice part_kinds[] = {
    {"resistor", CP_BENCH_RESISTOR}, {"capacitor", CP_BENCH_CAPACITOR},
    {"inductor", CP_BENCH_INDUCTOR}, {"diode", CP_BENCH_DIODE},
    {"bjt", CP_BENCH_BJT}, {"subcircuit", CP_BENCH_SUBCIRCUIT},
    {"omitted", CP_BENCH_OMITTED}};

static int find_part(const CpBench *b, const char *reference)
{
    for (size_t i = 0U; i < b->part_count; ++i) {
        if (cp_text_is(b->parts[i].reference, reference)) {
            return (int)i;
        }
    }
    return CP_BENCH_NONE;
}

static bool pin_number(const Reader *r, int node, const char *text)
{
    return cp_text_is_pin_number(text) ? true
        : fail(r, node, "invalid_value", "This is not a pin number.");
}

/* Terminals of the part that is being read. */
static bool read_terminal(const Reader *r, int node)
{
    static const char *const keys[] = {"pin", "terminal", "function", NULL};
    CpBench *b = r->bench;
    CpBenchPart *p = &b->parts[b->part_count];
    if (b->terminal_count >= (size_t)CP_BENCH_MAX_TERMINALS) {
        return limit(r, node);
    }
    CpBenchTerminal *t = &b->terminals[b->terminal_count];
    const int function = member(r, node, "function");
    const int terminal = member(r, node, "terminal");
    if (!members(r, node, keys, 2U)
        || !plain(r, member(r, node, "pin"), t->pin, sizeof t->pin)
        || !pin_number(r, member(r, node, "pin"), t->pin)
        || (function >= 0
            && !plain(r, function, t->function, sizeof t->function))
        || (!is_kind(r, terminal, CP_JSON_TOKEN_NULL)
            && !plain(r, terminal, t->terminal, sizeof t->terminal))) {
        return false;
    }
    for (size_t i = p->first_terminal; i < b->terminal_count; ++i) {
        if (cp_text_is(b->terminals[i].pin, t->pin)) {
            return fail(r, node, "repeated_item",
                        "The part has this pin two times.");
        }
    }
    b->terminal_count++;
    p->terminal_count++;
    return true;
}

/* The path of a symbol: a slash before each UUID. */
static bool symbol_path(const Reader *r, int node, const char *path)
{
    bool good = (bool)(path[0] == '/' && path[1] != '\0');
    for (size_t i = 1U; path[i] != '\0' && good; ++i) {
        good = (bool)(cp_is_hex((const char[]){path[i], '\0'}, 1U, 1U)
                      || path[i] == '-'
                      || (path[i] == '/' && path[i - 1U] != '/'));
    }
    return good ? true : fail(r, node, "invalid_value",
        "The path is /<UUID> of the root sheet, of each sheet symbol and of the symbol.");
}

/* A tolerance in percent to millionths. */
static bool read_tolerance(const Reader *r, int node, CpBenchPart *p)
{
    CpQuantity percent = {0, CP_UNIT_NONE};
    if (node < 0) {
        return true;
    }
    if (!number(r, node, CP_UNIT_V, &percent)) {
        return false;
    }
    if (percent.value_micro < 0
        || percent.value_micro > INT64_C(100) * CP_BENCH_MAX_TOLERANCE
        || percent.value_micro % 100 != 0) {
        return fail(r, node, "invalid_value",
            "A tolerance is from 0 to 50 percent, with at most 4 digits after the point.");
    }
    p->tolerance = (unsigned)(percent.value_micro / 100);
    p->has_tolerance = true;
    return true;
}

static bool read_modelled(const Reader *r, int node, CpBenchPart *p)
{
    static const char *const keys[] = {"reference", "path", "kind", "model",
                                       "name", "terminals", NULL};
    char id[CP_SIM_ID_CAP];
    p->first_terminal = r->bench->terminal_count;
    if (!members(r, node, keys, 6U)
        || !name(r, member(r, node, "model"), id, sizeof id)
        || !plain(r, member(r, node, "name"), p->model_name,
                  sizeof p->model_name)
        || !items(r, node, "terminals", read_terminal)) {
        return false;
    }
    p->model = find_model(r->bench, id);
    return p->model != CP_BENCH_NONE ? true
        : fail(r, member(r, node, "model"), "unknown_model",
               "The list models has no item with this id.");
}

static bool read_part_body(const Reader *r, int node, CpBenchPart *p)
{
    static const char *const passive[] = {"reference", "path", "kind",
                                          "tolerance_percent", NULL};
    static const char *const omitted[] = {"reference", "path", "kind",
                                          "reason", NULL};
    if (p->kind == CP_BENCH_OMITTED) {
        return (bool)(members(r, node, omitted, 4U)
                      && plain(r, member(r, node, "reason"), p->reason,
                               (size_t)REASON_CAP));
    }
    if (p->kind <= CP_BENCH_INDUCTOR) {
        return (bool)(members(r, node, passive, 3U)
                      && read_tolerance(r, member(r, node,
                                                  "tolerance_percent"), p));
    }
    return read_modelled(r, node, p);
}

static bool has_dot(const char *text)
{
    size_t i = 0U;
    while (text[i] != '\0' && text[i] != '.') {
        i++;
    }
    return (bool)(text[i] == '.');
}

/* A reference such as R1 states the kind of the part. A capacitor of 100n that
 * the bench calls a resistor would have 0.1 uohm. A part such as RN1, or a
 * part with a model, can be each kind. */
static bool kind_fits(const char *reference, CpBenchKind kind) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char letters[] = {'R', 'C', 'L'};
    if (kind > CP_BENCH_INDUCTOR || reference[1] < '0' || reference[1] > '9') {
        return true;
    }
    for (size_t i = 0U; i < sizeof letters; ++i) {
        if (reference[0] == letters[i]) {
            return (bool)(kind == (CpBenchKind)i);
        }
    }
    return true;
}

static bool read_part(const Reader *r, int node)
{
    CpBench *b = r->bench;
    int kind = 0;
    if (b->part_count >= (size_t)CP_BENCH_MAX_PARTS) {
        return limit(r, node);
    }
    CpBenchPart *p = &b->parts[b->part_count];
    p->model = CP_BENCH_NONE;
    if (!is_kind(r, node, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        return malformed(r, node);
    }
    static const char *const first[] = {"reference", "path", "kind"};
    for (size_t i = 0U; i < COUNT_OF(first); ++i) {
        if (member(r, node, first[i]) < 0) {
            return fail(r, node, "missing_member",
                "A part needs the members reference, path and kind.");
        }
    }
    if (!plain(r, member(r, node, "reference"), p->reference,
               sizeof p->reference)
        || !plain(r, member(r, node, "path"), p->path, sizeof p->path)
        || !symbol_path(r, member(r, node, "path"), p->path)
        || !choose(r, member(r, node, "kind"), part_kinds,
                   COUNT_OF(part_kinds), &kind)) {
        return false;
    }
    p->kind = (CpBenchKind)kind;
    if (has_dot(p->reference)) {
        return fail(r, member(r, node, "reference"), "invalid_value",
                    "A reference with a point is not supported.");
    }
    if (!kind_fits(p->reference, p->kind)) {
        return fail(r, member(r, node, "kind"), "wrong_kind",
            "The reference is that of a resistor (R), a capacitor (C) or an inductor (L), and the kind is another one.");
    }
    if (find_part(b, p->reference) != CP_BENCH_NONE) {
        return fail(r, node, "repeated_item", "Two parts have this reference.");
    }
    if (!read_part_body(r, node, p)) {
        return false;
    }
    b->part_count++;
    return true;
}

/* Connections */

static bool read_point(const Reader *r, int node, bool pin_only,
                       CpBenchPoint *out)
{
    char text[CP_BENCH_REFERENCE_CAP + CP_BENCH_PIN_CAP];
    char reference[CP_BENCH_REFERENCE_CAP];
    size_t i = 0U;
    out->part = CP_BENCH_NONE;
    if (!plain(r, node, text, sizeof text)) {
        return false;
    }
    if (cp_text_is(text, "ground")) {
        out->ground = true;
        return pin_only ? fail(r, node, "invalid_value",
                               "This member must be a pin, for example U1.3.")
                        : true;
    }
    for (; text[i] != '\0' && text[i] != '.' && i + 1U < sizeof reference;
         ++i) {
        reference[i] = text[i];
    }
    reference[i] = '\0';
    if (text[i] != '.' || i == 0U
        || !cp_copy(out->pin, sizeof out->pin, &text[i + 1U])
        || !cp_text_is_pin_number(out->pin)) {
        return fail(r, node, "invalid_value",
            "A connection is ground, or a reference, a point and a pin number.");
    }
    out->part = find_part(r->bench, reference);
    return out->part != CP_BENCH_NONE ? true
        : fail(r, node, "unknown_part",
               "This part is not in the list parts of the bench.");
}

/* Stimuli of the test that is being read. */

static CpBenchTest *open_test(const Reader *r)
{
    return &r->bench->tests[r->bench->test_count];
}

static int find_element(const CpBenchTest *t, const char *text)
{
    for (size_t i = 0U; i < t->element_count; ++i) {
        if (cp_text_is(t->elements[i].name, text)) {
            return (int)i;
        }
    }
    return CP_BENCH_NONE;
}

static bool above_zero(const Reader *r, int object, const char *key,
                       const CpBenchValue *v)
{
    return !v->present || v->value.value_micro > 0 ? true
        : fail(r, member(r, object, key), "invalid_value",
               "The value must be more than zero.");
}

static bool read_step(const Reader *r, int node, CpBenchElement *e)
{
    static const char *const keys[] = {"from", "delay", "rise", "width", NULL};
    e->step = true;
    if (open_test(r)->analysis != CP_BENCH_TRANSIENT) {
        return fail(r, node, "invalid_value",
                    "Only a transient analysis can have a step.");
    }
    return (bool)(members(r, node, keys, 3U) && value(r, node, "from", &e->from)
                  && fixed(r, node, "delay", CP_DIM_TIME, &e->delay)
                  && fixed(r, node, "rise", CP_DIM_TIME, &e->rise)
                  && fixed(r, node, "width", CP_DIM_TIME, &e->width)
                  && above_zero(r, node, "rise", &e->rise)
                  && above_zero(r, node, "width", &e->width));
}

static bool read_source(const Reader *r, int node, CpBenchElement *e)
{
    const int step = member(r, node, "step");
    const int ac = member(r, node, "ac");
    if (ac >= 0 && open_test(r)->analysis != CP_BENCH_AC) {
        return fail(r, ac, "invalid_value",
                    "Only an AC analysis can use this amplitude.");
    }
    return (bool)((step < 0 || read_step(r, step, e))
                  && value(r, node, "ac", &e->ac));
}

static bool read_element(const Reader *r, int node)
{
    static const char *const source[] = {"name", "kind", "plus", "minus",
                                         "value", "step", "ac", NULL};
    static const char *const load[] = {"name", "kind", "plus", "minus",
                                       "value", NULL};
    static const Choice kinds[] = {
        {"voltage_source", CP_BENCH_VOLTAGE_SOURCE},
        {"current_load", CP_BENCH_CURRENT_LOAD},
        {"resistor", CP_BENCH_LOAD_RESISTOR},
        {"capacitor", CP_BENCH_LOAD_CAPACITOR}};
    CpBenchTest *t = open_test(r);
    int kind = 0;
    if (t->element_count >= (size_t)CP_BENCH_MAX_ELEMENTS) {
        return limit(r, node);
    }
    CpBenchElement *e = &t->elements[t->element_count];
    if (!members(r, node, source, 5U)
        || !choose(r, member(r, node, "kind"), kinds, COUNT_OF(kinds), &kind)) {
        return false;
    }
    e->kind = (CpBenchElementKind)kind;
    if ((e->kind > CP_BENCH_CURRENT_LOAD && !members(r, node, load, 5U))
        || !name(r, member(r, node, "name"), e->name, sizeof e->name)
        || !read_point(r, member(r, node, "plus"), false, &e->plus)
        || !read_point(r, member(r, node, "minus"), false, &e->minus)
        || !value(r, node, "value", &e->value) || !read_source(r, node, e)) {
        return false;
    }
    if (find_element(t, e->name) != CP_BENCH_NONE) {
        return fail(r, node, "repeated_item", "Two stimuli have this name.");
    }
    t->element_count++;
    return true;
}

/* Analysis */

static bool too_many_points(const Reader *r, int node)
{
    return fail(r, node, "limit_exceeded",
                "The analysis has more than 100000 points.");
}

static bool read_transient(const Reader *r, int node, CpBenchTest *t)
{
    static const char *const keys[] = {"type", "stop", "step", NULL};
    if (!members(r, node, keys, 3U)
        || !fixed(r, node, "stop", CP_DIM_TIME, &t->stop)
        || !fixed(r, node, "step", CP_DIM_TIME, &t->step)
        || !above_zero(r, node, "stop", &t->stop)
        || !above_zero(r, node, "step", &t->step)) {
        return false;
    }
    if (fixed_si(&t->step) > fixed_si(&t->stop)) {
        return fail(r, node, "invalid_value", "The step is longer than stop.");
    }
    return fixed_si(&t->stop) / fixed_si(&t->step)
            <= (double)CP_BENCH_MAX_POINTS
        ? true : too_many_points(r, node);
}

/* ngspice rounds the number of steps down. Without a step, its loop never
 * ends. */
static bool has_step(double start, double stop, double per_decade) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(per_decade * log10(stop / start) >= 1.0);
}

/* The number of decades, rounded up. */
static unsigned decades(double start, double stop) // NOLINT(bugprone-easily-swappable-parameters)
{
    unsigned count = 0U;
    double at = start;
    while (at < stop && count < 64U) {
        at *= 10.0;
        count++;
    }
    return count;
}

static bool read_ac(const Reader *r, int node, CpBenchTest *t)
{
    static const char *const keys[] = {"type", "start", "stop",
                                       "points_per_decade", NULL};
    const int points = member(r, node, "points_per_decade");
    CpQuantity count = {0, CP_UNIT_NONE};
    if (!members(r, node, keys, 4U)
        || !fixed(r, node, "start", CP_DIM_FREQUENCY, &t->start)
        || !fixed(r, node, "stop", CP_DIM_FREQUENCY, &t->stop)
        || !above_zero(r, node, "start", &t->start)
        || !number(r, points, CP_UNIT_V, &count)) {
        return false;
    }
    if (count.value_micro < CP_QUANTITY_SCALE
        || count.value_micro % CP_QUANTITY_SCALE != 0) {
        return fail(r, points, "invalid_value",
                    "The number of points is a whole number of at least 1.");
    }
    if (fixed_si(&t->start) >= fixed_si(&t->stop)) {
        return fail(r, node, "invalid_value", "start must be below stop.");
    }
    if (count.value_micro / CP_QUANTITY_SCALE > CP_BENCH_MAX_POINTS
        || (count.value_micro / CP_QUANTITY_SCALE)
            * (int64_t)decades(fixed_si(&t->start), fixed_si(&t->stop))
            > CP_BENCH_MAX_POINTS) {
        return too_many_points(r, node);
    }
    t->per_decade = (unsigned)(count.value_micro / CP_QUANTITY_SCALE);
    return has_step(fixed_si(&t->start), fixed_si(&t->stop),
                    (double)t->per_decade) ? true
        : fail(r, node, "invalid_value",
               "The analysis has less than one step between start and stop. Use more points_per_decade.");
}

static bool read_analysis(const Reader *r, int node, CpBenchTest *t)
{
    static const char *const keys[] = {"type", NULL};
    static const Choice types[] = {
        {"operating_point", CP_BENCH_OPERATING_POINT},
        {"transient", CP_BENCH_TRANSIENT}, {"ac", CP_BENCH_AC}};
    int type = 0;
    if (!is_kind(r, node, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        return malformed(r, node);
    }
    if (member(r, node, "type") < 0) {
        return members(r, node, keys, 1U);
    }
    if (!choose(r, member(r, node, "type"), types, COUNT_OF(types), &type)) {
        return false;
    }
    t->analysis = (CpBenchAnalysis)type;
    if (t->analysis == CP_BENCH_OPERATING_POINT) {
        return members(r, node, keys, 1U);
    }
    return t->analysis == CP_BENCH_AC ? read_ac(r, node, t)
                                      : read_transient(r, node, t);
}

/* Measurement */

enum {
    HAS_START = 1,
    HAS_STOP = 2,
    HAS_LEVEL = 4,
    HAS_TO_LEVEL = 8,
    HAS_EDGE = 16,
    HAS_AT = 32
};

typedef struct {
    const char *name;
    CpBenchFunction function;
    CpBenchAnalysis analysis;
    unsigned required;
    unsigned permitted;
} FunctionRule;

static const FunctionRule functions[] = {
    {"value", CP_BENCH_VALUE, CP_BENCH_OPERATING_POINT, 0U, 0U},
    /* The start would have no effect on the last value. */
    {"final", CP_BENCH_FINAL, CP_BENCH_TRANSIENT, 0U, HAS_STOP},
    {"min", CP_BENCH_MIN, CP_BENCH_TRANSIENT, 0U, HAS_START | HAS_STOP},
    {"max", CP_BENCH_MAX, CP_BENCH_TRANSIENT, 0U, HAS_START | HAS_STOP},
    {"average", CP_BENCH_AVERAGE, CP_BENCH_TRANSIENT, 0U,
     HAS_START | HAS_STOP},
    {"peak_to_peak", CP_BENCH_PEAK_TO_PEAK, CP_BENCH_TRANSIENT, 0U,
     HAS_START | HAS_STOP},
    {"time_to", CP_BENCH_TIME_TO, CP_BENCH_TRANSIENT, HAS_LEVEL | HAS_EDGE,
     HAS_START | HAS_LEVEL | HAS_EDGE},
    {"time_between", CP_BENCH_TIME_BETWEEN, CP_BENCH_TRANSIENT,
     HAS_LEVEL | HAS_TO_LEVEL | HAS_EDGE,
     HAS_START | HAS_LEVEL | HAS_TO_LEVEL | HAS_EDGE},
    {"amplitude_at", CP_BENCH_AMPLITUDE_AT, CP_BENCH_AC, HAS_AT, HAS_AT},
    {"crossing_frequency", CP_BENCH_CROSSING_FREQUENCY, CP_BENCH_AC,
     HAS_LEVEL | HAS_EDGE, HAS_LEVEL | HAS_EDGE}};

const char *cp_bench_function_name(CpBenchFunction function)
{
    for (size_t i = 0U; i < COUNT_OF(functions); ++i) {
        if (functions[i].function == function) {
            return functions[i].name;
        }
    }
    return "";
}

static bool read_function(const Reader *r, int node, CpBenchTest *t)
{
    static const char *const names[] = {"start", "stop", "level", "to_level",
                                        "edge", "at"};
    const int function = member(r, node, "function");
    const FunctionRule *rule = NULL;
    unsigned seen = 0U;
    if (!is_kind(r, function, CP_JSON_TOKEN_STRING)) {
        return malformed(r, function);
    }
    for (size_t i = 0U; i < COUNT_OF(functions); ++i) {
        if (cp_text_is(functions[i].name,
                       cp_json_tree_text(r->tree, function))) {
            rule = &functions[i];
        }
    }
    if (rule == NULL || rule->analysis != t->analysis) {
        return fail(r, function, "unsupported_measurement",
                    "This analysis does not have a measurement with this name.");
    }
    for (size_t i = 0U; i < COUNT_OF(names); ++i) {
        seen |= member(r, node, names[i]) >= 0 ? 1U << (unsigned)i : 0U;
    }
    t->measure.function = rule->function;
    if ((seen & rule->required) != rule->required) {
        return fail(r, node, "missing_member",
                    "The measurement needs one more member.");
    }
    return (seen & ~rule->permitted) == 0U ? true
        : fail(r, node, "unknown_member",
               "The measurement has a member that its function does not use.");
}

static bool read_voltage(const Reader *r, int node, CpBenchMeasure *m)
{
    static const char *const keys[] = {"plus", "minus", NULL};
    return (bool)(members(r, node, keys, 2U)
                  && read_point(r, member(r, node, "plus"), true, &m->plus)
                  && read_point(r, member(r, node, "minus"), false, &m->minus));
}

static bool read_current(const Reader *r, int node, CpBenchTest *t)
{
    char text[CP_SIM_ID_CAP];
    CpBenchMeasure *m = &t->measure;
    if (!plain(r, node, text, sizeof text)) {
        return false;
    }
    m->current = true;
    m->source = find_element(t, text);
    return m->source != CP_BENCH_NONE
            && t->elements[m->source].kind == CP_BENCH_VOLTAGE_SOURCE
        ? true : fail(r, node, "unknown_source",
                      "The test has no voltage source with this name.");
}

/* The window of the measurement is inside the analysis. */
static bool read_window(const Reader *r, int node, CpBenchTest *t)
{
    CpBenchMeasure *m = &t->measure;
    if (!fixed(r, node, "start", CP_DIM_TIME, &m->start)
        || !fixed(r, node, "stop", CP_DIM_TIME, &m->stop)
        || !fixed(r, node, "at", CP_DIM_FREQUENCY, &m->at)) {
        return false;
    }
    const double end = fixed_si(&t->stop);
    const double from = m->start.present ? fixed_si(&m->start) : 0.0;
    const double to = m->stop.present ? fixed_si(&m->stop) : end;
    if ((t->analysis == CP_BENCH_TRANSIENT && (from >= to || to > end))
        || (m->at.present && (fixed_si(&m->at) < fixed_si(&t->start)
                              || fixed_si(&m->at) > end))) {
        return fail(r, node, "invalid_value",
                    "The measurement is not inside the range of the analysis.");
    }
    return true;
}

static bool read_measure(const Reader *r, int node, CpBenchTest *t)
{
    static const char *const keys[] = {"function", "voltage", "current",
        "start", "stop", "level", "to_level", "edge", "at", NULL};
    static const Choice edges[] = {{"rising", 1}, {"falling", 0}};
    CpBenchMeasure *m = &t->measure;
    const int voltage = member(r, node, "voltage");
    const int current = member(r, node, "current");
    const int edge = member(r, node, "edge");
    int rising = 0;
    m->source = CP_BENCH_NONE;
    m->plus.part = CP_BENCH_NONE;
    m->minus.part = CP_BENCH_NONE;
    if (!members(r, node, keys, 1U)) {
        return false;
    }
    if ((voltage < 0) == (current < 0)) {
        return fail(r, node, "missing_member",
                    "The measurement needs voltage or current, and not both.");
    }
    if (!read_function(r, node, t)
        || !(voltage >= 0 ? read_voltage(r, voltage, m)
                          : read_current(r, current, t))
        || (edge >= 0
            && !choose(r, edge, edges, COUNT_OF(edges), &rising))) {
        return false;
    }
    m->rising = (bool)(rising == 1);
    return (bool)(value(r, node, "level", &m->level)
                  && value(r, node, "to_level", &m->to_level)
                  && read_window(r, node, t));
}

/* Tests */

static bool read_operating_point(const Reader *r, int node)
{
    static const Choice points[] = {
        {"nominal", CP_OPERATING_NOMINAL},
        {"worst_case", CP_OPERATING_WORST_CASE},
        {"transient", CP_OPERATING_TRANSIENT}};
    CpBenchTest *t = open_test(r);
    int point = 0;
    if (!choose(r, node, points, COUNT_OF(points), &point)) {
        return false;
    }
    const unsigned bit = 1U << (unsigned)point;
    if ((t->points & bit) != 0U) {
        return fail(r, node, "repeated_item",
                    "The test has this operating point two times.");
    }
    t->points |= bit;
    return true;
}

static bool read_vary(const Reader *r, int node)
{
    CpBenchTest *t = open_test(r);
    char reference[CP_BENCH_REFERENCE_CAP];
    if (t->tolerance_count >= (size_t)CP_SIM_MAX_TOLERANCES) {
        return limit(r, node);
    }
    if (!plain(r, node, reference, sizeof reference)) {
        return false;
    }
    const int part = find_part(r->bench, reference);
    if (part == CP_BENCH_NONE || r->bench->parts[part].tolerance == 0U) {
        return fail(r, node, "unknown_part",
                    "The bench has no part with this reference and a tolerance.");
    }
    for (size_t i = 0U; i < t->tolerance_count; ++i) {
        if (t->tolerances[i] == part) {
            return fail(r, node, "repeated_item",
                        "The test varies this part two times.");
        }
    }
    t->tolerances[t->tolerance_count] = part;
    t->tolerance_count++;
    return true;
}

static bool has_items(const Reader *r, int object, const char *key)
{
    const int node = member(r, object, key);
    return node < 0 || !is_kind(r, node, CP_JSON_TOKEN_ARRAY_BEGIN)
            || cp_json_tree_node(r->tree, node)->count > 0U
        ? true : fail(r, node, "invalid_value", "The list is empty.");
}

static bool has_test(const CpBench *b, const char *id)
{
    for (size_t i = 0U; i < b->test_count; ++i) {
        if (cp_text_is(b->tests[i].id, id)) {
            return true;
        }
    }
    return false;
}

/* An AC analysis without an amplitude gives zero at each frequency. The check
 * with the requirements refuses an amplitude of zero. */
static bool has_amplitude(const CpBenchTest *t)
{
    for (size_t i = 0U; i < t->element_count; ++i) {
        if (t->elements[i].ac.present) {
            return true;
        }
    }
    return (bool)(t->analysis != CP_BENCH_AC);
}

static bool read_test(const Reader *r, int node)
{
    static const char *const keys[] = {"id", "requirement", "method",
        "analysis", "stimuli", "measure", "operating_points", "temperature",
        "vary", NULL};
    CpBench *b = r->bench;
    if (b->test_count >= (size_t)CP_BENCH_MAX_TESTS) {
        return limit(r, node);
    }
    CpBenchTest *t = open_test(r);
    if (!members(r, node, keys, 6U)
        || !name(r, member(r, node, "id"), t->id, sizeof t->id)
        || !plain(r, member(r, node, "requirement"), t->requirement,
                  sizeof t->requirement)
        || !plain(r, member(r, node, "method"), t->method, sizeof t->method)
        || !has_items(r, node, "operating_points")
        || !has_items(r, node, "stimuli")
        || !items(r, node, "operating_points", read_operating_point)
        || !read_analysis(r, member(r, node, "analysis"), t)
        || !value(r, node, "temperature", &t->temperature)
        || !items(r, node, "stimuli", read_element)
        || !items(r, node, "vary", read_vary)
        || !read_measure(r, member(r, node, "measure"), t)) {
        return false;
    }
    if (has_test(b, t->id)) {
        return fail(r, node, "repeated_item", "Two tests have this id.");
    }
    if (!has_amplitude(t)) {
        return fail(r, node, "missing_stimulus",
                    "An AC analysis needs a source with the member ac.");
    }
    b->test_count++;
    return true;
}

/* Bench */

static bool read_assumption(const Reader *r, int node)
{
    CpBench *b = r->bench;
    if (b->assumption_count >= (size_t)CP_SIM_MAX_ASSUMPTIONS) {
        return limit(r, node);
    }
    if (!plain(r, node, b->assumptions[b->assumption_count],
               sizeof b->assumptions[0])) {
        return false;
    }
    b->assumption_count++;
    return true;
}

static bool read_bench(const Reader *r)
{
    static const char *const keys[] = {"schema", "revision", "ground", "parts",
        "tests", "assumptions", "models", NULL};
    char schema[CP_NAME_CAP];
    CpBench *b = r->bench;
    if (!members(r, 0, keys, 5U)
        || !plain(r, member(r, 0, "schema"), schema, sizeof schema)) {
        return false;
    }
    if (!cp_text_is(schema, "copperline.circuit-bench.v1")) {
        return fail(r, member(r, 0, "schema"), "unsupported_schema",
                    "The schema must be copperline.circuit-bench.v1.");
    }
    return (bool)(plain(r, member(r, 0, "revision"), b->revision,
                        sizeof b->revision)
                  && has_items(r, 0, "parts") && has_items(r, 0, "tests")
                  && items(r, 0, "assumptions", read_assumption)
                  && items(r, 0, "models", read_model)
                  && items(r, 0, "parts", read_part)
                  && read_point(r, member(r, 0, "ground"), true, &b->ground)
                  && items(r, 0, "tests", read_test));
}

bool cp_bench_read(const char *text, size_t length, CpJsonTree *tree,
                   CpBench *bench, CpError *error)
{
    if (text == NULL || tree == NULL || bench == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(bench, sizeof *bench);
    const Reader r = {tree, bench, error};
    const CpJsonTreeStatus status = cp_json_tree_parse(tree, text, length);
    const int node = tree->error_node;
    switch (status) {
    case CP_JSON_TREE_OK:
        return read_bench(&r);
    case CP_JSON_TREE_DUPLICATE_KEY:
        return fail(&r, node, "repeated_member",
                    "The object has two members with one name.");
    case CP_JSON_TREE_LIMIT:
        return limit(&r, node);
    case CP_JSON_TREE_INVALID:
    default:
        return fail(&r, node, "malformed_json",
                    "The file is not a valid JSON document.");
    }
}
