#include "rail_model.h"
#include "copperline/copperline.h"
#include "requirements_internal.h"
#include "text.h"

enum {
    MICRO = 1000000,
    KIND_BIT_ALL = (1 << CP_RAIL_DECL_COUNT) - 1,
    MAX_FIELDS = 20
};

#define COUNT_OF(items) (sizeof(items) / sizeof((items)[0]))
#define BIT(kind) (1U << (unsigned)(kind))

typedef struct {
    const CpJsonTree *tree;
    CpRailModel *model;
    CpPlanError *error;
} Loader;

/* Words */

typedef struct {
    const char *name;
    CpDimension dimension;
    bool negative; /* A value below zero is possible. */
    unsigned kinds;
} SlotInfo;

static const SlotInfo slots[CP_RAIL_SLOT_COUNT] = {
    {"continuous", CP_DIM_CURRENT, false,
     BIT(CP_RAIL_DECL_LOAD) | BIT(CP_RAIL_DECL_SOURCE)
         | BIT(CP_RAIL_DECL_RETURN)},
    {"startup", CP_DIM_CURRENT, false,
     BIT(CP_RAIL_DECL_LOAD) | BIT(CP_RAIL_DECL_SOURCE)
         | BIT(CP_RAIL_DECL_RETURN)},
    {"peak", CP_DIM_CURRENT, false,
     BIT(CP_RAIL_DECL_LOAD) | BIT(CP_RAIL_DECL_SOURCE)
         | BIT(CP_RAIL_DECL_RETURN)},
    {"supply", CP_DIM_VOLTAGE, true,
     BIT(CP_RAIL_DECL_LOAD) | BIT(CP_RAIL_DECL_SOURCE)},
    {"voltage", CP_DIM_VOLTAGE, true, BIT(CP_RAIL_DECL_SOURCE)},
    {"drop", CP_DIM_VOLTAGE, false,
     BIT(CP_RAIL_DECL_SOURCE) | BIT(CP_RAIL_DECL_PORT)},
    {"dropout", CP_DIM_VOLTAGE, false, BIT(CP_RAIL_DECL_SOURCE)},
    {"efficiency", CP_DIM_NONE, false, BIT(CP_RAIL_DECL_SOURCE)},
    {"quiescent", CP_DIM_CURRENT, false, BIT(CP_RAIL_DECL_SOURCE)},
    {"voh", CP_DIM_VOLTAGE, true, BIT(CP_RAIL_DECL_PORT)},
    {"vol", CP_DIM_VOLTAGE, true, BIT(CP_RAIL_DECL_PORT)},
    {"vih", CP_DIM_VOLTAGE, true, BIT(CP_RAIL_DECL_PORT)},
    {"vil", CP_DIM_VOLTAGE, true, BIT(CP_RAIL_DECL_PORT)},
    {"input_max", CP_DIM_VOLTAGE, true, BIT(CP_RAIL_DECL_PORT)},
    {"unpowered_max", CP_DIM_VOLTAGE, true, BIT(CP_RAIL_DECL_PORT)},
    {"ready", CP_DIM_TIME, false, BIT(CP_RAIL_DECL_RAIL)},
    {"delay", CP_DIM_TIME, false, BIT(CP_RAIL_DECL_SEQUENCE)}
};

static const char *const kind_names[CP_RAIL_DECL_COUNT] = {
    "rail", "return", "source", "load", "interface", "port", "connector",
    "sequence", "exclusion"};
static const char *const array_names[CP_RAIL_DECL_COUNT] = {
    "rails", "returns", "sources", "loads", "interfaces", "ports",
    "connectors", "sequences", "out_of_scope"};
static const char *const peak_names[] = {"", "all_coincide", "one_at_a_time",
                                         NULL};
static const char *const source_names[] = {"", "external", "linear",
    "switching", "switch", "pass", NULL};
static const char *const role_names[] = {"", "input", "output", "open_drain",
    "tri_state", "bidirectional", "pull_up", "open_drain_io", NULL};
static const char *const contact_names[] = {"", "power_in", "power_out",
    "return", "signal_in", "signal_out", "bidirectional", "no_connect", NULL};

const char *cp_rail_slot_name(CpRailSlot slot)
{
    return (size_t)slot < COUNT_OF(slots) ? slots[slot].name : "";
}

CpDimension cp_rail_slot_dimension(CpRailSlot slot)
{
    return (size_t)slot < COUNT_OF(slots) ? slots[slot].dimension : CP_DIM_NONE;
}

