#ifndef COPPERLINE_EVAL_H
#define COPPERLINE_EVAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "check.h"
#include "preview_binding.h"
#include "project_files.h"
#include "project_tx.h"
#include "review_affected.h"
#include "sheet_merge.h"

/* Preview a change of a KiCad project against the accepted baseline and the
 * edits of a person, and apply exactly the previewed files. */

enum {
    CP_EVAL_MAX_SCOPES = 64,
    CP_EVAL_MAX_LINKS = 512,
    CP_EVAL_MAX_BROKEN = 16
};

#define CP_EVAL_SUFFIX ".copperline-preview"

typedef enum {
    CP_EVAL_EDIT = 0,
    CP_EVAL_REGENERATE = 1,
    CP_EVAL_APPLY = 2
} CpEvalMode;

typedef enum {
    CP_FIT_UNSTATED = 0,
    CP_FIT_YES = 1,
    CP_FIT_NO = 2
} CpEvalFit;

/* A sheet file and, optionally, one reference in it. */
typedef struct {
    char file[CP_SHEET_FILE_CAP];
    char reference[CP_NAME_CAP];
} CpEvalScope;

typedef struct {
    CpEvalMode mode;
    const char *project;
    /* NULL for the default place. */
    const char *preview;
    const char *sheet;
    const char *reference;
    const char *value;
    CpEvalFit fit;
    const char *baseline;
    const char *proposed;
    CpEvalScope scopes[CP_EVAL_MAX_SCOPES];
    size_t scope_count;
    bool scope_all;
    CpMergeChoices choices;
    /* The digest of the preview that the caller confirms. */
    const char *digest;
} CpEvalRequest;

/* The revisions. The merged one is the staged project of the preview. */
typedef enum {
    CP_REV_BASELINE = 0,
    CP_REV_CURRENT = 1,
    CP_REV_PROPOSED = 2,
    CP_REV_MERGED = 3,
    CP_REV_COUNT = 4
} CpEvalRevisionId;

typedef struct {
    char directory[CP_PATH_CAP];
    CpProjectFiles files;
    /* The record of the toolchain, if the project has one. */
    RecordedProfile recorded;
} CpEvalRevision;

/* One changed connection of the person. It needs the decision "keep". */
typedef struct {
    char id[CP_MERGE_ID_CAP];
    size_t difference;
    bool kept;
} CpEvalLink;

/* The net of one pin as a number that does not depend on names or on an order:
 * the sum of one hash for each pin of the net. */
typedef struct {
    uint64_t id;
    uint64_t net;
    bool no_connect;
} CpEvalPin;

typedef struct {
    CpEvalPin pins[CP_SNAP_MAX_PINS];
    size_t count;
} CpEvalPins;

/* One pin in each revision. */
typedef struct {
    uint64_t id;
    uint64_t net[CP_REV_COUNT];
    bool present[CP_REV_COUNT];
    bool no_connect[CP_REV_COUNT];
    bool wrong;
} CpEvalRow;

enum { CP_EVAL_MAX_ROWS = 2 * CP_SNAP_MAX_PINS };

typedef struct {
    uint64_t sums[CP_SNAP_MAX_NETS];
    uint64_t ids[CP_SNAP_MAX_PINS];
    size_t order[CP_EVAL_MAX_ROWS];
    CpEvalRow rows[CP_EVAL_MAX_ROWS];
    size_t row_count;
    /* The first pin of the expected net of each pin. */
    size_t group[CP_EVAL_MAX_ROWS];
} CpEvalPinWork;

typedef enum {
    CP_EVAL_INCOMPLETE = 0,
    CP_EVAL_READY = 1,
    CP_EVAL_REVIEW = 2,
    CP_EVAL_RECONCILE = 3,
    CP_EVAL_BLOCKED = 4,
    CP_EVAL_NO_CHANGE = 5,
    CP_EVAL_APPLIED = 6
} CpEvalState;

