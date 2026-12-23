#ifndef COPPERLINE_SYSTEM_INTERNAL_H
#define COPPERLINE_SYSTEM_INTERNAL_H

#include "system_sim.h"

/* The shared steps of the loader of copperline.scenario/1. Each step returns
 * false after the first refusal, and the error then has the reason. */
typedef struct {
    const CpJsonTree *tree;
    CpSystemScenario *scenario;
    CpError *error;
} CpSystemLoader;

typedef enum {
    CP_SYSTEM_TEXT_ANY = 0,
    CP_SYSTEM_TEXT_FILE = 1,
    CP_SYSTEM_TEXT_VARIABLE = 2,
    CP_SYSTEM_TEXT_IDENTIFIER = 3,
    CP_SYSTEM_TEXT_DIGEST = 4
} CpSystemTextKind;

typedef struct {
    const char *key;
    char *out;
    size_t cap;
    CpSystemTextKind kind;
} CpSystemField;

/* An array with 1 to cap items. first is the node of the first item. */
typedef struct {
    const char *key;
    size_t cap;
    size_t count;
    int first;
} CpSystemList;

#define CP_SYSTEM_COUNT(array) (sizeof(array) / sizeof((array)[0]))

/* Refuse the node with a reason and one sentence. */
bool cp_system_fail(const CpSystemLoader *l, int node, const char *reason,
                    const char *text);
bool cp_system_missing(const CpSystemLoader *l, int object, const char *key);
bool cp_system_is_kind(const CpSystemLoader *l, int node, CpJsonTokenKind kind);
/* Refuse a node that is not an object, and every member that is not in keys. */
bool cp_system_known(const CpSystemLoader *l, int object,
                     const char *const *keys, size_t count);
/* Return the member, or CP_JSON_TREE_NONE after the refusal. */
int cp_system_need(const CpSystemLoader *l, int object, const char *key);
bool cp_system_copy(const CpSystemLoader *l, int node,
                    const CpSystemField *field);
bool cp_system_texts(const CpSystemLoader *l, int object,
                     const CpSystemField *fields, size_t count);
bool cp_system_list(const CpSystemLoader *l, int object, CpSystemList *list);
int cp_system_next(const CpSystemLoader *l, int item);
/* Read the members value and unit. The caller checks the other members. */
bool cp_system_value(const CpSystemLoader *l, int object, CpQuantity *out);
/* An object with only a value and a unit of this dimension. */
bool cp_system_quantity(const CpSystemLoader *l, int node,
                        CpDimension dimension, CpQuantity *out);
/* A time that is not negative. */
bool cp_system_time(const CpSystemLoader *l, int node, CpQuantity *out);

/* Read the member tests, after the ports and the solver. */
bool cp_system_tests(const CpSystemLoader *l);

#endif
