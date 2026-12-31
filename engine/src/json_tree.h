#ifndef COPPERLINE_JSON_TREE_H
#define COPPERLINE_JSON_TREE_H

#include <stdbool.h>
#include <stddef.h>
#include "json_scan.h"

/* Fixed budgets for one bounded JSON document tree. */
enum {
    CP_JSON_TREE_MAX_BYTES = 262144,
    CP_JSON_TREE_MAX_NODES = 20480,
    CP_JSON_TREE_TEXT_CAP = CP_JSON_TREE_MAX_BYTES + CP_JSON_TREE_MAX_NODES,
    CP_JSON_TREE_MAX_DEPTH = 16,
    CP_JSON_TREE_MAX_MEMBERS = 64,
    CP_JSON_TREE_NONE = -1
};

typedef enum {
    CP_JSON_TREE_OK = 0,
    CP_JSON_TREE_INVALID = 1,
    CP_JSON_TREE_DUPLICATE_KEY = 2,
    CP_JSON_TREE_LIMIT = 3
} CpJsonTreeStatus;

/* text is the decoded string or the number lexeme. Indexes refer to nodes. */
typedef struct {
    CpJsonTokenKind kind;
    int parent;
    int next;
    int first;
    int last;
    size_t position;
    size_t count;
    size_t key;
    size_t text;
    size_t text_len;
} CpJsonNode;

typedef struct {
    CpJsonNode nodes[CP_JSON_TREE_MAX_NODES];
    size_t node_count;
    char text[CP_JSON_TREE_TEXT_CAP];
    size_t text_used;
    int error_node;
} CpJsonTree;

/* Build the tree with the shared scanner. The tree keeps every member, so a
 * caller can refuse each member that it does not know. Duplicate members,
 * decoded null characters and exceeded budgets are errors. error_node gives
 * the node that holds the error, or CP_JSON_TREE_NONE. */
CpJsonTreeStatus cp_json_tree_parse(CpJsonTree *tree, const char *text,
                                    size_t len);
const CpJsonNode *cp_json_tree_node(const CpJsonTree *tree, int index);
const char *cp_json_tree_key(const CpJsonTree *tree, int index);
const char *cp_json_tree_text(const CpJsonTree *tree, int index);
/* Return the member index, or CP_JSON_TREE_NONE. */
int cp_json_tree_member(const CpJsonTree *tree, int object, const char *key);
/* Write a path such as pins[3].function. The document root is "document". */
void cp_json_tree_path(const CpJsonTree *tree, int index, char *out, size_t cap);

#endif
