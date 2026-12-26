#include "fab_json.h"
#include "gerber_macro.h"
#include "text.h"

bool cp_fab_json_fail(const CpFabJson *json, int node, const char *message)
{
    char path[192];
    char full[CP_ERROR_CAP];
    CpText text;
    cp_json_tree_path(json->tree, node, path, sizeof path);
    cp_text_init(&text, full, sizeof full);
    cp_text_add(&text, json->document);
    cp_text_add(&text, ", ");
    cp_text_add(&text, path);
    cp_text_add(&text, ": ");
    cp_text_add(&text, message);
    cp_error_set(json->error, CP_STATUS_INPUT, "invalid_input", "invalid_document",
                 text.failed ? message : full, "Correct the member and try again.");
    return false;
}

bool cp_fab_json_open(CpFabJson *json, CpJsonTree *tree, const char *text,
                      size_t len, const char *schema)
{
    CpJsonTreeStatus status = cp_json_tree_parse(tree, text, len);
    json->tree = tree;
    if (status != CP_JSON_TREE_OK) {
        const char *reason = status == CP_JSON_TREE_LIMIT
            ? "The document is larger than a documented limit."
            : "The document is not valid JSON, or it has a member two times.";
        return cp_fab_json_fail(json, tree->error_node > 0 ? tree->error_node : 0, reason);
    }
    int node = cp_json_tree_member(tree, 0, "schema");
    if (node == CP_JSON_TREE_NONE || !cp_text_is(cp_json_tree_text(tree, node), schema)) {
        return cp_fab_json_fail(json, 0, "The schema of the document is missing or not the expected one.");
    }
    return true;
}

static bool in_names(const char *names, const char *key)
{
    size_t pos = 0U;
    while (names[pos] != '\0') {
        size_t i = 0U;
        while (names[pos] != '\0' && names[pos] != ' ' && names[pos] == key[i]) {
            pos++;
            i++;
        }
        if ((names[pos] == '\0' || names[pos] == ' ') && key[i] == '\0') {
            return true;
        }
        while (names[pos] != '\0' && names[pos] != ' ') {
            pos++;
        }
        pos += names[pos] == ' ' ? 1U : 0U;
    }
    return false;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool is_kind(const CpFabJson *json, int node, CpJsonTokenKind kind)
{
    const CpJsonNode *item = cp_json_tree_node(json->tree, node);
    return (bool)(item != NULL && item->kind == kind);
}

bool cp_fab_json_known(const CpFabJson *json, int object, const char *names)
{
    if (!is_kind(json, object, CP_JSON_TOKEN_OBJECT_BEGIN)) {
        return cp_fab_json_fail(json, object, "This item must be an object.");
    }
    int node = cp_json_tree_node(json->tree, object)->first;
    while (node != CP_JSON_TREE_NONE) {
        if (!in_names(names, cp_json_tree_key(json->tree, node))) {
            return cp_fab_json_fail(json, node, "The format does not define this member.");
        }
        node = cp_json_tree_node(json->tree, node)->next;
    }
    return true;
}

bool cp_fab_json_text(const CpFabJson *json, int object, const char *key,
                      char *out, size_t cap)
{
    int node = cp_json_tree_member(json->tree, object, key);
    if (node == CP_JSON_TREE_NONE) {
        char message[96];
        CpText text;
        cp_text_init(&text, message, sizeof message);
        cp_text_add(&text, "This item needs the member ");
        cp_text_add(&text, key);
        cp_text_char(&text, '.');
        return cp_fab_json_fail(json, object, message);
    }
    const char *value = cp_json_tree_text(json->tree, node);
    bool open = (bool)(cp_text_is(value, "TBD") || cp_text_is(value, "?"));
    if (!is_kind(json, node, CP_JSON_TOKEN_STRING) || value[0] == '\0' || open
        || !cp_printable(value) || !cp_copy(out, cap, value)) {
        return cp_fab_json_fail(json, node, "This member must be a text that is not empty and not too long.");
    }
    return true;
}

int cp_fab_json_list(const CpFabJson *json, int object, const char *key)
{
    int node = cp_json_tree_member(json->tree, object, key);
    if (node == CP_JSON_TREE_NONE || !is_kind(json, node, CP_JSON_TOKEN_ARRAY_BEGIN)) {
        char message[96];
        CpText text;
        cp_text_init(&text, message, sizeof message);
        cp_text_add(&text, "This item needs the list ");
        cp_text_add(&text, key);
        cp_text_char(&text, '.');
        return cp_fab_json_fail(json, object, message) ? 0 : CP_JSON_TREE_NONE;
    }
    return node;
}

bool cp_fab_json_value(const CpFabJson *json, int node, int32_t *value)
{
    const CpJsonNode *item = cp_json_tree_node(json->tree, node);
    int64_t wide = 0;
    if (!is_kind(json, node, CP_JSON_TOKEN_NUMBER)
        || !cp_gerber_decimal(cp_json_tree_text(json->tree, node), item->text_len, &wide)
        || wide < -(int64_t)CP_GERBER_MAX_NM || wide > (int64_t)CP_GERBER_MAX_NM) {
        return cp_fab_json_fail(json, node,
            "This member must be a decimal number without an exponent, from -1000 to 1000.");
    }
    *value = (int32_t)wide;
    return true;
}

bool cp_fab_json_number(const CpFabJson *json, int object, const char *key,
                        CpFabNumber *number)
{
    int node = cp_json_tree_member(json->tree, object, key);
    number->given = (bool)(node != CP_JSON_TREE_NONE);
    number->value = 0;
    return number->given ? cp_fab_json_value(json, node, &number->value) : true;
}

bool cp_fab_json_date(const char *text)
{
    static const char form[] = "0000-00-00";
    for (size_t i = 0U; i < sizeof form - 1U; ++i) {
        bool digit = (bool)(text[i] >= '0' && text[i] <= '9');
        if (form[i] == '0' ? !digit : text[i] != form[i]) {
            return false;
        }
    }
    int month = ((text[5] - '0') * 10) + (text[6] - '0');
    int day = ((text[8] - '0') * 10) + (text[9] - '0');
    return (bool)(text[sizeof form - 1U] == '\0' && month >= 1 && month <= 12
                  && day >= 1 && day <= 31);
}
