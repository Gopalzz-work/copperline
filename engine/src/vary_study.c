#include "vary_study.h"
#include "requirements_input.h"
#include "text.h"

/* The reader of a variation study. */

#define COUNT_OF(items) (sizeof(items) / sizeof((items)[0]))

enum { MAX_KEYS = 16, HASH_START = 8, HASH_DIGITS = 16, SEED_DIGITS = 16,
       RUN_DIGITS = 9 };

typedef struct {
    const CpJsonTree *tree;
    CpVaryStudy *study;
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
        "Correct this member of the study. The format is in docs/variation-study.md.");
    return false;
}

static bool limit(const Reader *r, int node)
{
    return fail(r, node, "limit_exceeded",
                "This item exceeds a documented limit of the study.");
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

/* Members */

static bool missing(const Reader *r, int object, const char *key)
{
    char message[CP_NAME_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "The member ");
    cp_text_add(&text, key);
    cp_text_add(&text, " is missing.");
    return fail(r, object, "missing_member", message);
}

static bool in_list(const char *key, const char *const *keys, size_t count)
{
    bool found = false;
    for (size_t i = 0U; i < count && !found; ++i) {
        found = cp_text_is(key, keys[i]);
    }
    return found;
}

/* The object has each of the first required keys, and no other member than the
 * keys of the list. */
typedef struct {
    const char *const *keys;
    size_t count;
    size_t required;
} Shape;

static bool members(const Reader *r, int object, const Shape *shape)
{
    if (!is_kind(r, object, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        return malformed(r, object);
    }
    const CpJsonNode *node = cp_json_tree_node(r->tree, object);
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!in_list(cp_json_tree_key(r->tree, child), shape->keys,
                     shape->count)) {
            return fail(r, child, "unknown_member",
                        "The format has no member with this name here.");
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    for (size_t i = 0U; i < shape->required; ++i) {
        if (member(r, object, shape->keys[i]) < 0) {
            return missing(r, object, shape->keys[i]);
        }
    }
    return true;
}

typedef bool (*ReadItem)(const Reader *r, int node);

/* An array with one item at least, or none if empty is true. */
static bool items(const Reader *r, int array, bool empty, ReadItem read)
{
    if (!is_kind(r, array, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        return malformed(r, array);
    }
    const CpJsonNode *node = cp_json_tree_node(r->tree, array);
    int child = node->first;
    if (node->count == 0U && !empty) {
        return fail(r, array, "missing_item", "The list has no item.");
    }
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!read(r, child)) {
            return false;
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

/* Texts */

static bool has_mark(const char *text)
{
    size_t i = 0U;
    while (text[i] == ' ') {
        i++;
    }
    return (bool)(text[i] != '\0');
}

static bool plain(const Reader *r, int node, char *out, size_t cap)
{
    if (!is_kind(r, node, CP_JSON_TOKEN_STRING)) {
        return malformed(r, node);
    }
    const char *text = cp_json_tree_text(r->tree, node);
    if (!cp_text_clean(text, (size_t)CP_JSON_TREE_MAX_BYTES, CP_TEXT_NAME)
        || !has_mark(text)) {
        return fail(r, node, "invalid_value",
                    "The text is empty or has a control character.");
    }
    return cp_copy(out, cap, text) ? true : limit(r, node);
}

static bool hash_text(const Reader *r, int node, char out[CP_SIM_HASH_CAP])
{
    static const char start[] = "fnv1a64:";
    bool good = plain(r, node, out, (size_t)CP_SIM_HASH_CAP);
    if (!good) {
        return false;
    }
    for (size_t i = 0U; i < (size_t)HASH_START && good; ++i) {
        good = (bool)(out[i] == start[i]);
    }
    return good && cp_is_hex(&out[HASH_START], (size_t)HASH_DIGITS,
                             (size_t)HASH_DIGITS)
        ? true : fail(r, node, "invalid_value",
                      "The hash is fnv1a64: and 16 hexadecimal digits.");
}

/* Numbers */

/* A whole number without a sign, a point or an exponent. */
static bool whole(const Reader *r, int node, size_t digits, uint64_t *out) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    uint64_t value = 0U;
    if (!is_kind(r, node, CP_JSON_TOKEN_NUMBER)) {
        return malformed(r, node);
    }
    const char *text = cp_json_tree_text(r->tree, node);
    while (i < digits && text[i] >= '0' && text[i] <= '9') {
        value = value * 10U + (uint64_t)(text[i] - '0');
        i++;
    }
    if (text[i] >= '0' && text[i] <= '9') {
        return limit(r, node);
    }
    *out = value;
    return (bool)((i > 0U && text[i] == '\0')
                  || fail(r, node, "invalid_value",
                          "Use a whole number without a sign, a point or an exponent."));
}

static bool number(const Reader *r, int node, CpUnit unit, CpQuantity *out)
{
    if (!is_kind(r, node, CP_JSON_TOKEN_NUMBER)) {
        return malformed(r, node);
    }
    return (bool)(cp_requirements_parse_quantity(
                      cp_json_tree_text(r->tree, node), cp_unit_name(unit),
                      out)
                  || fail(r, node, "invalid_value",
                      "Use a decimal number without an exponent, with at most 13 digits before and 6 digits after the point."));
}

static bool unit_text(const Reader *r, int node, CpUnit *unit)
{
    char text[CP_REQ_CONDITION_CAP];
    return (bool)(plain(r, node, text, sizeof text)
                  && (cp_unit_parse(text, unit)
                      || fail(r, node, "unknown_unit",
                          "The unit is not one of the units of the requirements.")));
}

/* The members value and unit of an object. */
static bool quantity(const Reader *r, int object, CpQuantity *out)
{
    CpUnit unit = CP_UNIT_NONE;
    return (bool)(unit_text(r, member(r, object, "unit"), &unit)
                  && number(r, member(r, object, "value"), unit, out));
}

/* Conditions */

static bool read_condition(const Reader *r, int node)
{
    static const char *const keys[] = {"name", "value", "unit"};
    const Shape shape = {keys, COUNT_OF(keys), COUNT_OF(keys)};
    CpVaryStudy *s = r->study;
    if (s->condition_count >= (size_t)CP_REQ_MAX_CONDITIONS) {
        return limit(r, node);
    }
    CpVaryCondition *c = &s->conditions[s->condition_count];
    if (!members(r, node, &shape)
        || !plain(r, member(r, node, "name"), c->name, sizeof c->name)
        || !quantity(r, node, &c->value)) {
        return false;
    }
    for (size_t i = 0U; i < s->condition_count; ++i) {
        if (cp_text_is(s->conditions[i].name, c->name)) {
            return fail(r, node, "repeated_item",
                        "Two conditions have this name.");
        }
    }
    s->condition_count++;
    return true;
}

/* Parameters */

size_t cp_vary_parameter(const CpVaryStudy *study, const char *component)
{
    for (size_t i = 0U; i < study->parameter_count; ++i) {
        if (cp_text_is(study->parameters[i].component, component)) {
            return i;
        }
    }
    return (size_t)CP_VARY_MAX_PARAMETERS;
}

/* The deviation is from 1/1000 to 10 times the distance of the bounds. A much
 * smaller one gives one value, and a much larger one is a uniform
 * distribution. The bounds are positive, so nothing overflows. */
static bool check_normal(const Reader *r, int node, const CpVaryParameter *p)
{
    const int64_t distance = p->max.value_micro - p->min.value_micro;
    const int64_t deviation = p->deviation.value_micro;
    if (p->mean.value_micro < p->min.value_micro
        || p->mean.value_micro > p->max.value_micro) {
        return fail(r, member(r, node, "mean"), "invalid_distribution",
                    "The mean is outside the bounds.");
    }
    if (deviation <= 0 || deviation < (distance - 1) / 1000 + 1
        || (deviation - 1) / 10 + 1 > distance) {
        return fail(r, member(r, node, "standard_deviation"),
            "invalid_distribution",
            "The standard deviation is from 1/1000 to 10 times the distance of the bounds.");
    }
    return true;
}

static bool read_distribution(const Reader *r, int node, CpVaryParameter *p)
{
    static const char *const keys[] = {"kind", "mean", "standard_deviation"};
    char kind[CP_REQ_CONDITION_CAP];
    if (!is_kind(r, node, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        return malformed(r, node);
    }
    if (member(r, node, "kind") < 0) {
        return missing(r, node, "kind");
    }
    if (!plain(r, member(r, node, "kind"), kind, sizeof kind)) {
        return false;
    }
    const bool normal = cp_text_is(kind, "normal");
    const Shape shape = {keys, normal ? COUNT_OF(keys) : 1U,
                         normal ? COUNT_OF(keys) : 1U};
    if (!normal && !cp_text_is(kind, "uniform")) {
        return fail(r, member(r, node, "kind"), "unsupported_value",
                    "The distribution is uniform or normal.");
    }
    p->kind = normal ? CP_VARY_NORMAL : CP_VARY_UNIFORM;
    p->mean = p->nominal;
    p->deviation = (CpQuantity){INT64_C(0), p->nominal.unit};
    return (bool)(members(r, node, &shape)
        && (!normal
            || (number(r, member(r, node, "mean"), p->nominal.unit, &p->mean)
                && number(r, member(r, node, "standard_deviation"),
                          p->nominal.unit, &p->deviation)
                && check_normal(r, node, p))));
}

static bool check_bounds(const Reader *r, int node, const CpVaryParameter *p)
{
    if (p->min.value_micro <= 0) {
        return fail(r, member(r, node, "min"), "invalid_bounds",
                    "The lower bound is not above 0.");
    }
    if (p->min.value_micro >= p->max.value_micro) {
        return fail(r, member(r, node, "max"), "invalid_bounds",
                    "The lower bound is not below the upper bound.");
    }
    if (p->nominal.value_micro < p->min.value_micro
        || p->nominal.value_micro > p->max.value_micro) {
        return fail(r, member(r, node, "nominal"), "invalid_bounds",
                    "The nominal value is outside the bounds.");
    }
    return p->max.value_micro - p->min.value_micro
            >= (int64_t)CP_VARY_MIN_STEPS ? true
        : fail(r, member(r, node, "unit"), "coarse_unit",
            "A value has steps of a millionth of its unit, and the bounds have less than 1000 steps between them. Use a smaller unit.");
}

static bool read_parameter(const Reader *r, int node)
{
    static const char *const keys[] = {"component", "unit", "nominal", "min",
                                       "max", "distribution", "evidence"};
    const Shape shape = {keys, COUNT_OF(keys), COUNT_OF(keys)};
    CpVaryStudy *s = r->study;
    CpUnit unit = CP_UNIT_NONE;
    if (s->parameter_count >= (size_t)CP_VARY_MAX_PARAMETERS) {
        return limit(r, node);
    }
    CpVaryParameter *p = &s->parameters[s->parameter_count];
    if (!members(r, node, &shape)
        || !plain(r, member(r, node, "component"), p->component,
                  sizeof p->component)
        || !unit_text(r, member(r, node, "unit"), &unit)
        || !number(r, member(r, node, "nominal"), unit, &p->nominal)
        || !number(r, member(r, node, "min"), unit, &p->min)
        || !number(r, member(r, node, "max"), unit, &p->max)
        || !check_bounds(r, node, p)
        || !read_distribution(r, member(r, node, "distribution"), p)
        || !plain(r, member(r, node, "evidence"), p->evidence,
                  sizeof p->evidence)) {
        return false;
    }
    if (cp_vary_parameter(s, p->component)
        < (size_t)CP_VARY_MAX_PARAMETERS) {
        return fail(r, node, "repeated_item",
                    "Two parameters have this component.");
    }
    s->parameter_count++;
    return true;
}

/* Correlation */

static bool pair_end(const Reader *r, int node, size_t *index)
{
    char component[CP_SIM_ID_CAP];
    if (!plain(r, node, component, sizeof component)) {
        return false;
    }
    *index = cp_vary_parameter(r->study, component);
    return *index < (size_t)CP_VARY_MAX_PARAMETERS ? true
        : fail(r, node, "invalid_correlation",
               "The study has no parameter with this component.");
}

static bool pair_ends(const Reader *r, int node, CpVaryPair *pair)
{
    const CpVaryStudy *s = r->study;
    if (!is_kind(r, node, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        return malformed(r, node);
    }
    const CpJsonNode *list = cp_json_tree_node(r->tree, node);
    if (list->count != 2U) {
        return fail(r, node, "invalid_correlation",
                    "A pair has two components.");
    }
    if (!pair_end(r, list->first, &pair->first)
        || !pair_end(r, list->last, &pair->second)) {
        return false;
    }
    bool twice = (bool)(pair->first == pair->second);
    for (size_t i = 0U; i < s->pair_count && !twice; ++i) {
        const CpVaryPair *other = &s->pairs[i];
        twice = (bool)((other->first == pair->first
                        && other->second == pair->second)
                       || (other->first == pair->second
                           && other->second == pair->first));
    }
    return twice ? fail(r, node, "invalid_correlation",
        "A pair has two different components, and each pair is in the list one time.")
        : true;
}

static bool read_pair(const Reader *r, int node)
{
    static const char *const keys[] = {"between", "coefficient"};
    const Shape shape = {keys, COUNT_OF(keys), COUNT_OF(keys)};
    CpVaryStudy *s = r->study;
    CpQuantity value = {INT64_C(0), CP_UNIT_NONE};
    if (s->pair_count >= (size_t)CP_VARY_MAX_PAIRS) {
        return limit(r, node);
    }
    CpVaryPair *pair = &s->pairs[s->pair_count];
    if (!members(r, node, &shape)
        || !pair_ends(r, member(r, node, "between"), pair)
        || !number(r, member(r, node, "coefficient"), CP_UNIT_V, &value)) {
        return false;
    }
    if (value.value_micro == 0
        || value.value_micro >= (int64_t)CP_VARY_PAIR_MICRO
        || value.value_micro <= -(int64_t)CP_VARY_PAIR_MICRO) {
        return fail(r, member(r, node, "coefficient"), "invalid_correlation",
                    "A coefficient is above -1 and below 1, and it is not 0.");
    }
    pair->coefficient = (double)value.value_micro / (double)CP_VARY_PAIR_MICRO;
    s->pair_count++;
    return true;
}

/* A set of pairs can be impossible, for example if two parts follow a third one
 * and are the opposite of each other. */
static bool check_pairs(const Reader *r, int node)
{
    CpVaryFactor factor;
    const CpVaryStudy *s = r->study;
    return (bool)(cp_vary_factor(s->pairs, s->pair_count, s->parameter_count,
                                 &factor)
                  || fail(r, node, "invalid_correlation",
                          "No distribution can have this set of coefficients."));
}

static bool read_correlation(const Reader *r, int node)
{
    static const char *const keys[] = {"assumption", "reason", "pairs"};
    char assumption[CP_REQ_CONDITION_CAP];
    CpVaryStudy *s = r->study;
    if (!is_kind(r, node, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        return malformed(r, node);
    }
    if (member(r, node, "assumption") < 0) {
        return missing(r, node, "assumption");
    }
    if (!plain(r, member(r, node, "assumption"), assumption,
               sizeof assumption)) {
        return false;
    }
    s->correlated = cp_text_is(assumption, "correlated");
    if (!s->correlated && !cp_text_is(assumption, "independent")) {
        return fail(r, member(r, node, "assumption"), "unsupported_value",
                    "The assumption is independent or correlated.");
    }
    const Shape shape = {keys, s->correlated ? 3U : 2U,
                         s->correlated ? 3U : 2U};
    return (bool)(members(r, node, &shape)
        && plain(r, member(r, node, "reason"), s->correlation_reason,
                 sizeof s->correlation_reason)
        && (!s->correlated
            || items(r, member(r, node, "pairs"), false, read_pair))
        && check_pairs(r, node));
}

/* Review */

/* Read YYYY-MM-DD, and check that the calendar has this day. */
static bool date_ok(const char *text)
{
    static const unsigned days[] = {31U, 28U, 31U, 30U, 31U, 30U, 31U, 31U,
                                    30U, 31U, 30U, 31U};
    unsigned value[3] = {0U, 0U, 0U};
    size_t part = 0U;
    size_t i = 0U;
    for (; i < 10U && text[i] != '\0'; ++i) {
        const bool dash = (bool)(i == 4U || i == 7U);
        if (dash ? text[i] != '-' : (text[i] < '0' || text[i] > '9')) {
            return false;
        }
        part += dash ? 1U : 0U;
        value[part] = dash ? 0U
            : value[part] * 10U + (unsigned)(text[i] - '0');
    }
    if (i != 10U || text[i] != '\0' || value[1] < 1U || value[1] > 12U) {
        return false;
    }
    const bool leap = (bool)((value[0] % 4U == 0U && value[0] % 100U != 0U)
                             || value[0] % 400U == 0U);
    return (bool)(value[2] >= 1U
                  && value[2] <= days[value[1] - 1U]
                      + (leap && value[1] == 2U ? 1U : 0U));
}

/* The review is optional. If it is present, each member is necessary. */
static bool read_review(const Reader *r, int node)
{
    static const char *const keys[] = {"reviewer", "date", "digest"};
    const Shape shape = {keys, COUNT_OF(keys), COUNT_OF(keys)};
    CpVaryStudy *s = r->study;
    s->review = CP_VARY_REVIEW_MISSING;
    if (node < 0) {
        return true;
    }
    if (!members(r, node, &shape)
        || !plain(r, member(r, node, "reviewer"), s->reviewer,
                  sizeof s->reviewer)
        || !plain(r, member(r, node, "date"), s->date, sizeof s->date)
        || !hash_text(r, member(r, node, "digest"), s->stated_digest)) {
        return false;
    }
    if (!date_ok(s->date)) {
        return fail(r, member(r, node, "date"), "invalid_value",
                    "The date is not a day in the form YYYY-MM-DD.");
    }
    s->review = cp_hex_equals_ci(&s->stated_digest[HASH_START],
                                 &s->digest[HASH_START])
        ? CP_VARY_REVIEW_CURRENT : CP_VARY_REVIEW_STALE;
    return true;
}

static void hash_text_part(uint64_t *hash, const char *text, size_t length)
{
    unsigned char size[4];
    for (size_t i = 0U; i < sizeof size; ++i) {
        size[i] = (unsigned char)((length >> (8U * i)) & 0xFFU);
    }
    cp_hash_fnv1a_update(hash, size, sizeof size);
    cp_hash_fnv1a_update(hash, (const unsigned char *)text, length);
}

/* Hash each member of the document except the review, which contains this
 * digest. The nodes are in document order, so the review is one range. Each node
 * gives its kind, the number of its children, its key and its text with their
 * lengths, so two different documents never give the same bytes. A number is
 * its text. */
static bool make_digest(const CpJsonTree *tree, char out[CP_SIM_HASH_CAP])
{
    const int skip = cp_json_tree_member(tree, 0, "review");
    int resume = skip < 0 ? 0 : cp_json_tree_node(tree, skip)->next;
    uint64_t hash = 14695981039346656037ULL;
    if (resume < 0) {
        resume = (int)tree->node_count;
    }
    for (int i = 0; i < (int)tree->node_count; ++i) {
        if (i >= skip && i < resume) {
            continue;
        }
        const CpJsonNode *node = cp_json_tree_node(tree, i);
        const size_t count = node->count - (i == 0 && skip >= 0 ? 1U : 0U);
        const unsigned char shape[4] = {(unsigned char)node->kind,
            (unsigned char)(count & 0xFFU),
            (unsigned char)((count >> 8U) & 0xFFU),
            (unsigned char)((count >> 16U) & 0xFFU)};
        const char *key = i == 0 ? "" : cp_json_tree_key(tree, i);
        size_t length = 0U;
        while (key[length] != '\0') {
            length++;
        }
        cp_hash_fnv1a_update(&hash, shape, sizeof shape);
        hash_text_part(&hash, key, length);
        hash_text_part(&hash, cp_json_tree_text(tree, i), node->text_len);
    }
    return cp_hash_format(out, hash);
}

/* Study */

static bool read_point(const Reader *r, int node)
{
    char text[CP_REQ_CONDITION_CAP];
    if (!plain(r, node, text, sizeof text)) {
        return false;
    }
    for (int i = 0; i < (int)CP_OPERATING_COUNT; ++i) {
        if (cp_text_is(text, cp_operating_point_name((CpOperatingPoint)i))) {
            r->study->point = (CpOperatingPoint)i;
            return true;
        }
    }
    return fail(r, node, "unsupported_value",
                "The operating point is nominal, worst_case or transient.");
}

static bool read_budget(const Reader *r)
{
    const int seed = member(r, 0, "seed");
    const int runs = member(r, 0, "runs");
    uint64_t count = 0U;
    if (!whole(r, seed, (size_t)SEED_DIGITS, &r->study->seed)
        || !whole(r, runs, (size_t)RUN_DIGITS, &count)) {
        return false;
    }
    if (r->study->seed > UINT64_C(9007199254740991)) {
        return limit(r, seed);
    }
    if (count == 0U) {
        return fail(r, runs, "invalid_value", "A study has one run at least.");
    }
    if (count > (uint64_t)CP_VARY_MAX_RUNS) {
        return fail(r, runs, "limit_exceeded",
                    "A study has at most 1000 runs.");
    }
    r->study->runs = (size_t)count;
    return true;
}

static bool read_tolerance(const Reader *r, int node)
{
    static const char *const keys[] = {"value", "unit"};
    const Shape shape = {keys, COUNT_OF(keys), COUNT_OF(keys)};
    CpQuantity *out = &r->study->replay_tolerance;
    if (!members(r, node, &shape) || !quantity(r, node, out)) {
        return false;
    }
    return out->value_micro >= 0 ? true
        : fail(r, member(r, node, "value"), "invalid_value",
               "The tolerance is negative.");
}

static bool read_schema(const Reader *r)
{
    static const char *const keys[] = {"schema", "bench", "test",
        "operating_point", "conditions", "parameters", "correlation", "seed",
        "runs", "replay_tolerance", "review"};
    const Shape shape = {keys, COUNT_OF(keys), COUNT_OF(keys) - 1U};
    char schema[CP_NAME_CAP];
    if (!members(r, 0, &shape)
        || !plain(r, member(r, 0, "schema"), schema, sizeof schema)) {
        return false;
    }
    return cp_text_is(schema, "copperline.variation-study.v1") ? true
        : fail(r, member(r, 0, "schema"), "unsupported_schema",
               "The schema must be copperline.variation-study.v1.");
}

static bool read_study(const Reader *r)
{
    CpVaryStudy *s = r->study;
    if (!read_schema(r) || !make_digest(r->tree, s->digest)
        || !hash_text(r, member(r, 0, "bench"), s->bench_hash)
        || !plain(r, member(r, 0, "test"), s->test, sizeof s->test)
        || !read_point(r, member(r, 0, "operating_point"))
        || !items(r, member(r, 0, "conditions"), true, read_condition)
        || !items(r, member(r, 0, "parameters"), false, read_parameter)) {
        return false;
    }
    if (s->condition_count + s->parameter_count
        > (size_t)CP_SIM_MAX_SETTINGS) {
        return fail(r, member(r, 0, "parameters"), "limit_exceeded",
            "The conditions and the parameters together are more than 18.");
    }
    return (bool)(read_correlation(r, member(r, 0, "correlation"))
                  && read_budget(r)
                  && read_tolerance(r, member(r, 0, "replay_tolerance"))
                  && read_review(r, member(r, 0, "review")));
}

bool cp_vary_study_read(const char *text, size_t length, CpJsonTree *tree,
                        CpVaryStudy *study, CpError *error)
{
    if (text == NULL || tree == NULL || study == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(study, sizeof *study);
    const Reader r = {tree, study, error};
    const CpJsonTreeStatus status = cp_json_tree_parse(tree, text, length);
    const int node = tree->error_node;
    switch (status) {
    case CP_JSON_TREE_OK:
        return read_study(&r);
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
