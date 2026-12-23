#include "reference_json.h"
#include "part_record.h"
#include "requirements_internal.h"
#include "text.h"

static const uint64_t HASH_START = 14695981039346656037ULL;

/* The cut of a long path keeps its start. */
static void put(char *out, size_t cap, const char *text)
{
    for (size_t i = 0U; i < cap; ++i) {
        out[i] = '\0';
    }
    for (size_t i = 0U; i + 1U < cap && text[i] != '\0'; ++i) {
        out[i] = text[i];
    }
}

bool cp_ref_fail(const CpRefReader *reader, int node, const char *reason)
{
    if (reader->error->reason[0] == '\0') {
        put(reader->error->reason, sizeof reader->error->reason, reason);
        put(reader->error->file, sizeof reader->error->file, reader->file);
        cp_json_tree_path(reader->tree, node, reader->error->path,
                          sizeof reader->error->path);
    }
    return false;
}

bool cp_ref_parse(const CpRefReader *reader, CpJsonTree *tree,
                  const char *text, size_t len)
{
    CpJsonTreeStatus status = cp_json_tree_parse(tree, text, len);
    if (status == CP_JSON_TREE_DUPLICATE_KEY) {
        return cp_ref_fail(reader, tree->error_node, "duplicate_field");
    }
    if (status == CP_JSON_TREE_LIMIT) {
        return cp_ref_fail(reader, tree->error_node, "limit_exceeded");
    }
    if (status != CP_JSON_TREE_OK) {
        return cp_ref_fail(reader, tree->error_node, "invalid_json");
    }
    const CpJsonNode *root = cp_json_tree_node(tree, 0);
    if (root == NULL || root->kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return cp_ref_fail(reader, 0, "malformed_field");
    }
    return true;
}

static bool known(const char *key, const char *const *keys, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (cp_text_is(key, keys[i])) {
            return true;
        }
    }
    return false;
}

bool cp_ref_keys(const CpRefReader *reader, int object,
                 const char *const *keys, size_t count)
{
    const CpJsonNode *node = cp_json_tree_node(reader->tree, object);
    if (node == NULL || node->kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return cp_ref_fail(reader, object, "malformed_field");
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (!known(cp_json_tree_key(reader->tree, child), keys, count)) {
            return cp_ref_fail(reader, child, "unsupported_field");
        }
        child = cp_json_tree_node(reader->tree, child)->next;
    }
    return true;
}

bool cp_ref_text(const CpRefReader *reader, int object, const CpRefField *field)
{
    int index = cp_json_tree_member(reader->tree, object, field->key);
    const CpJsonNode *node = cp_json_tree_node(reader->tree, index);
    field->out[0] = '\0';
    if (node == NULL) {
        return field->optional ? true
                               : cp_ref_fail(reader, object, "missing_field");
    }
    if (node->kind != CP_JSON_TOKEN_STRING) {
        return cp_ref_fail(reader, index, "malformed_field");
    }
    const char *text = cp_json_tree_text(reader->tree, index);
    if (node->text_len >= field->cap) {
        return cp_ref_fail(reader, index, "limit_exceeded");
    }
    if (!cp_printable(text)) {
        return cp_ref_fail(reader, index, "invalid_value");
    }
    put(field->out, field->cap, text);
    return true;
}

bool cp_ref_texts(const CpRefReader *reader, int object,
                  const CpRefField *fields, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (!cp_ref_text(reader, object, &fields[i])) {
            return false;
        }
    }
    return true;
}

