#ifndef COPPERLINE_FAB_JSON_H
#define COPPERLINE_FAB_JSON_H

#include <stdint.h>
#include "json_tree.h"
#include "status.h"

/* Typed access to a JSON input of the fabrication check. The first problem
 * goes to the error, with the path of its member. */
typedef struct {
    const CpJsonTree *tree;
    const char *document;
    CpError *error;
} CpFabJson;

/* Parse a document and compare its schema. document names it in an error. */
bool cp_fab_json_open(CpFabJson *json, CpJsonTree *tree, const char *text,
                      size_t len, const char *schema);
/* Record an error at a node. Always return false. */
bool cp_fab_json_fail(const CpFabJson *json, int node, const char *message);
/* Refuse each member that is not in the list. Names are separated by spaces. */
bool cp_fab_json_known(const CpFabJson *json, int object, const char *names);
/* A text that is necessary and not empty. */
bool cp_fab_json_text(const CpFabJson *json, int object, const char *key,
                      char *out, size_t cap);
/* An array that is necessary. Return its node, or CP_JSON_TREE_NONE. */
int cp_fab_json_list(const CpFabJson *json, int object, const char *key);
/* A decimal number in 10^-6 units: nanometres for a value in millimetres.
 * given is false when the member is absent. */
typedef struct {
    int32_t value;
    bool given;
} CpFabNumber;
bool cp_fab_json_number(const CpFabJson *json, int object, const char *key,
                        CpFabNumber *number);
/* The same for a node that is a number. */
bool cp_fab_json_value(const CpFabJson *json, int node, int32_t *value);
/* True for a date such as 2026-12-23. */
bool cp_fab_json_date(const char *text);

#endif