const char *cp_rail_kind_name(CpRailDeclKind kind)
{
    return (size_t)kind < COUNT_OF(kind_names) ? kind_names[kind] : "";
}

/* The index of a word, or 0. NULL ends the list. */
static unsigned word_index(const char *const *words, const char *text)
{
    for (unsigned i = 1U; i < (unsigned)MAX_FIELDS && words[i] != NULL; ++i) {
        if (cp_text_is(words[i], text)) {
            return i;
        }
    }
    return 0U;
}

static const char *word_at(const char *const *words, unsigned index)
{
    for (unsigned i = 0U; i < (unsigned)MAX_FIELDS && words[i] != NULL; ++i) {
        if (i == index) {
            return words[i];
        }
    }
    return "";
}

static const char *const *choice_words(CpRailDeclKind kind)
{
    switch (kind) {
    case CP_RAIL_DECL_RAIL: return peak_names;
    case CP_RAIL_DECL_SOURCE: return source_names;
    case CP_RAIL_DECL_PORT: return role_names;
    case CP_RAIL_DECL_RETURN:
    case CP_RAIL_DECL_LOAD:
    case CP_RAIL_DECL_INTERFACE:
    case CP_RAIL_DECL_CONNECTOR:
    case CP_RAIL_DECL_SEQUENCE:
    case CP_RAIL_DECL_EXCLUSION:
    case CP_RAIL_DECL_COUNT:
    default: return NULL;
    }
}

const char *cp_rail_choice_name(CpRailDeclKind kind, unsigned choice) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char *const *words = choice_words(kind);
    return words == NULL ? "" : word_at(words, choice);
}

const char *cp_rail_contact_name(CpRailContactRole role)
{
    return word_at(contact_names, (unsigned)role);
}

int cp_rail_find(const CpRailModel *model, CpRailDeclKind kind, const char *id)
{
    for (size_t i = 0U; i < model->count; ++i) {
        if (model->items[i].kind == kind
            && cp_text_is(model->items[i].id, id)) {
            return (int)i;
        }
    }
    return CP_RAIL_MODEL_NONE;
}

/* Values */

static bool fail(const Loader *l, int node, const char *reason)
{
    if (l->error->reason[0] == '\0') {
        CpText text;
        cp_text_init(&text, l->error->reason, sizeof l->error->reason);
        cp_text_add(&text, reason);
        cp_json_tree_path(l->tree, node, l->error->path,
                          sizeof l->error->path);
    }
    return false;
}

static const CpJsonNode *of_kind(const Loader *l, int node, // NOLINT(bugprone-easily-swappable-parameters)
                                 CpJsonTokenKind kind)
{
    const CpJsonNode *found = cp_json_tree_node(l->tree, node);
    return found != NULL && found->kind == kind ? found : NULL;
}

typedef enum {
    TEXT_FREE = 0, /* Free text. A placeholder counts as absent. */
    TEXT_TOKEN = 1 /* An identifier or a name of the circuit. */
} TextKind;

static bool copy_text(const Loader *l, int node, TextKind kind, char *out, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t cap)
{
    if (of_kind(l, node, CP_JSON_TOKEN_STRING) == NULL) {
        return fail(l, node, "malformed_field");
    }
    const char *text = cp_json_tree_text(l->tree, node);
    if (!cp_text_clean(text, (size_t)CP_JSON_TREE_MAX_BYTES, CP_TEXT_NAME)) {
        return fail(l, node, "invalid_value");
    }
    if (kind == TEXT_FREE && cp_part_placeholder(text)) {
        out[0] = '\0';
        return true;
    }
    bool good = (bool)(kind == TEXT_FREE || text[0] != '\0');
    for (size_t i = 0U; kind == TEXT_TOKEN && text[i] != '\0'; ++i) {
        good = (bool)(good && text[i] > ' ' && text[i] < 127 && text[i] != '"');
    }
    if (!good) {
        return fail(l, node, "invalid_value");
    }
    return cp_copy(out, cap, text) ? true : fail(l, node, "limit_exceeded");
}

static bool read_ratio(const Loader *l, int node, int64_t *out)
{
    const CpJsonNode *number = of_kind(l, node, CP_JSON_TOKEN_NUMBER);
    if (number == NULL) {
        return fail(l, node, "malformed_field");
    }
    return cp_json_number_micro(cp_json_tree_text(l->tree, node),
                                number->text_len, out)
        ? true : fail(l, node, "invalid_number");
}

