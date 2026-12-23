#include "layout_obligation_json.h"
#include "text.h"

/* 10^9 base units. A larger value is a mistake in the unit. */
static const int64_t value_max = INT64_C(1000000000000000);

typedef struct {
    const char *name;
    CpOblQuantity quantity;
    int64_t multiply;
    int64_t divide;
} Unit;

/* The first unit of each quantity is its base unit. */
static const Unit unit_table[] = {
    {"count", CP_OBL_COUNT, 1, 1},
    {"mm", CP_OBL_LENGTH, 1, 1},
    {"um", CP_OBL_LENGTH, 1, 1000},
    {"mil", CP_OBL_LENGTH, 254, 10000},
    {"in", CP_OBL_LENGTH, 254, 10},
    {"mm2", CP_OBL_AREA, 1, 1},
    {"ratio", CP_OBL_RATIO, 1, 1},
    {"nH", CP_OBL_INDUCTANCE, 1, 1},
    {"pH", CP_OBL_INDUCTANCE, 1, 1000},
    {"ohm", CP_OBL_RESISTANCE, 1, 1},
    {"mohm", CP_OBL_RESISTANCE, 1, 1000},
    {"V", CP_OBL_VOLTAGE, 1, 1},
    {"mV", CP_OBL_VOLTAGE, 1, 1000},
    {"A/mm2", CP_OBL_DENSITY, 1, 1},
    {"degC", CP_OBL_TEMPERATURE, 1, 1},
    {"A", CP_OBL_CURRENT, 1, 1},
    {"mA", CP_OBL_CURRENT, 1, 1000},
    {"W", CP_OBL_POWER, 1, 1},
    {"mW", CP_OBL_POWER, 1, 1000}
};

static const char height_unit[] = "plane_height";

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_obl_fail(const CpOblReader *r, int node, const char *reason,
                 const char *message)
{
    char where[CP_ERROR_CAP];
    char path[CP_PATH_CAP];
    CpText text;
    cp_text_init(&text, where, sizeof where);
    if (r->line > 0U) {
        cp_text_add(&text, "Line ");
        cp_text_uint(&text, (unsigned long long)r->line);
        cp_text_add(&text, ", ");
    }
    cp_json_tree_path(r->tree, node, path, 160U);
    cp_text_add(&text, path);
    cp_text_add(&text, ": ");
    cp_text_add(&text, message);
    cp_error_set(r->error, CP_STATUS_INPUT, "invalid_input", reason, where,
        "Correct this member and try again. Nothing was changed.");
    return false;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool is_kind(const CpOblReader *r, int index, CpJsonTokenKind kind)
{
    const CpJsonNode *node = cp_json_tree_node(r->tree, index);
    return (bool)(node != NULL && node->kind == kind);
}

bool cp_obl_members(const CpOblReader *r, int object, const char *const *names,
                    size_t count)
{
    const CpJsonNode *node = cp_json_tree_node(r->tree, object);
    if (node == NULL || node->kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return cp_obl_fail(r, object, "invalid_value", "An object is necessary.");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        bool known = false;
        for (size_t k = 0U; k < count && !known; ++k) {
            known = cp_text_is(cp_json_tree_key(r->tree, child), names[k]);
        }
        if (!known) {
            return cp_obl_fail(r, child, "unknown_member",
                "Copperline does not know this member.");
        }
        child = cp_json_tree_node(r->tree, child)->next;
    }
    return true;
}

bool cp_obl_text_valid(const char *text, size_t cap, bool required)
{
    size_t len = 0U;
    if (text == NULL) {
        return (bool)!required;
    }
    while (len < cap && text[len] != '\0') {
        unsigned char c = (unsigned char)text[len];
        if (c < 32U || c == 127U) {
            return false;
        }
        len++;
    }
    return (bool)(len < cap && (len > 0U || !required)
                  && cp_utf8_valid(text, len));
}

static bool missing(const CpOblReader *r, int object, const char *key)
{
    char message[CP_OBL_ID_CAP * 2];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "The member \"");
    cp_text_add(&text, key);
    cp_text_add(&text, "\" is missing.");
    return cp_obl_fail(r, object, "missing_member", message);
}

