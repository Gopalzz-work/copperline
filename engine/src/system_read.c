#include "system_internal.h"
#include "part_record.h"
#include "requirements_input.h"
#include "text.h"

bool cp_system_refuse(CpError *error, const CpSystemRefusal *refusal)
{
    if (error == NULL || refusal == NULL) {
        return false;
    }
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    for (size_t i = 0U; i < (size_t)CP_SYSTEM_REFUSAL_PARTS
                        && refusal->parts[i] != NULL; ++i) {
        cp_text_add(&text, refusal->parts[i]);
    }
    cp_error_set(error, refusal->status, refusal->category, refusal->reason,
                 message, refusal->recovery);
    return false;
}

static bool is_letter(char c)
{
    return (bool)((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                  || c == '_');
}

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

/* Return the number of characters of the name at the start of the text. */
static size_t name_length(const char *text)
{
    size_t at = 0U;
    if (!is_letter(text[0])) {
        return 0U;
    }
    while (is_letter(text[at]) || is_digit(text[at])) {
        at++;
    }
    return at;
}

/* Return the number of characters of [digits], or 0. */
static size_t index_length(const char *text)
{
    size_t at = 1U;
    if (text[0] != '[') {
        return 0U;
    }
    while (is_digit(text[at])) {
        at++;
    }
    return at > 1U && text[at] == ']' ? at + 1U : 0U;
}

bool cp_system_is_identifier(const char *text)
{
    if (text == NULL) {
        return false;
    }
    const size_t length = name_length(text);
    return (bool)(length > 0U && text[length] == '\0');
}

bool cp_system_is_variable(const char *text)
{
    if (text == NULL) {
        return false;
    }
    size_t at = 0U;
    for (size_t part = 0U; part < (size_t)CP_SYSTEM_VARIABLE_CAP; ++part) {
        const size_t length = name_length(&text[at]);
        if (length == 0U) {
            return false;
        }
        at += length;
        at += index_length(&text[at]);
        if (text[at] == '\0') {
            return true;
        }
        if (text[at] != '.') {
            return false;
        }
        at++;
    }
    return false;
}

enum { PATH_CAP = 160 };

bool cp_system_fail(const CpSystemLoader *l, int node, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *text)
{
    char path[PATH_CAP];
    cp_json_tree_path(l->tree, node, path, sizeof path);
    const CpSystemRefusal refusal = {
        CP_STATUS_INPUT, "invalid_input", reason,
        "Correct the scenario file, and run the command again.",
        {path, ": ", text}};
    return cp_system_refuse(l->error, &refusal);
}

bool cp_system_missing(const CpSystemLoader *l, int object, const char *key)
{
    char path[PATH_CAP];
    cp_json_tree_path(l->tree, object, path, sizeof path);
    const CpSystemRefusal refusal = {
        CP_STATUS_INPUT, "missing_information", "missing_information",
        "State the member in the scenario file, and run the command again.",
        {path, ": the member ", key, " is not stated."}};
    return cp_system_refuse(l->error, &refusal);
}

bool cp_system_is_kind(const CpSystemLoader *l, int node, // NOLINT(bugprone-easily-swappable-parameters)
                       CpJsonTokenKind kind)
{
    const CpJsonNode *found = cp_json_tree_node(l->tree, node);
    return (bool)(found != NULL && found->kind == kind);
}

bool cp_system_known(const CpSystemLoader *l, int object,
                     const char *const *keys, size_t count)
{
    const CpJsonNode *node = cp_json_tree_node(l->tree, object);
    if (node == NULL || node->kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return cp_system_fail(l, object, "malformed_field",
                              "An object is necessary.");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        const char *key = cp_json_tree_key(l->tree, child);
        bool known = false;
        for (size_t k = 0U; k < count && !known; ++k) {
            known = cp_text_is(key, keys[k]);
        }
        if (!known) {
            return cp_system_fail(l, child, "unsupported_field",
                                  "The schema does not define this member.");
        }
        child = cp_system_next(l, child);
    }
    return true;
}

int cp_system_need(const CpSystemLoader *l, int object, const char *key)
{
    const int node = cp_json_tree_member(l->tree, object, key);
    if (node < 0) {
        (void)cp_system_missing(l, object, key);
    }
    return node;
}

/* A text of only spaces states nothing. */
static bool is_blank(const char *text)
{
    size_t at = 0U;
    while (text[at] == ' ') {
        at++;
    }
    return (bool)(text[at] == '\0');
}

static bool text_fits(const CpSystemField *field)
{
    const char *text = field->out;
    if (!cp_text_clean(text, field->cap, CP_TEXT_NAME) || is_blank(text)) {
        return false;
    }
    switch (field->kind) {
    case CP_SYSTEM_TEXT_FILE: return cp_is_relative_name(text);
    case CP_SYSTEM_TEXT_VARIABLE: return cp_system_is_variable(text);
    case CP_SYSTEM_TEXT_IDENTIFIER: return cp_system_is_identifier(text);
    case CP_SYSTEM_TEXT_DIGEST: return cp_part_hash_ok(text);
    case CP_SYSTEM_TEXT_ANY:
    default: return true;
    }
}

bool cp_system_copy(const CpSystemLoader *l, int node,
                    const CpSystemField *field)
{
    static const char *const problems[] = {
        "The text is empty or has a control character.",
        "A relative file name below the directory of the scenario is necessary.",
        "A component path such as a.b[1].c is necessary.",
        "A Modelica name of letters, digits and _ is necessary.",
        "A digest is fnv1a64: and 16 lower-case hexadecimal digits."};
    if (!cp_system_is_kind(l, node, CP_JSON_TOKEN_STRING)) {
        return cp_system_fail(l, node, "malformed_field",
                              "A text is necessary.");
    }
    if (!cp_copy(field->out, field->cap, cp_json_tree_text(l->tree, node))) {
        return cp_system_fail(l, node, "limit_exceeded",
                              "The text is too long.");
    }
    return text_fits(field) ? true
        : cp_system_fail(l, node, "invalid_value", problems[field->kind]);
}

bool cp_system_texts(const CpSystemLoader *l, int object,
                     const CpSystemField *fields, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        const int node = cp_system_need(l, object, fields[i].key);
        if (node < 0 || !cp_system_copy(l, node, &fields[i])) {
            return false;
        }
    }
    return true;
}