static bool read_word(const Loader *l, int node, const char *const *words,
                      unsigned *out)
{
    char word[CP_PART_NAME_CAP] = {0};
    if (!copy_text(l, node, TEXT_TOKEN, word, sizeof word)) {
        return false;
    }
    *out = word_index(words, word);
    return *out != 0U ? true : fail(l, node, "invalid_value");
}

/* Call read for each item of an array. */
typedef bool (*ReadItem)(const Loader *l, int node, CpRailDeclaration *d);

static bool read_items(const Loader *l, int array, ReadItem read,
                       CpRailDeclaration *d)
{
    const CpJsonNode *node = of_kind(l, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (node == NULL) {
        return fail(l, array, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read(l, child, d)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

/* A name of the pool. It must be unique in its list. */
static bool read_name(const Loader *l, int node, CpRailSpan *span)
{
    CpRailModel *m = l->model;
    if (m->name_count >= (size_t)CP_RAIL_MAX_NAMES) {
        return fail(l, node, "limit_exceeded");
    }
    char *name = m->names[m->name_count];
    if (!copy_text(l, node, TEXT_TOKEN, name, (size_t)CP_RAIL_NAME_CAP)) {
        return false;
    }
    for (size_t i = 0U; i < span->count; ++i) {
        if (cp_text_is(m->names[span->start + i], name)) {
            return fail(l, node, "duplicate_name");
        }
    }
    m->name_count++;
    span->count++;
    return true;
}

static bool read_names(const Loader *l, int array, CpRailSpan *span)
{
    const CpJsonNode *node = of_kind(l, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    span->start = l->model->name_count;
    span->count = 0U;
    if (node == NULL) {
        return fail(l, array, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read_name(l, child, span)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return node->count > 0U ? true : fail(l, array, "missing_field");
}

/* Fields */

typedef enum {
    FIELD_ID = 0,
    FIELD_NET,
    FIELD_OTHER,
    FIELD_AFTER,
    FIELD_REASON,
    FIELD_EVIDENCE,
    FIELD_CHOICE,
    FIELD_COMPONENT,
    FIELD_COMPONENTS,
    FIELD_PINS,
    FIELD_INPUTS,
    FIELD_NETS,
    FIELD_REQUIREMENTS,
    FIELD_CONTACTS,
    FIELD_REVIEW
} FieldKind;

typedef struct {
    const char *key;
    FieldKind kind;
    unsigned kinds;
    bool required;
} Field;

/* The member net of a rail, a return and an interface is the identifier. */
static const Field fields[] = {
    {"net", FIELD_ID, BIT(CP_RAIL_DECL_RAIL) | BIT(CP_RAIL_DECL_RETURN)
         | BIT(CP_RAIL_DECL_INTERFACE), true},
    {"id", FIELD_ID, BIT(CP_RAIL_DECL_SOURCE) | BIT(CP_RAIL_DECL_LOAD)
         | BIT(CP_RAIL_DECL_PORT) | BIT(CP_RAIL_DECL_SEQUENCE), true},
    {"return", FIELD_OTHER, BIT(CP_RAIL_DECL_RAIL), true},
    {"peak_rule", FIELD_CHOICE, BIT(CP_RAIL_DECL_RAIL), true},
    {"ready_after", FIELD_AFTER, BIT(CP_RAIL_DECL_RAIL), false},
    {"joined", FIELD_NETS, BIT(CP_RAIL_DECL_RETURN), false},
    {"component", FIELD_COMPONENT, BIT(CP_RAIL_DECL_SOURCE)
         | BIT(CP_RAIL_DECL_CONNECTOR), true},
    {"components", FIELD_COMPONENTS, BIT(CP_RAIL_DECL_LOAD)
         | BIT(CP_RAIL_DECL_PORT), true},
    {"kind", FIELD_CHOICE, BIT(CP_RAIL_DECL_SOURCE), true},
    {"role", FIELD_CHOICE, BIT(CP_RAIL_DECL_PORT), true},
    {"pins", FIELD_PINS, BIT(CP_RAIL_DECL_SOURCE) | BIT(CP_RAIL_DECL_LOAD)
         | BIT(CP_RAIL_DECL_PORT), true},
    {"input_pins", FIELD_INPUTS, BIT(CP_RAIL_DECL_SOURCE), false},
    {"no_load", FIELD_REASON, BIT(CP_RAIL_DECL_LOAD), false},
    {"supply_pin", FIELD_OTHER, BIT(CP_RAIL_DECL_PORT), false},
    {"exclusive", FIELD_REASON, BIT(CP_RAIL_DECL_INTERFACE), false},
    {"mating_part", FIELD_OTHER, BIT(CP_RAIL_DECL_CONNECTOR), true},
    {"contacts", FIELD_CONTACTS, BIT(CP_RAIL_DECL_CONNECTOR), true},
    {"first", FIELD_NET, BIT(CP_RAIL_DECL_SEQUENCE), true},
    {"then", FIELD_OTHER, BIT(CP_RAIL_DECL_SEQUENCE), true},
    {"requirements", FIELD_REQUIREMENTS, BIT(CP_RAIL_DECL_RAIL)
         | BIT(CP_RAIL_DECL_INTERFACE) | BIT(CP_RAIL_DECL_SEQUENCE), false},
    {"evidence", FIELD_EVIDENCE, BIT(CP_RAIL_DECL_RAIL)
         | BIT(CP_RAIL_DECL_SOURCE) | BIT(CP_RAIL_DECL_INTERFACE)
         | BIT(CP_RAIL_DECL_PORT) | BIT(CP_RAIL_DECL_CONNECTOR)
         | BIT(CP_RAIL_DECL_SEQUENCE), false},
    {"net", FIELD_NET, BIT(CP_RAIL_DECL_EXCLUSION), false},
    {"requirement", FIELD_OTHER, BIT(CP_RAIL_DECL_EXCLUSION), false},
    {"check", FIELD_AFTER, BIT(CP_RAIL_DECL_EXCLUSION), false},
    {"reason", FIELD_REASON, BIT(CP_RAIL_DECL_EXCLUSION), true},
    {"review", FIELD_REVIEW, (unsigned)KIND_BIT_ALL, false}
};

/* Statements */

static bool read_case(const Loader *l, int node, unsigned *mask)
{
    static const char *const words[] = {"", "nominal", "worst_case",
                                        "transient", NULL};
    unsigned word = 0U;
    if (!read_word(l, node, words, &word) || word == 0U) {
        return false;
    }
    unsigned bit = 1U << (word - 1U);
    if ((*mask & bit) != 0U) {
        return fail(l, node, "duplicate_case");
    }
    *mask |= bit;
    return true;
}

static bool read_cases(const Loader *l, int object, unsigned *mask)
{
    int array = cp_json_tree_member(l->tree, object, "cases");
    if (array < 0) {
        return fail(l, object, "missing_field");
    }
    const CpJsonNode *node = of_kind(l, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (node == NULL) {
        return fail(l, array, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read_case(l, child, mask)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return *mask != 0U ? true : fail(l, array, "missing_field");
}

typedef struct {
    const char *key;
    int64_t *value;
    bool *present;
} Bound;

static bool read_unit(const Loader *l, int object, CpDimension wanted, // NOLINT(bugprone-easily-swappable-parameters)
                      CpUnit *unit)
{
    char word[CP_PART_NAME_CAP] = {0};
    int node = cp_json_tree_member(l->tree, object, "unit");
    if (wanted == CP_DIM_NONE) {
        return node < 0 ? true : fail(l, node, "unsupported_field");
    }
    if (node < 0) {
        return fail(l, object, "missing_field");
    }
    CpDimension found = CP_DIM_NONE;
    if (!copy_text(l, node, TEXT_TOKEN, word, sizeof word)) {
        return false;
    }
    return cp_unit_parse(word, unit) && cp_unit_dimension(*unit, &found)
            && found == wanted
        ? true : fail(l, node, "invalid_unit");
}

static bool read_bound(const Loader *l, int node, CpUnit unit, int64_t *out)
{
    CpQuantity quantity = {0, unit};
    if (!read_ratio(l, node, &quantity.value_micro)) {
        return false;
    }
    if (unit == CP_UNIT_NONE) {
        *out = quantity.value_micro;
        return true;
    }
    return cp_quantity_canonical(&quantity, out)
        ? true : fail(l, node, "invalid_number");
}

/* value sets both bounds. min and max set one bound each. */
static bool read_bounds(const Loader *l, int object, CpRailStatement *s)
{
    int64_t value = 0;
    bool stated = false;
    const Bound bounds[] = {{"value", &value, &stated},
                            {"min", &s->low, &s->has_low},
                            {"max", &s->high, &s->has_high}};
    CpUnit unit = CP_UNIT_NONE;
    for (size_t i = 0U; i < COUNT_OF(bounds); ++i) {
        int node = cp_json_tree_member(l->tree, object, bounds[i].key);
        if (node < 0) {
            continue;
        }
        if (unit == CP_UNIT_NONE
            && !read_unit(l, object, slots[s->slot].dimension, &unit)) {
            return false;
        }
        if (!read_bound(l, node, unit, bounds[i].value)) {
            return false;
        }
        *bounds[i].present = true;
    }
    if (stated && (s->has_low || s->has_high)) {
        return fail(l, object, "conflicting_fields");
    }
    if (stated) {
        s->low = value;
        s->high = value;
        s->has_low = true;
        s->has_high = true;
    }
    if (s->has_low && s->has_high && s->low > s->high) {
        return fail(l, object, "contradictory_range");
    }
    return true;
}

/* Copy one member if it is present. */
static bool optional_text(const Loader *l, int object, const char *key, // NOLINT(bugprone-easily-swappable-parameters)
                          char *out, size_t cap)
{
    int node = cp_json_tree_member(l->tree, object, key);
    return node < 0 ? true : copy_text(l, node, TEXT_FREE, out, cap);
}

static bool known(const Loader *l, int object, const char *const *keys,
                  size_t count)
{
    const CpJsonNode *node = of_kind(l, object, CP_JSON_TOKEN_OBJECT_BEGIN);
    if (node == NULL) {
        return fail(l, object, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        bool found = false;
        for (size_t k = 0U; k < count && !found; ++k) {
            found = cp_text_is(cp_json_tree_key(l->tree, child), keys[k]);
        }
        if (!found) {
            return fail(l, child, "unsupported_field");
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

static bool read_rating(const Loader *l, int object, CpRailStatement *s)
{
    static const char *const keys[] = {"parameter", "conditions"};
    int node = cp_json_tree_member(l->tree, object, "rating");
    if (node < 0) {
        return true;
    }
    if (!known(l, node, keys, COUNT_OF(keys))
        || !optional_text(l, node, "parameter", s->rating, sizeof s->rating)
        || !optional_text(l, node, "conditions", s->rating_conditions,
                          sizeof s->rating_conditions)) {
        return false;
    }
    if (s->scaled) {
        return fail(l, node, "conflicting_fields");
    }
    return s->rating[0] != '\0' && s->rating_conditions[0] != '\0'
        ? true : fail(l, node, "missing_field");
}

static bool read_scaled(const Loader *l, int object, CpRailStatement *s)
{
    int node = cp_json_tree_member(l->tree, object, "of_supply");
    if (node < 0) {
        return true;
    }
    if (s->slot < CP_RAIL_VOH || s->slot > CP_RAIL_UNPOWERED_MAX) {
        return fail(l, node, "unsupported_field");
    }
    s->scaled = true;
    if (!read_ratio(l, node, &s->of_supply)) {
        return false;
    }
    return s->of_supply >= 0 && s->of_supply <= (int64_t)MICRO
        ? true : fail(l, node, "invalid_value");
}

static bool range_ok(const CpRailStatement *s)
{
    if (!slots[s->slot].negative
        && ((s->has_low && s->low < 0) || (s->has_high && s->high < 0))) {
        return false;
    }
    return (bool)(s->slot != CP_RAIL_EFFICIENCY
        || ((!s->has_low || (s->low > 0 && s->low <= (int64_t)MICRO))
            && (!s->has_high || (s->high > 0 && s->high <= (int64_t)MICRO))));
}

static bool read_statement(const Loader *l, int node, CpRailSlot slot) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char *const keys[] = {"cases", "value", "min", "max", "unit",
        "of_supply", "rating", "conditions", "evidence"};
    CpRailModel *m = l->model;
    if (m->statement_count >= (size_t)CP_RAIL_MAX_STATEMENTS) {
        return fail(l, node, "limit_exceeded");
    }
    CpRailStatement *s = &m->statements[m->statement_count];
    s->slot = slot;
    if (!known(l, node, keys, COUNT_OF(keys))
        || !read_cases(l, node, &s->cases) || !read_bounds(l, node, s)
        || !read_scaled(l, node, s) || !read_rating(l, node, s)
        || !optional_text(l, node, "conditions", s->conditions,
                          sizeof s->conditions)
        || !optional_text(l, node, "evidence", s->evidence,
                          sizeof s->evidence)) {
        return false;
    }
    if (!range_ok(s)) {
        return fail(l, node, "invalid_value");
    }
    m->statement_count++;
    return true;
}

/* One statement, or an array of statements for different cases. */
static bool read_slot(const Loader *l, int node, CpRailSlot slot)
{
    const CpJsonNode *array = of_kind(l, node, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (array == NULL) {
        return read_statement(l, node, slot);
    }
    int child = array->first;
    for (size_t i = 0U; i < array->count && child >= 0; ++i) {
        if (!read_statement(l, child, slot)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

/* Contacts and reviews */

static bool read_contact(const Loader *l, int node, CpRailDeclaration *d)
{
    static const char *const keys[] = {"pin", "net", "role", "mate_pin",
                                       "mate_role"};
    CpRailModel *m = l->model;
    int at[COUNT_OF(keys)];
    if (m->contact_count >= (size_t)CP_RAIL_MAX_CONTACTS) {
        return fail(l, node, "limit_exceeded");
    }
    if (!known(l, node, keys, COUNT_OF(keys))) {
        return false;
    }
    for (size_t i = 0U; i < COUNT_OF(keys); ++i) {
        at[i] = cp_json_tree_member(l->tree, node, keys[i]);
        if (at[i] < 0 && i != 1U) {
            return fail(l, node, "missing_field");
        }
    }
    CpRailContact *c = &m->contacts[m->contact_count];
    unsigned role = 0U;
    unsigned mate = 0U;
    if (!copy_text(l, at[0], TEXT_TOKEN, c->pin, sizeof c->pin)
        || (at[1] >= 0
            && !copy_text(l, at[1], TEXT_TOKEN, c->net, sizeof c->net))
        || !read_word(l, at[2], contact_names, &role)
        || !copy_text(l, at[3], TEXT_TOKEN, c->mate_pin, sizeof c->mate_pin)
        || !read_word(l, at[4], contact_names, &mate)) {
        return false;
    }
    c->role = (CpRailContactRole)role;
    c->mate_role = (CpRailContactRole)mate;
    if ((c->net[0] == '\0') != (c->role == CP_RAIL_CONTACT_OPEN)) {
        return fail(l, node, "conflicting_fields");
    }
    for (size_t i = 0U; i < d->contacts.count; ++i) {
        if (cp_text_is(m->contacts[d->contacts.start + i].pin, c->pin)) {
            return fail(l, node, "duplicate_pin");
        }
    }
    m->contact_count++;
    d->contacts.count++;
    return true;
}

static bool read_review(const Loader *l, int node, CpRailDeclaration *d)
{
    static const char *const keys[] = {"reviewer", "date", "digest"};
    if (!known(l, node, keys, COUNT_OF(keys))
        || !optional_text(l, node, keys[0], d->reviewer, sizeof d->reviewer)
        || !optional_text(l, node, keys[1], d->date, sizeof d->date)
        || !optional_text(l, node, keys[2], d->stated_digest,
                          sizeof d->stated_digest)) {
        return false;
    }
    if (d->date[0] != '\0' && !cp_part_date_ok(d->date)) {
        return fail(l, node, "invalid_date");
    }
    return d->stated_digest[0] == '\0' || cp_part_hash_ok(d->stated_digest)
        ? true : fail(l, node, "invalid_digest");
}

/* Declarations */

static bool read_text_field(const Loader *l, int node, FieldKind kind, // NOLINT(bugprone-easily-swappable-parameters)
                            CpRailDeclaration *d)
{
    switch (kind) {
    case FIELD_ID:
        return copy_text(l, node, TEXT_TOKEN, d->id, sizeof d->id);
    case FIELD_NET:
        return copy_text(l, node, TEXT_TOKEN, d->net, sizeof d->net);
    case FIELD_OTHER:
        return copy_text(l, node, d->kind == CP_RAIL_DECL_CONNECTOR
            ? TEXT_FREE : TEXT_TOKEN, d->other, sizeof d->other);
    case FIELD_AFTER:
        return copy_text(l, node, TEXT_TOKEN, d->after, sizeof d->after);
    case FIELD_REASON:
        return copy_text(l, node, TEXT_FREE, d->reason, sizeof d->reason);
    case FIELD_EVIDENCE:
    default:
        return copy_text(l, node, TEXT_FREE, d->evidence, sizeof d->evidence);
    }
}

static bool read_component(const Loader *l, int node, CpRailDeclaration *d)
{
    d->components.start = l->model->name_count;
    if (!read_name(l, node, &d->components)) {
        return false;
    }
    return d->kind != CP_RAIL_DECL_CONNECTOR
        || copy_text(l, node, TEXT_TOKEN, d->id, sizeof d->id);
}

static bool read_field(const Loader *l, int node, FieldKind kind,
                       CpRailDeclaration *d)
{
    switch (kind) {
    case FIELD_CHOICE:
        return read_word(l, node, choice_words(d->kind), &d->choice);
    case FIELD_COMPONENT:
        return read_component(l, node, d);
    case FIELD_COMPONENTS:
        return read_names(l, node, &d->components);
    case FIELD_PINS:
        return read_names(l, node, &d->pins);
    case FIELD_INPUTS:
        return read_names(l, node, &d->inputs);
    case FIELD_NETS:
        return read_names(l, node, &d->nets);
    case FIELD_REQUIREMENTS:
        return read_names(l, node, &d->requirements);
    case FIELD_CONTACTS:
        d->contacts.start = l->model->contact_count;
        return read_items(l, node, read_contact, d);
    case FIELD_REVIEW:
        return read_review(l, node, d);
    case FIELD_ID:
    case FIELD_NET:
    case FIELD_OTHER:
    case FIELD_AFTER:
    case FIELD_REASON:
    case FIELD_EVIDENCE:
    default:
        return read_text_field(l, node, kind, d);
    }
}

static bool read_member(const Loader *l, int node, CpRailDeclaration *d)
{
    const char *key = cp_json_tree_key(l->tree, node);
    for (size_t i = 0U; i < COUNT_OF(fields); ++i) {
        if ((fields[i].kinds & BIT(d->kind)) != 0U
            && cp_text_is(fields[i].key, key)) {
            return read_field(l, node, fields[i].kind, d);
        }
    }
    for (size_t i = 0U; i < COUNT_OF(slots); ++i) {
        if ((slots[i].kinds & BIT(d->kind)) != 0U
            && cp_text_is(slots[i].name, key)) {
            return read_slot(l, node, (CpRailSlot)i);
        }
    }
    return fail(l, node, "unsupported_field");
}

static bool has_required(const Loader *l, int object,
                         const CpRailDeclaration *d)
{
    for (size_t i = 0U; i < COUNT_OF(fields); ++i) {
        if (fields[i].required && (fields[i].kinds & BIT(d->kind)) != 0U
            && cp_json_tree_member(l->tree, object, fields[i].key) < 0) {
            return fail(l, object, "missing_field");
        }
    }
    unsigned subjects = (d->net[0] != '\0' ? 1U : 0U)
        + (d->other[0] != '\0' ? 1U : 0U) + (d->after[0] != '\0' ? 1U : 0U);
    if (d->kind == CP_RAIL_DECL_EXCLUSION
        && (subjects != 1U || (d->after[0] != '\0'
                               && !cp_text_is(d->after, "sequence")))) {
        return fail(l, object, "conflicting_fields");
    }
    if (d->kind == CP_RAIL_DECL_SOURCE
        && (d->choice == (unsigned)CP_RAIL_EXTERNAL) != (d->inputs.count == 0U)) {
        return fail(l, object, "conflicting_fields");
    }
    return true;
}

/* A load without a current states a reason and no current. */
static bool load_consistent(const Loader *l, int object,
                            const CpRailDeclaration *d)
{
    if (d->kind != CP_RAIL_DECL_LOAD
        || cp_json_tree_member(l->tree, object, "no_load") < 0) {
        return true;
    }
    bool good = (bool)(d->reason[0] != '\0');
    for (size_t i = 0U; i < d->statements.count; ++i) {
        good = (bool)(good && l->model->statements[d->statements.start + i].slot
                              > CP_RAIL_PEAK);
    }
    return good ? true : fail(l, object, "conflicting_fields");
}

static bool read_declaration(const Loader *l, int node, CpRailDeclKind kind) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpRailModel *m = l->model;
    const CpJsonNode *object = of_kind(l, node, CP_JSON_TOKEN_OBJECT_BEGIN);
    if (object == NULL) {
        return fail(l, node, "malformed_field");
    }
    if (m->count >= (size_t)CP_RAIL_MAX_DECLARATIONS) {
        return fail(l, node, "limit_exceeded");
    }
    CpRailDeclaration *d = &m->items[m->count];
    d->kind = kind;
    d->statements.start = m->statement_count;
    int child = object->first;
    for (size_t i = 0U; i < object->count && child >= 0; ++i) {
        if (!read_member(l, child, d)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    d->statements.count = m->statement_count - d->statements.start;
    if (!has_required(l, node, d) || !load_consistent(l, node, d)) {
        return false;
    }
    if (kind == CP_RAIL_DECL_EXCLUSION) {
        (void)cp_copy(d->id, sizeof d->id,
                      d->net[0] != '\0' ? d->net
                      : d->other[0] != '\0' ? d->other : d->after);
    }
    if (cp_rail_find(m, kind, d->id) >= 0) {
        return fail(l, node, "duplicate_id");
    }
    d->hash = 14695981039346656037ULL;
    cp_part_digest_text(&d->hash, kind_names[kind]);
    cp_part_digest_json(&d->hash, l->tree, node, "review");
    m->count++;
    return true;
}

static bool read_declarations(const Loader *l, CpRailDeclKind kind)
{
    static const size_t limits[CP_RAIL_DECL_COUNT] = {CP_RAIL_MAX_RAILS,
        CP_RAIL_MAX_RETURNS, CP_RAIL_MAX_RAILS, CP_RAIL_MAX_DECLARATIONS,
        CP_RAIL_MAX_DECLARATIONS, CP_RAIL_MAX_DECLARATIONS,
        CP_RAIL_MAX_DECLARATIONS, CP_RAIL_MAX_DECLARATIONS,
        CP_RAIL_MAX_DECLARATIONS};
    int array = cp_json_tree_member(l->tree, 0, array_names[kind]);
    if (array < 0) {
        return true;
    }
    const CpJsonNode *node = of_kind(l, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (node == NULL) {
        return fail(l, array, "malformed_field");
    }
    if (node->count > limits[kind]) {
        return fail(l, array, "limit_exceeded");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read_declaration(l, child, kind)) {
            return false;
        }
        child = cp_json_tree_node(l->tree, child)->next;
    }
    return true;
}

static bool read_path(const Loader *l, const char *key,
                      char out[CP_PLAN_FILE_CAP])
{
    int node = cp_json_tree_member(l->tree, 0, key);
    if (node < 0) {
        return fail(l, 0, "missing_field");
    }
    if (!copy_text(l, node, TEXT_FREE, out, (size_t)CP_PLAN_FILE_CAP)) {
        return false;
    }
    return cp_is_relative_name(out) ? true : fail(l, node, "invalid_path");
}

static bool read_document(const Loader *l)
{
    static const char *const keys[] = {"schema", "plan", "requirements",
        "cases", "rails", "returns", "sources", "loads", "interfaces", "ports",
        "connectors", "sequences", "out_of_scope"};
    char schema[CP_PART_NAME_CAP] = {0};
    if (!known(l, 0, keys, COUNT_OF(keys))) {
        return false;
    }
    int node = cp_json_tree_member(l->tree, 0, "schema");
    if (node < 0) {
        return fail(l, 0, "missing_field");
    }
    if (!copy_text(l, node, TEXT_TOKEN, schema, sizeof schema)) {
        return false;
    }
    if (!cp_text_is(schema, COPPERLINE_RAIL_MODEL_SCHEMA)) {
        return fail(l, node, "unsupported_schema");
    }
    if (!read_path(l, "plan", l->model->plan)
        || !read_path(l, "requirements", l->model->requirements)
        || !read_cases(l, 0, &l->model->cases)) {
        return false;
    }
    for (int i = 0; i < CP_RAIL_DECL_COUNT; ++i) {
        if (!read_declarations(l, (CpRailDeclKind)i)) {
            return false;
        }
    }
    return true;
}

bool cp_rail_model_load(const char *text, size_t len, CpJsonTree *tree,
                        CpRailModel *model, CpPlanError *error)
{
    if (text == NULL || tree == NULL || model == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(model, sizeof *model);
    cp_zero_bytes(error, sizeof *error);
    const Loader loader = {tree, model, error};
    CpJsonTreeStatus status = cp_json_tree_parse(tree, text, len);
    if (status != CP_JSON_TREE_OK) {
        return fail(&loader, tree->error_node < 0 ? 0 : tree->error_node,
            status == CP_JSON_TREE_LIMIT ? "limit_exceeded"
            : status == CP_JSON_TREE_DUPLICATE_KEY ? "duplicate_field"
                                                   : "invalid_json");
    }
    return read_document(&loader);
}