bool cp_obl_text(const CpOblReader *r, int object, const char *key,
                 bool required, char *out, size_t cap)
{
    int index = cp_json_tree_member(r->tree, object, key);
    out[0] = '\0';
    if (index < 0) {
        return required ? missing(r, object, key) : true;
    }
    if (!is_kind(r, index, CP_JSON_TOKEN_STRING)
        || !cp_obl_text_valid(cp_json_tree_text(r->tree, index), cap, required)
        || !cp_copy(out, cap, cp_json_tree_text(r->tree, index))) {
        return cp_obl_fail(r, index, "invalid_value",
            "The text is empty, too long, or has a control character.");
    }
    return true;
}

bool cp_obl_bool(const CpOblReader *r, int object, const char *key, bool *out)
{
    int index = cp_json_tree_member(r->tree, object, key);
    if (index < 0) {
        return missing(r, object, key);
    }
    *out = is_kind(r, index, CP_JSON_TOKEN_TRUE);
    return *out || is_kind(r, index, CP_JSON_TOKEN_FALSE)
        ? true
        : cp_obl_fail(r, index, "invalid_value", "true or false is necessary.");
}

/* Add one digit. A seventh decimal must be 0. */
static bool add_digit(char digit, int64_t *value, int *decimals)
{
    if (digit < '0' || digit > '9' || *value > value_max) {
        return false;
    }
    if (*decimals >= 6) {
        return (bool)(digit == '0');
    }
    *value = (*value * 10) + (int64_t)(digit - '0');
    *decimals += *decimals < 0 ? 0 : 1;
    return true;
}

/* Read a decimal number into millionths. More than six decimals, an exponent
 * and a value above value_max are refused, so that nothing is rounded. */
static bool parse_micro(const char *text, int64_t *out)
{
    int64_t value = 0;
    int decimals = -1;
    for (size_t i = text[0] == '-' ? 1U : 0U; text[i] != '\0'; ++i) {
        if (text[i] == '.' && decimals < 0) {
            decimals = 0;
        } else if (!add_digit(text[i], &value, &decimals)) {
            return false;
        }
    }
    for (int k = decimals < 0 ? 0 : decimals; k < 6; ++k) {
        if (value > value_max) {
            return false;
        }
        value *= 10;
    }
    *out = text[0] == '-' ? -value : value;
    return (bool)(value <= value_max);
}

bool cp_obl_uint(const CpOblReader *r, int object, const char *key,
                 uint32_t max, uint32_t *out)
{
    int index = cp_json_tree_member(r->tree, object, key);
    int64_t micro = 0;
    if (index < 0) {
        return missing(r, object, key);
    }
    if (!is_kind(r, index, CP_JSON_TOKEN_NUMBER)
        || !parse_micro(cp_json_tree_text(r->tree, index), &micro) || micro < 0
        || micro % CP_OBL_SCALE != 0
        || micro / CP_OBL_SCALE > (int64_t)max) {
        return cp_obl_fail(r, index, "invalid_value",
            "The number is not a whole number in the permitted range.");
    }
    *out = (uint32_t)(micro / CP_OBL_SCALE);
    return true;
}

