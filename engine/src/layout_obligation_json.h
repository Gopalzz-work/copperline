#ifndef COPPERLINE_LAYOUT_OBLIGATION_JSON_H
#define COPPERLINE_LAYOUT_OBLIGATION_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_tree.h"
#include "json_write.h"
#include "layout_obligation.h"
#include "status.h"

/* Strict members for the two project files of the layout obligations. Each
 * function sets the error and returns false for a value that is not valid.
 * line is 0 for a file that is one JSON document. */
typedef struct {
    const CpJsonTree *tree;
    CpError *error;
    size_t line;
} CpOblReader;

bool cp_obl_fail(const CpOblReader *r, int node, const char *reason,
                 const char *message);
/* Refuse a node that is not an object, and each member not in names. */
bool cp_obl_members(const CpOblReader *r, int object, const char *const *names,
                    size_t count);
/* A text that a person can read: valid UTF-8 without control characters. An
 * absent optional member gives an empty text. */
bool cp_obl_text(const CpOblReader *r, int object, const char *key,
                 bool required, char *out, size_t cap);
bool cp_obl_bool(const CpOblReader *r, int object, const char *key, bool *out);
bool cp_obl_uint(const CpOblReader *r, int object, const char *key,
                 uint32_t max, uint32_t *out);
/* Return the array, or CP_JSON_TREE_NONE after an error. */
int cp_obl_array(const CpOblReader *r, int object, const char *key);

/* Read min, max and unit of object for one rule. has is false when the object
 * has none of them. */
bool cp_obl_limit_read(const CpOblReader *r, int object, const CpOblRule *rule,
                       bool *has, CpOblLimit *limit);
/* Read value and unit of object. */
bool cp_obl_value_read(const CpOblReader *r, int object, CpOblQuantity quantity,
                       int64_t *value);
/* Write min, max and unit into the open object. */
void cp_obl_limit_write(CpJsonWriter *w, const CpOblRule *rule,
                        const CpOblLimit *limit);
void cp_obl_value_write(CpJsonWriter *w, const char *key,
                        CpOblQuantity quantity, int64_t value);

/* True when the bounds have a source other than the profile, or need the
 * profile. A choice without a limit needs the profile. */
bool cp_obl_choice_own(const CpOblChoice *choice);
bool cp_obl_choice_profile(const CpOblChoice *choice);
/* Return the decision of this kind about the obligation, or NULL. */
const CpOblDecision *cp_obl_decision(const CpOblSet *set,
                                     const CpObligation *item,
                                     CpOblDecisionKind kind);
/* The decision needs the proof of an engineer and has none. */
bool cp_obl_decision_open(const CpOblSet *set, const CpOblDecision *decision);
/* True when the design gave the identity of each object. */
bool cp_obl_objects_known(const CpOblSet *set, const CpObligation *item);
const char *cp_obl_source_name(CpOblSourceKind source);
/* Write the members "objects" and "inputs" of one obligation. origin: also say
 * who gave each input. */
void cp_obl_objects_write(CpJsonWriter *w, const CpOblSet *set,
                          const CpObligation *item, bool identity);
void cp_obl_inputs_write(CpJsonWriter *w, const CpOblSet *set,
                         const CpObligation *item, bool origin);

/* A hash such as "fnv1a64:0123456789abcdef". An absent member gives 0. */
bool cp_obl_hash_read(const CpOblReader *r, int object, const char *key,
                      uint64_t *out);
void cp_obl_hash_write(CpJsonWriter *w, const char *key, uint64_t hash);
/* A date such as 2026-12-23. */
bool cp_obl_date_valid(const char *text);

/* Add an obligation of the file as a new one, with the origin of each value. */
bool cp_obl_add_stored(CpOblSet *set, const CpOblDraft *draft, CpError *error);
/* Store a decision of the file as a claim without a proof. */
bool cp_obl_claim(CpOblSet *set, const CpOblDecision *decision, CpError *error);

/* Checks that the file and the functions for an agent share. */
bool cp_obl_limit_valid(const CpOblRule *rule, const CpOblLimit *limit);
bool cp_obl_value_valid(CpOblInputKind kind, int64_t value);
/* A text such as "TBD" or "?" is no evidence. */
bool cp_obl_evidence_valid(const char *evidence);
bool cp_obl_text_valid(const char *text, size_t cap, bool required);

#endif
