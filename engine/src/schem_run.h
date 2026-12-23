#ifndef COPPERLINE_SCHEM_RUN_H
#define COPPERLINE_SCHEM_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include "json_write.h"
#include "part_resolve.h"
#include "platform/platform.h"
#include "schem.h"
#include "schem_diff.h"
#include "schem_layout.h"
#include "schem_plan.h"
#include "schem_verify.h"
#include "sheet_read.h"

enum {
    CP_SCHEM_MAX_CHANGES = 256,
    CP_SCHEM_CHANGE_CAP = 288,
    CP_SCHEM_MAX_OLD = 2 * CP_PLAN_MAX_PARTS,
    CP_SCHEM_MAX_FILES = CP_SCHEM_MAX_SHEETS + 8,
    CP_SCHEM_MAX_DRAWINGS = 4096,
    /* The manifest of the largest design has less than 2 MiB. A later revision
     * must read it, so the budget is the one of the scanner. */
    CP_SCHEM_MANIFEST_BYTES = CP_JSON_SCAN_BYTE_CAP,
    /* The names and the hashes of the files, which are known at the end. */
    CP_SCHEM_MANIFEST_RESERVE = (CP_SCHEM_MAX_DRAWINGS + CP_SCHEM_MAX_FILES)
        * (2 * CP_NAME_CAP + 64)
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

/* One part of the manifest of an earlier revision. unused is true for a local
 * symbol that had no part in that revision. */
typedef struct {
    char id[CP_PART_NAME_CAP];
    char manufacturer[CP_PART_ID_CAP];
    char orderable_id[CP_PART_ID_CAP];
    char origin[16];
    char library_id[CP_SCHEM_ID_CAP];
    char content_hash[32];
    char definition_hash[32];
    char generated_hash[32];
    char miss_basis[24];
    bool unused;
    bool matched;
} CpSchemOldPart;

typedef struct {
    CpSchemOldPart parts[CP_SCHEM_MAX_OLD];
    size_t count;
} CpSchemOld;

/* One difference from the previous revision that needs a review. */
typedef struct {
    char part[CP_PART_NAME_CAP];
    char item[40];
    char before[CP_SCHEM_CHANGE_CAP];
    char after[CP_SCHEM_CHANGE_CAP];
} CpSchemChange;

/* An earlier local symbol with a change. current is the definition in the
 * project library of the previous revision, and replacement is the definition
 * that the option replace gives. The hash of a missing definition is empty.
 * edit has the changes of a person after the generation. edit_known and
 * replacement_known are false if a definition of that comparison is missing. */
typedef struct {
    char part[CP_PART_NAME_CAP];
    char library_id[CP_SCHEM_ID_CAP];
    char current_hash[32];
    char generated_hash[32];
    bool edited;
    bool edit_known;
    char replacement_id[CP_SCHEM_ID_CAP];
    char replacement_hash[32];
    bool replacement_known;
    CpSymbolDifferences edit;
    CpSymbolDifferences difference;
} CpSchemSymbolReview;

typedef struct {
    CpSchemChange items[CP_SCHEM_MAX_CHANGES];
    size_t count;
    CpSchemSymbolReview symbols[CP_SCHEM_MAX_OLD];
    size_t symbol_count;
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
    CpDiffWork diff;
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

/* Only join the plan, the circuit and the parts to run->design. Nothing is
 * written, and request->output and request->previous have no effect. */
CpStatus cp_schem_design(const CpSchemRequest *request, CpSchemRun *run);

/* The previous revision. */
bool cp_schem_old_load(const char *text, size_t length, CpJsonTree *tree,
                       CpSchemOld *old);
/* The part with the same manufacturer and part number, or the local symbol with
 * the library identifier that this part gets. NULL without one. */
CpSchemOldPart *cp_schem_old_find(CpSchemOld *old, const CpSchemPart *part);
/* Read the project library of the previous revision to run->work.text. */
bool cp_schem_old_library(CpSchemRun *run, size_t *length);
/* Copy the generated definition of an earlier part to the design. The span is
 * empty if it is not available or does not have the hash of the manifest. */
CpSchemSpan cp_schem_old_generated(CpSchemRun *run, const CpSchemOldPart *old);
/* Record what happened to the earlier symbol, and what replace would change.
 * index is a part of the plan, or CP_SCHEM_NONE for a part that is not in the
 * plan any more. The design keeps its state. */
bool cp_schem_describe(CpSchemRun *run, const CpSchemOldPart *old, int index);
/* Keep an earlier local symbol that no part uses. reviewed is NULL, or the
 * description that the decision is about: the symbol must still have its hash. */
bool cp_schem_keep_unused(CpSchemRun *run, const CpSchemOldPart *old,
                          const CpSchemSymbolReview *reviewed);

/* Steps. */
/* Check the destination before the long steps. cp_schem_publish checks it
 * again. */
bool cp_schem_destination_check(const CpSchemRequest *request, CpSchemRun *run);
/* Resolve each part against the installed and the previous symbols. */
bool cp_schem_resolve_parts(const CpSchemRequest *request, CpSchemRun *run);
/* Refuse a design whose manifest cannot have so many bytes. The check is before
 * the first file. */
bool cp_schem_manifest_fits(CpSchemRun *run, size_t bytes);
/* Write, compare, draw and publish the files. */
bool cp_schem_publish(const CpSchemRequest *request, CpSchemRun *run);

/* The machine report, the manifest of the project and the comparison of each
 * symbol pin with its record. */
const char *cp_schem_origin_name(CpSchemOrigin origin);
bool cp_schem_manifest_write(const CpSchemRun *run, CpSink *sink);
bool cp_schem_pins_write(const CpSchemRun *run, CpSink *sink);
bool cp_schem_report_write(const CpSchemRun *run, FILE *out);

#endif