int cp_obl_array(const CpOblReader *r, int object, const char *key)
{
    int index = cp_json_tree_member(r->tree, object, key);
    if (index < 0) {
        (void)missing(r, object, key);
        return CP_JSON_TREE_NONE;
    }
    if (!is_kind(r, index, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        (void)cp_obl_fail(r, index, "invalid_value", "An array is necessary.");
        return CP_JSON_TREE_NONE;
    }
    return index;
}

/* Convert one number to the base unit, without rounding. */
static bool number_read(const CpOblReader *r, int index, const Unit *unit,
                        int64_t *out)
{
    int64_t micro = 0;
    if (!is_kind(r, index, CP_JSON_TOKEN_NUMBER)
        || !parse_micro(cp_json_tree_text(r->tree, index), &micro)) {
        return cp_obl_fail(r, index, "invalid_value",
            "The number is too large, or has an exponent or more than six decimals.");
    }
    if (micro > value_max / unit->multiply
        || micro < -(value_max / unit->multiply)
        || (micro * unit->multiply) % unit->divide != 0) {
        return cp_obl_fail(r, index, "invalid_value",
            "Copperline cannot store this number exactly. Use another unit.");
    }
    *out = (micro * unit->multiply) / unit->divide;
    return true;
}

/* Find the unit of object. A limit of a length can be in plane heights. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool unit_read(const CpOblReader *r, int object, CpOblQuantity quantity,
                      const Unit **unit, CpOblScale *scale)
{
    int index = cp_json_tree_member(r->tree, object, "unit");
    const char *name = cp_json_tree_text(r->tree, index);
    *unit = NULL;
    if (index < 0) {
        return cp_obl_fail(r, object, "missing_member", "unit");
    }
    if (scale != NULL && quantity == CP_OBL_LENGTH
        && cp_text_is(name, height_unit)) {
        static const Unit heights = {height_unit, CP_OBL_LENGTH, 1, 1};
        *scale = CP_OBL_PLANE_HEIGHTS;
        *unit = &heights;
        return true;
    }
    for (size_t i = 0U; i < sizeof unit_table / sizeof unit_table[0]; ++i) {
        if (unit_table[i].quantity == quantity
            && cp_text_is(name, unit_table[i].name)) {
            *unit = &unit_table[i];
            return true;
        }
    }
    return cp_obl_fail(r, index, "invalid_unit",
        "The unit does not agree with the quantity of the rule.");
}

static bool in_range(const CpOblRule *rule, int64_t value)
{
    bool low = (bool)(value >= 0 || (rule->quantity == CP_OBL_TEMPERATURE
                                     && value >= -value_max));
    bool whole = (bool)(rule->quantity != CP_OBL_COUNT
                        || value % CP_OBL_SCALE == 0);
    return (bool)(low && whole && value <= value_max);
}

bool cp_obl_limit_valid(const CpOblRule *rule, const CpOblLimit *limit)
{
    if (rule == NULL || limit == NULL
        || (limit->scale != CP_OBL_ABSOLUTE
            && (limit->scale != CP_OBL_PLANE_HEIGHTS
                || rule->quantity != CP_OBL_LENGTH))) {
        return false;
    }
    if ((rule->bound == CP_OBL_BOUND_MAX && (!limit->has_max || limit->has_min))
        || (rule->bound == CP_OBL_BOUND_MIN
            && (!limit->has_min || limit->has_max))
        || (!limit->has_min && !limit->has_max)) {
        return false;
    }
    if (limit->scale == CP_OBL_PLANE_HEIGHTS
        && (limit->has_max || limit->min < CP_OBL_SCALE / 10)) {
        return false;
    }
    return (bool)((!limit->has_min || in_range(rule, limit->min))
                  && (!limit->has_max || in_range(rule, limit->max))
                  && (!limit->has_min || !limit->has_max
                      || limit->min <= limit->max));
}

bool cp_obl_limit_read(const CpOblReader *r, int object, const CpOblRule *rule,
                       bool *has, CpOblLimit *limit)
{
    int low = cp_json_tree_member(r->tree, object, "min");
    int high = cp_json_tree_member(r->tree, object, "max");
    const Unit *unit = NULL;
    cp_zero_bytes(limit, sizeof *limit);
    limit->has_min = (bool)(low >= 0);
    limit->has_max = (bool)(high >= 0);
    *has = (bool)(limit->has_min || limit->has_max);
    if (!*has) {
        int alone = cp_json_tree_member(r->tree, object, "unit");
        return alone < 0 ? true
                         : cp_obl_fail(r, alone, "invalid_limit",
                               "A unit without min or max has no meaning.");
    }
    if (!unit_read(r, object, rule->quantity, &unit, &limit->scale)
        || (limit->has_min && !number_read(r, low, unit, &limit->min))
        || (limit->has_max && !number_read(r, high, unit, &limit->max))) {
        return false;
    }
    return cp_obl_limit_valid(rule, limit)
        ? true
        : cp_obl_fail(r, object, "invalid_limit",
            "The limit does not agree with the rule. A rule has a minimum, a maximum or a range, and a count is a whole number.");
}

bool cp_obl_value_read(const CpOblReader *r, int object, CpOblQuantity quantity,
                       int64_t *value)
{
    int index = cp_json_tree_member(r->tree, object, "value");
    const Unit *unit = NULL;
    if (index < 0) {
        return cp_obl_fail(r, object, "missing_member", "value");
    }
    return (bool)(unit_read(r, object, quantity, &unit, NULL)
                  && number_read(r, index, unit, value));
}

void cp_obl_limit_write(CpJsonWriter *w, const CpOblRule *rule,
                        const CpOblLimit *limit)
{
    if (limit->has_min) {
        cp_json_write_micro(w, "min", limit->min);
    }
    if (limit->has_max) {
        cp_json_write_micro(w, "max", limit->max);
    }
    cp_json_write_text(w, "unit", limit->scale == CP_OBL_PLANE_HEIGHTS
        ? height_unit : cp_obl_unit(rule->quantity));
}

void cp_obl_value_write(CpJsonWriter *w, const char *key,
                        // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
                        CpOblQuantity quantity, int64_t value)
{
    cp_json_write_object(w, key);
    cp_json_write_micro(w, "value", value);
    cp_json_write_text(w, "unit", cp_obl_unit(quantity));
    cp_json_write_end(w);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool cp_obl_value_valid(CpOblInputKind kind, int64_t value)
{
    bool negative = (bool)(kind == CP_OBL_INPUT_AMBIENT
                           || kind == CP_OBL_INPUT_POSITION_X
                           || kind == CP_OBL_INPUT_POSITION_Y);
    return (bool)(value <= value_max && value >= (negative ? -value_max : 0));
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool same_word(const char *text, const char *word)
{
    size_t i = 0U;
    for (; word[i] != '\0'; ++i) {
        char c = text[i];
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c + ('a' - 'A'));
        }
        if (c != word[i]) {
            return false;
        }
    }
    return (bool)(text[i] == '\0');
}

bool cp_obl_evidence_valid(const char *evidence)
{
    static const char *const empty[] = {
        "tbd", "tbc", "todo", "none", "unknown", "n/a", "not known", "guess",
        "assumed", "assumption", "estimate", "typical", "rule of thumb"
    };
    size_t letters = 0U;
    if (!cp_obl_text_valid(evidence, (size_t)CP_OBL_TEXT_CAP, true)) {
        return false;
    }
    for (size_t i = 0U; evidence[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)evidence[i];
        bool sign = (bool)(c <= (unsigned char)'/' || c == (unsigned char)'?'
                           || c == (unsigned char)'_');
        letters += sign ? 0U : 1U;
    }
    for (size_t i = 0U; i < sizeof empty / sizeof empty[0]; ++i) {
        if (same_word(evidence, empty[i])) {
            return false;
        }
    }
    return (bool)(letters >= 3U);
}

bool cp_obl_date_valid(const char *text)
{
    static const char shape[] = "dddd-dd-dd";
    unsigned month = 0U;
    unsigned day = 0U;
    for (size_t i = 0U; shape[i] != '\0'; ++i) {
        bool digit = (bool)(text[i] >= '0' && text[i] <= '9');
        if (shape[i] == 'd' ? !digit : text[i] != '-') {
            return false;
        }
    }
    month = ((unsigned)(text[5] - '0') * 10U) + (unsigned)(text[6] - '0');
    day = ((unsigned)(text[8] - '0') * 10U) + (unsigned)(text[9] - '0');
    return (bool)(text[10] == '\0' && month >= 1U && month <= 12U && day >= 1U
                  && day <= 31U);
}

bool cp_obl_hash_read(const CpOblReader *r, int object, const char *key,
                      uint64_t *out)
{
    char text[32] = {0};
    char again[32];
    uint64_t hash = 0U;
    *out = 0U;
    if (cp_json_tree_member(r->tree, object, key) < 0) {
        return true;
    }
    if (!cp_obl_text(r, object, key, true, text, sizeof text)) {
        return false;
    }
    for (size_t i = 8U; i < 24U && text[i] != '\0'; ++i) {
        unsigned digit = (text[i] >= '0' && text[i] <= '9')
            ? (unsigned)(text[i] - '0') : (unsigned)(text[i] - 'a') + 10U;
        hash = (hash << 4U) | (uint64_t)(digit & 15U);
    }
    if (hash == 0U || !cp_hash_format(again, hash) || !cp_text_is(text, again)) {
        return cp_obl_fail(r, cp_json_tree_member(r->tree, object, key),
            "invalid_value",
            "A hash has the form fnv1a64: and 16 hexadecimal digits.");
    }
    *out = hash;
    return true;
}

void cp_obl_hash_write(CpJsonWriter *w, const char *key, uint64_t hash)
{
    char text[32];
    if (cp_hash_format(text, hash)) {
        cp_json_write_text(w, key, text);
    }
}
