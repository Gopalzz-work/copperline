#ifndef COPPERLINE_JSON_PARSE_H
#define COPPERLINE_JSON_PARSE_H

#include <stdbool.h>
#include <stddef.h>
#include "cp_limits.h"

typedef enum {
    CP_JSON_PROJECT = 0,
    CP_JSON_PROFILE = 1
} CpJsonSchema;

typedef struct {
    bool root_object;
    bool invalid;
    bool duplicate;
    bool limit_exceeded;
    bool has_project_version;
    unsigned project_version;
    bool has_project_filename;
    char project_filename[CP_NAME_CAP];
    bool has_schema;
    char schema[48];
    bool has_adapter;
    char adapter[32];
    bool has_profile_id;
    char profile_id[48];
    bool has_build_version;
    char build_version[CP_VERSION_CAP];
    bool has_build_commit;
    char build_commit[CP_COMMIT_CAP];
    bool has_symbols_fp;
    char symbols_fingerprint[32];
    bool has_footprints_fp;
    char footprints_fingerprint[32];
} JsonFacts;

/* Validate one complete JSON document and capture the fields used by the
 * selected schema. No recursion and no allocation. */
void cp_json_facts_init(JsonFacts *facts);
bool cp_json_parse(const char *text, size_t len, CpJsonSchema schema,
                   JsonFacts *facts);

#endif
