#include "stress_read.h"
#include "requirements_internal.h"
#include "text.h"

/* The values of the stress model. Each number keeps the bounds that the model
 * states. A bound that is absent is missing, and it is not zero. */

enum { MICRO = 1000000, MAX_WORDS = 16, ALL_CASES = 7 };

typedef struct {
    const char *name;
    CpDimension dimension;
    bool negative; /* A value below zero is possible. */
} SlotInfo;

static const SlotInfo slots[CP_STRESS_SLOT_COUNT] = {
    {"voltage.applied", CP_DIM_VOLTAGE, false},
    {"current.applied", CP_DIM_CURRENT, false},
    {"power.applied", CP_DIM_POWER, false},
    {"voltage.limit", CP_DIM_VOLTAGE, false},
    {"current.limit", CP_DIM_CURRENT, false},
    {"power.limit", CP_DIM_POWER, false},
    {"temperature.limit", CP_DIM_TEMPERATURE, true},
    {"voltage.curve", CP_DIM_VOLTAGE, false},
    {"current.curve", CP_DIM_CURRENT, false},
    {"power.curve", CP_DIM_POWER, false},
    {"temperature.thermal_resistance", CP_DIM_NONE, false},
    {"ambient", CP_DIM_TEMPERATURE, true},
    {"reference", CP_DIM_VOLTAGE, false},
    {"output", CP_DIM_VOLTAGE, false},
    {"survives", CP_DIM_VOLTAGE, true},
    {"esd", CP_DIM_VOLTAGE, false},
    {"clamp", CP_DIM_VOLTAGE, true},
    {"pulse_current", CP_DIM_CURRENT, false},
    {"blocks", CP_DIM_VOLTAGE, true},
    {"let_through", CP_DIM_VOLTAGE, true},
    {"fault_current", CP_DIM_CURRENT, false},
    {"path_current", CP_DIM_CURRENT, false},
    {"level", CP_DIM_VOLTAGE, true},
    {"impedance", CP_DIM_RESISTANCE, false}
};

const char *cp_stress_slot_name(CpStressSlot slot)
{
    return (size_t)slot < sizeof slots / sizeof slots[0] ? slots[slot].name : "";
}

CpDimension cp_stress_slot_dimension(CpStressSlot slot)
{
    return (size_t)slot < sizeof slots / sizeof slots[0]
        ? slots[slot].dimension : CP_DIM_NONE;
}

/* Members */

bool cp_stress_fail(const CpStressReader *r, int node, const char *reason)
{
    if (r->error->reason[0] == '\0') {
        CpText text;
        cp_text_init(&text, r->error->reason, sizeof r->error->reason);
        cp_text_add(&text, reason);
        cp_json_tree_path(r->tree, node, r->error->path,
                          sizeof r->error->path);
    }
    return false;
}

static const CpJsonNode *of_kind(const CpStressReader *r, int node, // NOLINT(bugprone-easily-swappable-parameters)
                                 CpJsonTokenKind kind)
{
    const CpJsonNode *found = cp_json_tree_node(r->tree, node);
    return found != NULL && found->kind == kind ? found : NULL;
}

static bool key_known(const char *const *keys, const char *key)
{
    for (size_t i = 0U; i < (size_t)MAX_WORDS && keys[i] != NULL; ++i) {
        if (cp_text_is(keys[i], key)) {
            return true;
        }
    }
    return false;
}

