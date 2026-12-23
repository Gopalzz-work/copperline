#ifndef COPPERLINE_REFERENCE_BINDING_H
#define COPPERLINE_REFERENCE_BINDING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "reference_check.h"

/* A binding records the content of an accepted check: the digest of each item
 * of the reference circuit and of each statement of an instance. A later check
 * compares it and names each item that needs a review. It is not an approval. */

enum {
    CP_REF_ITEM_CAP = 64,
    CP_REF_CONNECTIONS = 1,
    CP_REF_FIXED_ITEMS = 2,
    CP_REF_MAX_ITEMS = CP_REF_MAX_ELEMENTS + CP_REF_MAX_LINKS
                       + CP_REF_FIXED_ITEMS
};

/* The item with the index CP_REF_CONNECTIONS is the connection set. */

/* name is a kind and an identifier, for example calculation:vout. reference is
 * the digest of the circuit file for the item, and instance the digest of the
 * design. Zero means that the side has no content. needs and causes hold
 * earlier items of the same instance. present is false for an item that the
 * other binding does not have. */
typedef struct {
    char name[CP_REF_ITEM_CAP];
    uint64_t reference;
    uint64_t instance;
    CpRefSet needs;
    CpRefSet causes;
    bool present;
    bool reference_changed;
    bool instance_changed;
} CpRefItem;

typedef struct {
    char id[CP_REF_ID_CAP];
    char circuit[CP_REF_NAME_CAP];
    char revision[CP_REF_TITLE_CAP];
    CpRefItem items[CP_REF_MAX_ITEMS];
    size_t item_count;
    bool present;
} CpRefBoundInstance;

typedef struct {
    char checker[CP_REF_NAME_CAP];
    char design[CP_REF_NAME_CAP];
    CpRefBoundInstance instances[CP_REF_MAX_INSTANCES];
    size_t instance_count;
    char digest[32];
} CpRefBinding;

/* The version of the rules. Increase the number in reference_binding.c with
 * each change that can change a result. Then each earlier binding is stale. */
const char *cp_ref_checker_id(void);
const char *cp_ref_binding_schema(void);
/* Add the items of one checked instance. */
void cp_ref_binding_add(const CpRefSubject *subject, CpRefBinding *binding);
bool cp_ref_binding_digest(const CpRefBinding *binding, char out[32]);
/* Read a binding. Refuse a digest that does not agree with the content. */
bool cp_ref_binding_read(const CpRefReader *reader, CpRefBinding *binding);
/* Mark the changed items of current and the items that depend on them. Return
 * the number of items and instances that need a review. */
size_t cp_ref_binding_compare(CpRefBinding *current, CpRefBinding *reviewed);
/* True when the item changed, is new or depends on such an item. */
bool cp_ref_item_open(const CpRefItem *item);

#endif
