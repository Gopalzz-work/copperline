#ifndef COPPERLINE_REFERENCE_JSON_H
#define COPPERLINE_REFERENCE_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_tree.h"
#include "reference_math.h"

/* Bounded readers for the JSON files of a reference circuit. The first error
 * stops the load. */

enum {
    CP_REF_FILE_CAP = 256,
    CP_REF_PATH_CAP = 96,
    CP_REF_REASON_CAP = 40
};

/* file is empty for the design or circuit file itself. path is a place such as
 * instances[1].parts[2].value. */
typedef struct {
    char reason[CP_REF_REASON_CAP];
    char file[CP_REF_FILE_CAP];
    char path[CP_REF_PATH_CAP];
} CpRefError;

typedef struct {
    const CpJsonTree *tree;
    const char *file;
    CpRefError *error;
} CpRefReader;

/* A text is necessary unless optional is true. An omitted text is empty. */
typedef struct {
    const char *key;
    char *out;
    size_t cap;
    bool optional;
} CpRefField;

/* The minimum and maximum number of items of an array. */
typedef struct {
    const char *key;
    size_t least;
    size_t most;
} CpRefArray;

/* Record the first error and return false. */
bool cp_ref_fail(const CpRefReader *reader, int node, const char *reason);
/* Parse one document. The root must be an object. */
bool cp_ref_parse(const CpRefReader *reader, CpJsonTree *tree,
                  const char *text, size_t len);
/* Refuse each member that keys does not name. */
bool cp_ref_keys(const CpRefReader *reader, int object,
                 const char *const *keys, size_t count);
/* Read a nonempty printable text. */
bool cp_ref_text(const CpRefReader *reader, int object, const CpRefField *field);
bool cp_ref_texts(const CpRefReader *reader, int object,
                  const CpRefField *fields, size_t count);
/* Read a text of letters, digits, _ and -. */
bool cp_ref_id(const CpRefReader *reader, int object, const CpRefField *field);
bool cp_ref_id_ok(const char *text);
/* Read an exact number in millionths. stated can be NULL for a necessary one. */
bool cp_ref_micro(const CpRefReader *reader, int object, const char *key,
                  int64_t *out, bool *stated);
bool cp_ref_bool(const CpRefReader *reader, int object, const char *key,
                 bool *out);
bool cp_ref_unit(const CpRefReader *reader, int object, const CpRefUnit **out);
/* Find an array. An absent array with least 0 gives CP_JSON_TREE_NONE. */
bool cp_ref_array(const CpRefReader *reader, int object,
                  const CpRefArray *rule, int *out);
/* The digest of one value and its members. skip names a member of the value
 * that the digest leaves out, or is NULL. */
uint64_t cp_ref_digest(const CpJsonTree *tree, int node, const char *skip);
/* Add one digest to another digest. */
void cp_ref_digest_add(uint64_t *hash, uint64_t value);

#endif