bool cp_stress_known(const CpStressReader *r, int object,
                     const char *const *keys)
{
    const CpJsonNode *node = of_kind(r, object, CP_JSON_TOKEN_OBJECT_BEGIN);
    if (node == NULL) {
        return cp_stress_fail(r, object, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!key_known(keys, cp_json_tree_key(r->tree, child))) {
            return cp_stress_fail(r, child, "unsupported_field");
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

int cp_stress_member(const CpStressReader *r, const CpStressMember *m,
                     bool *ok)
{
    int node = cp_json_tree_member(r->tree, m->object, m->key);
    *ok = true;
    if (node < 0 && m->need == CP_STRESS_NECESSARY) {
        *ok = cp_stress_fail(r, m->object, "missing_field");
    }
    return node;
}

/* Texts */

static const char *clean_text(const CpStressReader *r, int node)
{
    if (of_kind(r, node, CP_JSON_TOKEN_STRING) == NULL) {
        (void)cp_stress_fail(r, node, "malformed_field");
        return NULL;
    }
    const char *text = cp_json_tree_text(r->tree, node);
    if (!cp_text_clean(text, (size_t)CP_JSON_TREE_MAX_BYTES, CP_TEXT_NAME)) {
        (void)cp_stress_fail(r, node, "invalid_value");
        return NULL;
    }
    return text;
}

bool cp_stress_text(const CpStressReader *r, const CpStressMember *m,
                    char *out, size_t cap)
{
    bool ok = true;
    int node = cp_stress_member(r, m, &ok);
    if (node < 0) {
        return ok;
    }
    const char *text = clean_text(r, node);
    if (text == NULL) {
        return false;
    }
    if (cp_part_placeholder(text)) {
        out[0] = '\0';
        return true;
    }
    return cp_copy(out, cap, text) ? true
                                   : cp_stress_fail(r, node, "limit_exceeded");
}

static bool copy_token(const CpStressReader *r, int node, char *out, size_t cap)
{
    const char *text = clean_text(r, node);
    if (text == NULL) {
        return false;
    }
    bool good = (bool)(text[0] != '\0');
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        good = (bool)(good && text[i] > ' ' && text[i] < 127 && text[i] != '"');
    }
    if (!good) {
        return cp_stress_fail(r, node, "invalid_value");
    }
    return cp_copy(out, cap, text) ? true
                                   : cp_stress_fail(r, node, "limit_exceeded");
}

bool cp_stress_token(const CpStressReader *r, const CpStressMember *m,
                     char *out, size_t cap)
{
    bool ok = true;
    int node = cp_stress_member(r, m, &ok);
    return node < 0 ? ok : copy_token(r, node, out, cap);
}

static bool find_word(const CpStressReader *r, int node,
                      const char *const *words, unsigned *out)
{
    char word[CP_PART_NAME_CAP] = {0};
    if (!copy_token(r, node, word, sizeof word)) {
        return false;
    }
    for (unsigned i = 1U; i < (unsigned)MAX_WORDS && words[i] != NULL; ++i) {
        if (cp_text_is(words[i], word)) {
            *out = i;
            return true;
        }
    }
    return cp_stress_fail(r, node, "invalid_value");
}

bool cp_stress_word(const CpStressReader *r, const CpStressMember *m,
                    const char *const *words, unsigned *out)
{
    bool ok = true;
    int node = cp_stress_member(r, m, &ok);
    return node < 0 ? ok : find_word(r, node, words, out);
}

/* Names */

static bool read_name(const CpStressReader *r, int node, CpRailSpan *span)
{
    CpStressModel *m = r->model;
    if (m->name_count >= (size_t)CP_STRESS_MAX_NAMES) {
        return cp_stress_fail(r, node, "limit_exceeded");
    }
    char *name = m->names[m->name_count];
    if (!copy_token(r, node, name, (size_t)CP_STRESS_NAME_CAP)) {
        return false;
    }
    if (span->count == 0U) {
        span->start = m->name_count;
    }
    for (size_t i = 0U; i < span->count; ++i) {
        if (cp_text_is(m->names[span->start + i], name)) {
            return cp_stress_fail(r, node, "duplicate_name");
        }
    }
    m->name_count++;
    span->count++;
    return true;
}

bool cp_stress_add_name(const CpStressReader *r, const CpStressMember *m,
                        CpRailSpan *span)
{
    bool ok = true;
    int node = cp_stress_member(r, m, &ok);
    return node < 0 ? ok : read_name(r, node, span);
}

bool cp_stress_names(const CpStressReader *r, const CpStressMember *m,
                     CpRailSpan *span)
{
    bool ok = true;
    int array = cp_stress_member(r, m, &ok);
    if (array < 0) {
        return ok;
    }
    const CpJsonNode *node = of_kind(r, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (node == NULL || node->count == 0U) {
        return cp_stress_fail(r, array, node == NULL ? "malformed_field"
                                                     : "missing_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read_name(r, child, span)) {
            return false;
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

/* Numbers */

static bool read_micro(const CpStressReader *r, int node, int64_t *out)
{
    const CpJsonNode *number = of_kind(r, node, CP_JSON_TOKEN_NUMBER);
    if (number == NULL) {
        return cp_stress_fail(r, node, "malformed_field");
    }
    return cp_json_number_micro(cp_json_tree_text(r->tree, node),
                                number->text_len, out)
        ? true : cp_stress_fail(r, node, "invalid_number");
}

bool cp_stress_ratio(const CpStressReader *r, const CpStressMember *m,
                     int64_t *out)
{
    bool ok = true;
    int node = cp_stress_member(r, m, &ok);
    return node < 0 ? ok : read_micro(r, node, out);
}

/* The unit of an object. A thermal resistance has the unit K/W and no unit of
 * the requirements. */
static bool read_unit(const CpStressReader *r, int object, CpDimension wanted, // NOLINT(bugprone-easily-swappable-parameters)
                      CpUnit *unit)
{
    char word[CP_PART_NAME_CAP] = {0};
    const CpStressMember member = {object, "unit", CP_STRESS_NECESSARY};
    CpDimension found = CP_DIM_NONE;
    if (!cp_stress_token(r, &member, word, sizeof word)) {
        return false;
    }
    bool good = wanted == CP_DIM_NONE
        ? cp_text_is(word, "K/W")
        : (bool)(cp_unit_parse(word, unit) && cp_unit_dimension(*unit, &found)
                 && found == wanted);
    return good ? true
                : cp_stress_fail(r, cp_json_tree_member(r->tree, object, "unit"),
                                 "invalid_unit");
}

static bool read_value(const CpStressReader *r, int node, CpUnit unit,
                       int64_t *out)
{
    CpQuantity quantity = {0, unit};
    if (!read_micro(r, node, &quantity.value_micro)) {
        return false;
    }
    if (unit == CP_UNIT_NONE) {
        *out = quantity.value_micro;
        return true;
    }
    return cp_quantity_canonical(&quantity, out)
        ? true : cp_stress_fail(r, node, "invalid_number");
}

/* Read the members value, min and max. value sets both bounds. */
static bool read_bounds(const CpStressReader *r, int object, CpUnit unit, // NOLINT(bugprone-easily-swappable-parameters)
                        CpStressNumber *n)
{
    int value = cp_json_tree_member(r->tree, object, "value");
    int low = cp_json_tree_member(r->tree, object, "min");
    int high = cp_json_tree_member(r->tree, object, "max");
    if (value >= 0 && (low >= 0 || high >= 0)) {
        return cp_stress_fail(r, object, "conflicting_fields");
    }
    low = value >= 0 ? value : low;
    high = value >= 0 ? value : high;
    n->has_low = (bool)(low >= 0);
    n->has_high = (bool)(high >= 0);
    if ((n->has_low && !read_value(r, low, unit, &n->low))
        || (n->has_high && !read_value(r, high, unit, &n->high))) {
        return false;
    }
    if (n->has_low && n->has_high && n->low > n->high) {
        return cp_stress_fail(r, object, "contradictory_range");
    }
    bool negative = (bool)((n->has_low && n->low < 0)
                           || (n->has_high && n->high < 0));
    return negative && !slots[n->slot].negative
        ? cp_stress_fail(r, object, "invalid_value") : true;
}

static bool read_case(const CpStressReader *r, int node, unsigned *mask)
{
    static const char *const words[] = {"", "nominal", "worst_case",
                                        "transient", NULL};
    unsigned word = 0U;
    if (!find_word(r, node, words, &word) || word == 0U) {
        return false;
    }
    unsigned bit = 1U << (word - 1U);
    if ((*mask & bit) != 0U) {
        return cp_stress_fail(r, node, "duplicate_case");
    }
    *mask |= bit;
    return true;
}

static bool read_cases(const CpStressReader *r, int object, unsigned *mask)
{
    bool ok = true;
    const CpStressMember member = {object, "cases", CP_STRESS_NECESSARY};
    int array = cp_stress_member(r, &member, &ok);
    const CpJsonNode *node = of_kind(r, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (!ok || node == NULL || node->count == 0U) {
        return cp_stress_fail(r, ok ? array : object, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read_case(r, child, mask)) {
            return false;
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

static bool read_rating(const CpStressReader *r, int object, CpStressNumber *n)
{
    static const char *const keys[] = {"list", "parameter", "conditions", NULL};
    static const char *const lists[] = {"", "recommended", "absolute_maximum",
                                        NULL};
    int node = cp_json_tree_member(r->tree, object, "rating");
    unsigned list = 0U;
    if (node < 0) {
        return true;
    }
    if (!cp_stress_known(r, node, keys)
        || !cp_stress_word(r, &(CpStressMember){node, keys[0],
                                                CP_STRESS_NECESSARY},
                           lists, &list)
        || !cp_stress_text(r, &(CpStressMember){node, keys[1],
                                                CP_STRESS_NECESSARY},
                           n->rating, sizeof n->rating)
        || !cp_stress_text(r, &(CpStressMember){node, keys[2],
                                                CP_STRESS_NECESSARY},
                           n->rating_conditions, sizeof n->rating_conditions)) {
        return false;
    }
    n->list = (CpStressList)list;
    return n->rating[0] != '\0' && n->rating_conditions[0] != '\0'
        ? true : cp_stress_fail(r, node, "missing_field");
}

static bool read_texts(const CpStressReader *r, int object, CpStressNumber *n)
{
    return (bool)(cp_stress_text(r, &(CpStressMember){object, "conditions",
                                                      CP_STRESS_OPTIONAL},
                                 n->conditions, sizeof n->conditions)
        && cp_stress_text(r, &(CpStressMember){object, "evidence",
                                               CP_STRESS_OPTIONAL},
                          n->evidence, sizeof n->evidence));
}

/* The next free number of the model, or NULL. */
static CpStressNumber *next_number(const CpStressReader *r, int node, // NOLINT(bugprone-easily-swappable-parameters)
                                   CpStressSlot slot)
{
    CpStressModel *m = r->model;
    if (m->number_count >= (size_t)CP_STRESS_MAX_NUMBERS) {
        (void)cp_stress_fail(r, node, "limit_exceeded");
        return NULL;
    }
    CpStressNumber *n = &m->numbers[m->number_count];
    n->slot = slot;
    return n;
}

static bool read_number(const CpStressReader *r, int node, CpStressSlot slot)
{
    static const char *const keys[] = {"cases", "value", "min", "max", "unit",
        "rating", "conditions", "evidence", NULL};
    CpStressNumber *n = next_number(r, node, slot);
    CpUnit unit = CP_UNIT_NONE;
    if (n == NULL || !cp_stress_known(r, node, keys)
        || !read_cases(r, node, &n->cases) || !read_rating(r, node, n)) {
        return false;
    }
    bool stated = (bool)(cp_json_tree_member(r->tree, node, "value") >= 0
                         || cp_json_tree_member(r->tree, node, "min") >= 0
                         || cp_json_tree_member(r->tree, node, "max") >= 0
                         || cp_json_tree_member(r->tree, node, "unit") >= 0);
    if (stated && !read_unit(r, node, slots[slot].dimension, &unit)) {
        return false;
    }
    if (!read_bounds(r, node, unit, n) || !read_texts(r, node, n)) {
        return false;
    }
    r->model->number_count++;
    return true;
}

bool cp_stress_numbers(const CpStressReader *r, const CpStressMember *m,
                       CpStressSlot slot)
{
    bool ok = true;
    int node = cp_stress_member(r, m, &ok);
    if (node < 0) {
        return ok;
    }
    const CpJsonNode *array = of_kind(r, node, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (array == NULL) {
        return read_number(r, node, slot);
    }
    int child = array->first;
    for (size_t i = 0U; i < array->count && child >= 0; ++i) {
        if (!read_number(r, child, slot)) {
            return false;
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

/* Curves */

static bool read_point(const CpStressReader *r, int node, CpUnit unit, // NOLINT(bugprone-easily-swappable-parameters)
                       CpRailSpan *span)
{
    static const char *const keys[] = {"temperature", "limit", NULL};
    CpStressModel *m = r->model;
    bool ok = true;
    if (m->point_count >= (size_t)CP_STRESS_MAX_POINTS) {
        return cp_stress_fail(r, node, "limit_exceeded");
    }
    CpStressPoint *point = &m->points[m->point_count];
    if (!cp_stress_known(r, node, keys)
        || !cp_stress_ratio(r, &(CpStressMember){node, keys[0],
                                                 CP_STRESS_NECESSARY},
                            &point->temperature)) {
        return false;
    }
    const CpStressMember limit = {node, keys[1], CP_STRESS_NECESSARY};
    int at = cp_stress_member(r, &limit, &ok);
    if (!ok || !read_value(r, at, unit, &point->limit)) {
        return false;
    }
    bool rising = (bool)(span->count == 0U
        || m->points[m->point_count - 1U].temperature < point->temperature);
    if (!rising || point->limit < 0) {
        return cp_stress_fail(r, node, "invalid_value");
    }
    m->point_count++;
    span->count++;
    return true;
}

static bool read_points(const CpStressReader *r, int object, CpUnit unit, // NOLINT(bugprone-easily-swappable-parameters)
                        CpRailSpan *span)
{
    bool ok = true;
    const CpStressMember member = {object, "points", CP_STRESS_NECESSARY};
    int array = cp_stress_member(r, &member, &ok);
    const CpJsonNode *node = of_kind(r, array, CP_JSON_TOKEN_ARRAY_BEGIN);
    if (!ok || node == NULL || node->count < 2U) {
        return cp_stress_fail(r, ok ? array : object, "malformed_field");
    }
    span->start = r->model->point_count;
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read_point(r, child, unit, span)) {
            return false;
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

bool cp_stress_curve(const CpStressReader *r, const CpStressMember *m,
                     CpStressSlot slot)
{
    static const char *const keys[] = {"against", "points", "unit",
                                       "conditions", "evidence", NULL};
    static const char *const axes[] = {"", "ambient", NULL};
    bool ok = true;
    int node = cp_stress_member(r, m, &ok);
    unsigned axis = 0U;
    CpUnit unit = CP_UNIT_NONE;
    if (node < 0) {
        return ok;
    }
    CpStressNumber *n = next_number(r, node, slot);
    if (n == NULL || !cp_stress_known(r, node, keys)
        || !cp_stress_word(r, &(CpStressMember){node, keys[0],
                                                CP_STRESS_NECESSARY},
                           axes, &axis)
        || !read_unit(r, node, slots[slot].dimension, &unit)
        || !read_points(r, node, unit, &n->points)
        || !read_texts(r, node, n)) {
        return false;
    }
    n->cases = (unsigned)ALL_CASES;
    r->model->number_count++;
    return true;
}

/* Resistors and reviews */

static bool ratio_ok(int64_t ratio)
{
    return (bool)(ratio >= 0 && ratio < (int64_t)MICRO);
}

bool cp_stress_resistor(const CpStressReader *r, const CpStressMember *m,
                        CpStressResistor *out)
{
    static const char *const keys[] = {"value", "unit", "tolerance", "aging",
        "drift_per_k", "reference_temperature", "evidence", NULL};
    bool ok = true;
    int node = cp_stress_member(r, m, &ok);
    CpUnit unit = CP_UNIT_NONE;
    if (node < 0) {
        return ok;
    }
    if (!cp_stress_known(r, node, keys)
        || !read_unit(r, node, CP_DIM_RESISTANCE, &unit)) {
        return false;
    }
    const CpStressMember value = {node, keys[0], CP_STRESS_NECESSARY};
    int at = cp_stress_member(r, &value, &ok);
    if (!ok || !read_value(r, at, unit, &out->value)) {
        return false;
    }
    /* Each part of the tolerance is necessary, so that none counts as zero
     * without a statement. */
    int64_t *const ratios[] = {&out->tolerance, &out->aging, &out->drift,
                               &out->reference};
    for (size_t i = 0U; i < sizeof ratios / sizeof ratios[0]; ++i) {
        const CpStressMember ratio = {node, keys[i + 2U], CP_STRESS_NECESSARY};
        if (!cp_stress_ratio(r, &ratio, ratios[i])) {
            return false;
        }
    }
    if (out->value <= 0 || !ratio_ok(out->tolerance) || !ratio_ok(out->aging)
        || !ratio_ok(out->drift)) {
        return cp_stress_fail(r, node, "invalid_value");
    }
    out->stated = true;
    return cp_stress_text(r, &(CpStressMember){node, keys[6],
                                               CP_STRESS_OPTIONAL},
                          out->evidence, sizeof out->evidence);
}

bool cp_stress_review(const CpStressReader *r, const CpStressMember *m,
                      CpStressDeclaration *d)
{
    static const char *const keys[] = {"reviewer", "date", "digest", NULL};
    bool ok = true;
    int node = cp_stress_member(r, m, &ok);
    if (node < 0) {
        return ok;
    }
    if (!cp_stress_known(r, node, keys)
        || !cp_stress_text(r, &(CpStressMember){node, keys[0],
                                                CP_STRESS_OPTIONAL},
                           d->reviewer, sizeof d->reviewer)
        || !cp_stress_text(r, &(CpStressMember){node, keys[1],
                                                CP_STRESS_OPTIONAL},
                           d->date, sizeof d->date)
        || !cp_stress_text(r, &(CpStressMember){node, keys[2],
                                                CP_STRESS_OPTIONAL},
                           d->stated_digest, sizeof d->stated_digest)) {
        return false;
    }
    if (d->date[0] != '\0' && !cp_part_date_ok(d->date)) {
        return cp_stress_fail(r, node, "invalid_date");
    }
    return d->stated_digest[0] == '\0' || cp_part_hash_ok(d->stated_digest)
        ? true : cp_stress_fail(r, node, "invalid_digest");
}