bool cp_ref_id_ok(const char *text)
{
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        char c = text[i];
        bool letter = (bool)((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'));
        bool digit = (bool)(c >= '0' && c <= '9');
        if (!letter && !digit && c != '_' && c != '-') {
            return false;
        }
    }
    return (bool)(text[0] != '\0');
}

bool cp_ref_id(const CpRefReader *reader, int object, const CpRefField *field)
{
    if (!cp_ref_text(reader, object, field)) {
        return false;
    }
    if (field->out[0] == '\0' || cp_ref_id_ok(field->out)) {
        return true;
    }
    return cp_ref_fail(reader,
        cp_json_tree_member(reader->tree, object, field->key), "invalid_value");
}

bool cp_ref_micro(const CpRefReader *reader, int object, const char *key,
                  int64_t *out, bool *stated)
{
    int index = cp_json_tree_member(reader->tree, object, key);
    const CpJsonNode *node = cp_json_tree_node(reader->tree, index);
    *out = 0;
    if (stated != NULL) {
        *stated = (bool)(node != NULL);
    }
    if (node == NULL) {
        return stated != NULL ? true
                              : cp_ref_fail(reader, object, "missing_field");
    }
    if (node->kind != CP_JSON_TOKEN_NUMBER) {
        return cp_ref_fail(reader, index, "malformed_field");
    }
    CpRefNumber number;
    if (!cp_json_number_micro(cp_json_tree_text(reader->tree, index),
                              node->text_len, out)
        || !cp_ref_number_make(*out, cp_ref_unit_find("1"), &number)) {
        return cp_ref_fail(reader, index, "invalid_value");
    }
    return true;
}

bool cp_ref_bool(const CpRefReader *reader, int object, const char *key,
                 bool *out)
{
    int index = cp_json_tree_member(reader->tree, object, key);
    const CpJsonNode *node = cp_json_tree_node(reader->tree, index);
    if (node == NULL) {
        return cp_ref_fail(reader, object, "missing_field");
    }
    if (node->kind != CP_JSON_TOKEN_TRUE && node->kind != CP_JSON_TOKEN_FALSE) {
        return cp_ref_fail(reader, index, "malformed_field");
    }
    *out = (bool)(node->kind == CP_JSON_TOKEN_TRUE);
    return true;
}

bool cp_ref_unit(const CpRefReader *reader, int object, const CpRefUnit **out)
{
    char name[16];
    const CpRefField field = {"unit", name, sizeof name, false};
    if (!cp_ref_text(reader, object, &field)) {
        return false;
    }
    *out = cp_ref_unit_find(name);
    return *out != NULL ? true
        : cp_ref_fail(reader, cp_json_tree_member(reader->tree, object, "unit"),
                      "unknown_unit");
}

bool cp_ref_array(const CpRefReader *reader, int object,
                  const CpRefArray *rule, int *out)
{
    int index = cp_json_tree_member(reader->tree, object, rule->key);
    const CpJsonNode *node = cp_json_tree_node(reader->tree, index);
    *out = index;
    if (node == NULL) {
        return rule->least == 0U ? true
                                 : cp_ref_fail(reader, object, "missing_field");
    }
    if (node->kind != CP_JSON_TOKEN_ARRAY_BEGIN) {
        return cp_ref_fail(reader, index, "malformed_field");
    }
    if (node->count < rule->least) {
        return cp_ref_fail(reader, index, "missing_item");
    }
    return node->count <= rule->most
               ? true : cp_ref_fail(reader, index, "limit_exceeded");
}

static void digest_node(const CpJsonTree *tree, int index, uint64_t *hash)
{
    const CpJsonNode *node = cp_json_tree_node(tree, index);
    const unsigned char head[3] = {(unsigned char)node->kind,
        (unsigned char)(node->count & 0xFFU),
        (unsigned char)((node->count >> 8U) & 0xFFU)};
    cp_hash_fnv1a_update(hash, head, sizeof head);
    cp_part_digest_text(hash, cp_json_tree_key(tree, index));
    cp_part_digest_text(hash, cp_json_tree_text(tree, index));
}

/* The next node after the members of index, or CP_JSON_TREE_NONE at the end of
 * the value. */
static int after(const CpJsonTree *tree, int index, int value) // NOLINT(bugprone-easily-swappable-parameters)
{
    int current = index;
    for (int depth = 0; depth <= (int)CP_JSON_TREE_MAX_DEPTH; ++depth) {
        if (current == value || current < 0) {
            return CP_JSON_TREE_NONE;
        }
        const CpJsonNode *node = cp_json_tree_node(tree, current);
        if (node->next >= 0) {
            return node->next;
        }
        current = node->parent;
    }
    return CP_JSON_TREE_NONE;
}

uint64_t cp_ref_digest(const CpJsonTree *tree, int node, const char *skip)
{
    uint64_t hash = HASH_START;
    int skipped = skip == NULL ? CP_JSON_TREE_NONE
                               : cp_json_tree_member(tree, node, skip);
    int current = node;
    for (size_t i = 0U; i < tree->node_count && current >= 0; ++i) {
        const CpJsonNode *item = cp_json_tree_node(tree, current);
        bool leaves = (bool)(current == skipped);
        if (!leaves && current != node) {
            digest_node(tree, current, &hash);
        }
        current = !leaves && item->first >= 0 ? item->first
                                              : after(tree, current, node);
    }
    return hash;
}

void cp_ref_digest_add(uint64_t *hash, uint64_t value)
{
    unsigned char bytes[8];
    for (size_t i = 0U; i < sizeof bytes; ++i) {
        bytes[i] = (unsigned char)((value >> (8U * i)) & 0xFFU);
    }
    cp_hash_fnv1a_update(hash, bytes, sizeof bytes);
}
