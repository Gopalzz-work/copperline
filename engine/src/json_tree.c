#include "json_tree.h"
#include "status.h"
#include "text.h"

typedef struct {
    CpJsonTree *tree;
    int open;
    size_t key;
} Builder;

const CpJsonNode *cp_json_tree_node(const CpJsonTree *tree, int index)
{
    if (tree == NULL || index < 0 || (size_t)index >= tree->node_count) {
        return NULL;
    }
    return &tree->nodes[index];
}

const char *cp_json_tree_key(const CpJsonTree *tree, int index)
{
    const CpJsonNode *node = cp_json_tree_node(tree, index);
    return node == NULL ? "" : &tree->text[node->key];
}

const char *cp_json_tree_text(const CpJsonTree *tree, int index)
{
    const CpJsonNode *node = cp_json_tree_node(tree, index);
    return node == NULL ? "" : &tree->text[node->text];
}

int cp_json_tree_member(const CpJsonTree *tree, int object, const char *key)
{
    const CpJsonNode *node = cp_json_tree_node(tree, object);
    if (node == NULL || node->kind != CP_JSON_TOKEN_OBJECT_BEGIN) {
        return CP_JSON_TREE_NONE;
    }
    int child = node->first;
    for (size_t i = 0U; i < node->count && child >= 0; ++i) {
        if (cp_text_is(cp_json_tree_key(tree, child), key)) {
            return child;
        }
        child = tree->nodes[child].next;
    }
    return CP_JSON_TREE_NONE;
}

void cp_json_tree_path(const CpJsonTree *tree, int index, char *out, size_t cap)
{
    int chain[CP_JSON_TREE_MAX_DEPTH + 1] = {0};
    size_t used = 0U;
    const CpJsonNode *node = cp_json_tree_node(tree, index);
    while (node != NULL && node->parent >= 0
           && used <= (size_t)CP_JSON_TREE_MAX_DEPTH) {
        chain[used] = index;
        used++;
        index = node->parent;
        node = cp_json_tree_node(tree, index);
    }
    CpText text;
    cp_text_init(&text, out, cap);
    if (used == 0U) {
        cp_text_add(&text, "document");
    }
    for (size_t i = used; i > 0U; --i) {
        const CpJsonNode *step = &tree->nodes[chain[i - 1U]];
        const CpJsonNode *parent = &tree->nodes[step->parent];
        if (parent->kind == CP_JSON_TOKEN_ARRAY_BEGIN) {
            cp_text_char(&text, '[');
            cp_text_uint(&text, (unsigned long long)step->position);
            cp_text_char(&text, ']');
            continue;
        }
        if (i != used) {
            cp_text_char(&text, '.');
        }
        cp_text_add(&text, &tree->text[step->key]);
    }
}

static CpJsonTreeStatus map_scan(CpJsonScanStatus status)
{
    if (status == CP_JSON_SCAN_LIMIT_DEPTH
        || status == CP_JSON_SCAN_LIMIT_TOKENS
        || status == CP_JSON_SCAN_LIMIT_BYTES) {
        return CP_JSON_TREE_LIMIT;
    }
    return CP_JSON_TREE_INVALID;
}

static bool keep_text(CpJsonTree *tree, size_t length, size_t *offset)
{
    if (tree->text_used + length + 1U > sizeof tree->text) {
        return false;
    }
    *offset = tree->text_used;
    tree->text_used += length + 1U;
    tree->text[tree->text_used - 1U] = '\0';
    return true;
}

static CpJsonTreeStatus add_node(Builder *b, const CpJsonToken *token)
{
    CpJsonTree *tree = b->tree;
    if (tree->node_count >= (size_t)CP_JSON_TREE_MAX_NODES) {
        return CP_JSON_TREE_LIMIT;
    }
    int index = (int)tree->node_count;
    CpJsonNode *node = &tree->nodes[index];
    cp_zero_bytes(node, sizeof *node);
    node->kind = token->kind;
    node->parent = b->open;
    node->next = CP_JSON_TREE_NONE;
    node->first = CP_JSON_TREE_NONE;
    node->last = CP_JSON_TREE_NONE;
    node->key = b->key;
    tree->node_count++;
    if (b->open < 0) {
        return CP_JSON_TREE_OK;
    }
    CpJsonNode *parent = &tree->nodes[b->open];
    if (parent->kind == CP_JSON_TOKEN_OBJECT_BEGIN) {
        const char *key = &tree->text[b->key];
        bool twice = (bool)(cp_json_tree_member(tree, b->open, key) >= 0);
        if (twice || parent->count >= (size_t)CP_JSON_TREE_MAX_MEMBERS) {
            tree->error_node = index;
            node->position = parent->count;
            return twice ? CP_JSON_TREE_DUPLICATE_KEY : CP_JSON_TREE_LIMIT;
        }
    }
    node->position = parent->count;
    parent->count++;
    if (parent->last >= 0) {
        tree->nodes[parent->last].next = index;
    } else {
        parent->first = index;
    }
    parent->last = index;
    return CP_JSON_TREE_OK;
}