bool cp_system_list(const CpSystemLoader *l, int object, CpSystemList *list)
{
    const int node = cp_system_need(l, object, list->key);
    if (node < 0) {
        return false;
    }
    if (!cp_system_is_kind(l, node, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        return cp_system_fail(l, node, "malformed_field",
                              "An array is necessary.");
    }
    const CpJsonNode *array = cp_json_tree_node(l->tree, node);
    if (array->count == 0U) {
        return cp_system_missing(l, object, list->key);
    }
    if (array->count > list->cap) {
        return cp_system_fail(l, node, "limit_exceeded",
                              "The array has too many items.");
    }
    list->count = array->count;
    list->first = array->first;
    return true;
}

int cp_system_next(const CpSystemLoader *l, int item)
{
    const CpJsonNode *node = cp_json_tree_node(l->tree, item);
    return node == NULL ? CP_JSON_TREE_NONE : node->next;
}

bool cp_system_value(const CpSystemLoader *l, int object, CpQuantity *out)
{
    char unit[CP_SYSTEM_UNIT_CAP];
    const CpSystemField field = {"unit", unit, sizeof unit,
                                 CP_SYSTEM_TEXT_ANY};
    CpUnit known = CP_UNIT_NONE;
    int64_t steps = 0;
    const int value = cp_system_need(l, object, "value");
    if (value < 0 || !cp_system_texts(l, object, &field, 1U)) {
        return false;
    }
    if (!cp_system_is_kind(l, value, CP_JSON_TOKEN_NUMBER)) {
        return cp_system_fail(l, value, "malformed_field",
                              "A number is necessary.");
    }
    if (!cp_unit_parse(unit, &known)) {
        return cp_system_fail(l, cp_json_tree_member(l->tree, object, "unit"),
                              "invalid_value",
                              "The engine does not know this unit.");
    }
    if (!cp_requirements_parse_quantity(cp_json_tree_text(l->tree, value), unit,
                                        out)
        || !cp_quantity_canonical(out, &steps)) {
        return cp_system_fail(l, value, "invalid_number",
            "The number must be in the range of the unit, without an exponent, and with at most six decimal places.");
    }
    return true;
}

bool cp_system_quantity(const CpSystemLoader *l, int node,
                        CpDimension dimension, CpQuantity *out)
{
    static const char *const keys[] = {"value", "unit"};
    CpDimension found = CP_DIM_NONE;
    if (!cp_system_known(l, node, keys, sizeof keys / sizeof keys[0])
        || !cp_system_value(l, node, out)) {
        return false;
    }
    return cp_unit_dimension(out->unit, &found) && found == dimension ? true
        : cp_system_fail(l, node, "incompatible_unit",
                         "The unit has another dimension than the item needs.");
}

bool cp_system_time(const CpSystemLoader *l, int node, CpQuantity *out)
{
    if (!cp_system_quantity(l, node, CP_DIM_TIME, out)) {
        return false;
    }
    return out->value_micro >= 0 ? true
        : cp_system_fail(l, node, "invalid_value", "The time is negative.");
}