typedef struct {
    const CpEvalRequest *request;
    CpEvalMode mode;
    CpContext *context;
    char project[CP_NAME_CAP];
    char preview[CP_PATH_CAP];
    bool preview_made;
    char digest[CP_SHA256_CAP];
    char checkpoint[CP_TX_NAME_CAP];
    CpEvalRevision revisions[CP_REV_COUNT];
    CpPreviewTool tool;
    CpPreviewBinding binding;
    CpMergeChoices choices;
    CpMergeList items;
    /* The files that apply changes. */
    CpTxPlan plan;
    char problem_file[CP_SHEET_FILE_CAP];
    /* The sheet of a direct edit. */
    char edited[CP_SHEET_FILE_CAP];
    char outside[CP_EVAL_MAX_SCOPES][CP_SHEET_FILE_CAP];
    size_t outside_count;
    /* The second pair of sides. The first pair is in check. */
    CpCheckSide sides[2];
    CpEvalPins pins[CP_REV_COUNT];
    CpEvalPinWork pin_work;
    /* What the person changed, what the proposal asks for, and what the merged
     * project changes in the current one. */
    CpComparison human;
    CpComparison requested;
    CpComparison effect;
    CpEvalLink links[CP_EVAL_MAX_LINKS];
    size_t link_count;
    /* Pins of the merged project on another net than both changes give. */
    size_t broken_pins;
    char broken[CP_COMPARE_TEXT_CAP];
    bool person_connections;
    bool proposed_connections;
    /* Differences of the merged project that nobody asked for, and requested
     * ones that it does not have. */
    size_t incidental;
    size_t missing;
    bool compared;
    bool findings_read;
    size_t open_decisions;
    /* What the change means for the reviews next to the project. */
    CpAffected affected;
    CpEvalState state;
    char block_reason[40];
    char summary[CP_SUMMARY_CAP];
    CpError error;
    char texts[CP_REV_COUNT][CP_MAX_TREE_FILE_BYTES + 1];
    CpCheck *check;
} CpEval;

/* Make a preview, or apply one. context and check are work storage. The
 * result is the exit status. */
CpStatus cp_eval_run(const CpEvalRequest *request, CpContext *context,
                     CpCheck *check, CpEval *eval);

/* Set the first error. The result is always false. */
bool cp_eval_refuse(CpEval *e, CpStatus status, const char *reason,
                    const char *message, const char *recovery);
/* Read the project that input names and list its files. */
bool cp_eval_open(CpEval *e, CpEvalRevisionId id, const char *input);
/* Refuse a project with an interrupted transaction. */
bool cp_eval_is_settled(CpEval *e);
/* Read one listed file. The bytes must have the hash of the list. */
bool cp_eval_read(CpEval *e, CpEvalRevisionId id, const char *name, char *text,
                  size_t *length);

/* Copy the current project to the preview. */
bool cp_eval_stage(CpEval *e);

/* Stage the project with a direct edit, in eval_edit.c. */
bool cp_eval_edit(CpEval *e);
/* Stage the merged files, list the items and plan the changes, in
 * eval_merge.c. */
bool cp_eval_merge(CpEval *e);
/* Compare what KiCad reads from each revision, in eval_compare.c. */
bool cp_eval_compare(CpEval *e);
/* The connections of a snapshot, sorted by pin. */
void cp_eval_pins(const CpSnapshot *snapshot, CpEvalPinWork *work,
                  CpEvalPins *out);
/* Count the pins of the merged revision that are not on the net that both
 * changes together give, and list the first ones. Two pins that a side joined
 * must be on one net, and two pins that a side separated must not. With
 * decided, a pin can also be on its net of the current project or of the
 * proposal, because a person decided about the wires. */
size_t cp_eval_broken(const CpEvalPins pins[CP_REV_COUNT], bool decided,
                      CpEvalPinWork *work, uint64_t ids[CP_EVAL_MAX_BROKEN]);
/* Remove the pairs of a new and a fixed finding that are one finding, in
 * eval_finding.c. */
void cp_eval_pair_findings(CpComparison *comparison);
/* True when the request asks for this difference of the merged project. */
bool cp_eval_is_requested(const CpEval *e, const CpDifference *item);

/* Apply a confirmed preview, in eval_apply.c. */
bool cp_eval_apply(CpEval *e);

/* The state and the summary, in eval_state.c. */
void cp_eval_conclude(CpEval *e);
CpStatus cp_eval_summarize(CpEval *e);
const char *cp_eval_state_name(CpEvalState state);

/* The report, in eval_report.c. */
bool cp_eval_report(const CpEval *e, bool stored, CpSink *sink);
/* The next command, in eval_next.c. An empty text means that there is none. */
bool cp_eval_next(const CpEval *e, char *out, size_t cap);
/* The command that shows the checkpoint and how to restore it. */
bool cp_eval_undo(const CpEval *e, char *out, size_t cap);
/* The member of the schematic plan that can state this change, or NULL. */
const char *cp_eval_plan_member(const CpMergeItem *item);
const char *cp_eval_link_member(CpDiffKind kind);

#endif