static bool copy_lexeme(CpJsonTree *tree, const CpJsonToken *token,
                        size_t *offset)
{
    if (!keep_text(tree, token->lexeme_len, offset)) {
        return false;
    }
    for (size_t i = 0U; i < token->lexeme_len; ++i) {
        tree->text[*offset + i] = token->lexeme[i];
    }
    return true;
}

/* The scanner decoded the string at the free end of the text store. */
static CpJsonTreeStatus keep_string(CpJsonTree *tree, const CpJsonToken *token,
                                    size_t *offset)
{
    if (token->truncated || !keep_text(tree, token->decoded_len, offset)) {
        return CP_JSON_TREE_LIMIT;
    }
    return token->has_nul ? CP_JSON_TREE_INVALID : CP_JSON_TREE_OK;
}

static CpJsonTreeStatus take_key(Builder *b, const CpJsonToken *token)
{
    size_t offset = 0U;
    CpJsonTreeStatus status = keep_string(b->tree, token, &offset);
    b->key = offset;
    return status;
}

static CpJsonTreeStatus take_value(Builder *b, const CpJsonToken *token)
{
    CpJsonTree *tree = b->tree;
    size_t offset = 0U;
    size_t length = 0U;
    CpJsonTreeStatus status = CP_JSON_TREE_OK;
    if (token->kind == CP_JSON_TOKEN_STRING) {
        status = keep_string(tree, token, &offset);
        length = token->decoded_len;
    } else if (token->kind == CP_JSON_TOKEN_NUMBER) {
        status = copy_lexeme(tree, token, &offset) ? CP_JSON_TREE_OK
                                                   : CP_JSON_TREE_LIMIT;
        length = token->lexeme_len;
    }
    int index = (int)tree->node_count;
    CpJsonTreeStatus added = add_node(b, token);
    if (added != CP_JSON_TREE_OK) {
        return added;
    }
    tree->nodes[index].text = offset;
    tree->nodes[index].text_len = length;
    if (status != CP_JSON_TREE_OK) {
        tree->error_node = index;
        return status;
    }
    if (token->kind == CP_JSON_TOKEN_OBJECT_BEGIN
        || token->kind == CP_JSON_TOKEN_ARRAY_BEGIN) {
        b->open = index;
    }
    b->key = 0U;
    return CP_JSON_TREE_OK;
}

static CpJsonTreeStatus take_token(Builder *b, const CpJsonToken *token)
{
    if (token->kind == CP_JSON_TOKEN_KEY) {
        return take_key(b, token);
    }
    if (token->kind == CP_JSON_TOKEN_OBJECT_END
        || token->kind == CP_JSON_TOKEN_ARRAY_END) {
        const CpJsonNode *open = cp_json_tree_node(b->tree, b->open);
        b->open = open == NULL ? CP_JSON_TREE_NONE : open->parent;
        return CP_JSON_TREE_OK;
    }
    return take_value(b, token);
}

CpJsonTreeStatus cp_json_tree_parse(CpJsonTree *tree, const char *text,
                                    size_t len)
{
    if (tree == NULL || text == NULL) {
        return CP_JSON_TREE_INVALID;
    }
    tree->node_count = 0U;
    tree->text[0] = '\0';
    tree->text_used = 1U;
    tree->error_node = CP_JSON_TREE_NONE;
    CpJsonScanner scanner;
    CpJsonScanLimits limits;
    cp_json_scan_limits_default(&limits);
    limits.max_depth = (size_t)CP_JSON_TREE_MAX_DEPTH;
    limits.max_bytes = (size_t)CP_JSON_TREE_MAX_BYTES;
    CpJsonScanStatus status = cp_json_scan_init(&scanner, text, len, &limits);
    Builder builder = {tree, CP_JSON_TREE_NONE, 0U};
    for (size_t step = 0U; status == CP_JSON_SCAN_OK
                           && step <= (size_t)CP_JSON_SCAN_TOKEN_CAP; ++step) {
        CpJsonToken token;
        size_t room = sizeof tree->text - tree->text_used;
        status = cp_json_scan_next(&scanner, &token,
                                   &tree->text[tree->text_used], room);
        if (status != CP_JSON_SCAN_OK) {
            break;
        }
        CpJsonTreeStatus taken = take_token(&builder, &token);
        if (taken != CP_JSON_TREE_OK) {
            return taken;
        }
    }
    return status == CP_JSON_SCAN_DONE ? CP_JSON_TREE_OK : map_scan(status);
}
