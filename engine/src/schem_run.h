#ifndef COPPERLINE_SCHEM_RUN_H
#define COPPERLINE_SCHEM_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include "json_write.h"
#include "part_resolve.h"
#include "platform/platform.h"
#include "schem.h"
#include "schem_layout.h"
#include "schem_plan.h"
#include "schem_verify.h"
#include "sheet_read.h"

enum {
    CP_SCHEM_MAX_CHANGES = 256,
    CP_SCHEM_CHANGE_CAP = 288,
    CP_SCHEM_MAX_FILES = CP_SCHEM_MAX_SHEETS + 8,
    CP_SCHEM_MAX_DRAWINGS = 4096,
    CP_SCHEM_MANIFEST_BYTES = CP_JSON_TREE_MAX_BYTES
};

/* The decision of the caller about changed local symbols. */
typedef enum {
    CP_LOCAL_UNSTATED = 0,
    CP_LOCAL_KEEP = 1,
    CP_LOCAL_REPLACE = 2
} CpLocalChoice;

typedef struct {
    const char *plan;
    const char *output;
    /* NULL, or the directory of the previous revision. It is only read. */
    const char *previous;
    CpLocalChoice local;
    /* NULL, or the digest of the preview that the caller reviewed. */
    const char *review;
} CpSchemRequest;

/* One part of the manifest of an earlier revision. */
typedef struct {
    char manufacturer[CP_PART_ID_CAP];
    char orderable_id[CP_PART_ID_CAP];
    char origin[16];
    char library_id[CP_SCHEM_ID_CAP];
    char content_hash[32];
    char definition_hash[32];
    char generated_hash[32];
    char miss_basis[24];
} CpSchemOldPart;

typedef struct {
    CpSchemOldPart parts[CP_PLAN_MAX_PARTS];
    size_t count;
} CpSchemOld;

/* One difference from the previous revision that needs a review. */
typedef struct {
    char part[CP_PART_NAME_CAP];
    char item[40];
    char before[CP_SCHEM_CHANGE_CAP];
    char after[CP_SCHEM_CHANGE_CAP];
} CpSchemChange;

typedef struct {
    CpSchemChange items[CP_SCHEM_MAX_CHANGES];
    size_t count;
    char digest[32];
} CpSchemChanges;

/* A published file and its hash. */
typedef struct {
    char name[CP_NAME_CAP];
    char hash[32];
} CpSchemFile;

typedef struct {
    /* available, or not_available with the reason. */
    bool available;
    char reason[40];
    char names[CP_SCHEM_MAX_DRAWINGS][CP_NAME_CAP];
    char hashes[CP_SCHEM_MAX_DRAWINGS][32];
    size_t count;
} CpSchemDrawings;

typedef struct {
    CpSchemPlan plan;
    CpPlanError plan_error;
    CpCircuitWorkspace circuit;
    CpPartWork work;
    CpPartCheck check;
    CpSchematic design;
    CpLayout layout;
    CpReadProject readback;
    CpSchemOld old;
    CpSchemOld manifest_check;
    CpSchemChanges changes;
    CpSchemProof proof;
    CpCandidate toolchain;
    unsigned timeout_ms;
    CpSchemDrawings drawings;
    CpSchemFile files[CP_SCHEM_MAX_FILES];
    size_t file_count;
    char circuit_hash[32];
    char plan_hash[32];
    char root[CP_PATH_CAP];
    char previous[CP_PATH_CAP];
    char destination[CP_PATH_CAP];
    char manifest[CP_SCHEM_MANIFEST_BYTES + 1];
    bool local_library;
    bool preview;
    bool published;
    CpSchemError error;
} CpSchemRun;

/* Generate one project in a new directory. Nothing is published after a
 * refusal, a failed comparison or a preview. */
CpStatus cp_schem_run(const CpSchemRequest *request, CpSchemRun *run);

/* Steps. */
bool cp_schem_old_load(const char *text, size_t length, CpJsonTree *tree,
                       CpSchemOld *old);
/* Check the destination before the long steps. cp_schem_publish checks it
 * again. */
bool cp_schem_destination_check(const CpSchemRequest *request, CpSchemRun *run);
/* Resolve each part against the installed and the previous symbols. */
bool cp_schem_resolve_parts(const CpSchemRequest *request, CpSchemRun *run);
/* Write, compare, draw and publish the files. */
bool cp_schem_publish(const CpSchemRequest *request, CpSchemRun *run);

/* The machine report, the manifest of the project and the comparison of each
 * symbol pin with its record. */
const char *cp_schem_origin_name(CpSchemOrigin origin);
bool cp_schem_manifest_write(const CpSchemRun *run, CpSink *sink);
bool cp_schem_pins_write(const CpSchemRun *run, CpSink *sink);
bool cp_schem_report_write(const CpSchemRun *run, FILE *out);

#endif
