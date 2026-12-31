#ifndef COPPERLINE_PART_BINDING_H
#define COPPERLINE_PART_BINDING_H

#include <stdbool.h>
#include <stddef.h>
#include "json_tree.h"
#include "kicad_library.h"
#include "part_record.h"

/* A binding joins one part check result to the content that it used. It is not
 * an approval. A later run refuses a binding when any joined content changed. */

enum {
    CP_BINDING_MAX_CHANGES = 64,
    CP_BINDING_ID_CAP = 256
};

/* One footprint pad, the reviewed manufacturer pin and the symbol pin. hidden
 * is for the report only. The definition hash covers it. */
typedef struct {
    char pad[CP_PART_NUMBER_CAP];
    char number[CP_PART_NUMBER_CAP];
    char function[CP_PART_NAME_CAP];
    char name[CP_PART_NAME_CAP];
    char type[CP_PART_NUMBER_CAP];
    unsigned unit;
    bool hidden;
} CpBindingPin;

/* checker is empty for a binding that states no checker version. miss_basis
 * says what a confirmed miss rests on: proved_differences for each symbol, or
 * the reviewed_rejection of the record. It is empty for a verified match and
 * for a miss of an earlier version. */
typedef struct {
    char checker[32];
    char outcome[24];
    char miss_basis[24];
    char orderable_id[CP_PART_ID_CAP];
    char record_hash[32];
    char profile[32];
    char build[CP_EXACT_BUILD_CAP];
    char symbol_table_hash[32];
    char footprint_table_hash[32];
    char symbols_hash[32];
    char footprint[CP_BINDING_ID_CAP];
    char footprint_hash[32];
    char symbol[CP_BINDING_ID_CAP];
    char library_hash[32];
    char definition_hash[32];
    CpBindingPin pins[CP_PART_MAX_PADS];
    size_t pin_count;
    char digest[32];
} CpPartBinding;

/* pad is empty for a change that does not concern one pad. stale is false for
 * a change that does not affect the reviewed selection. */
typedef struct {
    char item[40];
    char pad[CP_PART_NUMBER_CAP];
    char reviewed[CP_BINDING_ID_CAP];
    char target[CP_BINDING_ID_CAP];
    bool stale;
} CpBindingChange;

typedef struct {
    CpBindingChange items[CP_BINDING_MAX_CHANGES];
    size_t stored;
    size_t count;
    size_t stale;
} CpBindingChanges;

/* The version of the comparison rules. Increase the number in part_binding.c
 * with each change that can change an outcome, a selection or a pin map. Then
 * each earlier binding becomes stale. */
const char *cp_part_checker_id(void);
/* Compute the digest of all members except digest. */
bool cp_part_binding_digest(const CpPartBinding *binding, char out[32]);
/* Load a binding. Refuse unknown, repeated or omitted members and a digest
 * that does not agree with the content. */
bool cp_part_binding_load(const char *text, size_t len, CpJsonTree *tree,
                          CpPartBinding *binding, CpPartLoadError *error);
/* Append each difference between the reviewed binding and the target. An empty
 * target member was not available and is not compared. */
void cp_part_binding_compare(const CpPartBinding *reviewed,
                             const CpPartBinding *target,
                             CpBindingChanges *changes);
/* Compare the pin maps. The target map describes the same symbol in the target
 * library. */
void cp_part_binding_compare_pins(const CpPartBinding *reviewed,
                                  const CpPartBinding *target,
                                  CpBindingChanges *changes);
void cp_part_binding_change(CpBindingChanges *changes,
                            const CpBindingChange *change);

#endif
