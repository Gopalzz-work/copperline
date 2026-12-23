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
    CP_EVAL_MAX_BROKEN = 16,
    /* The classes in one list, and the changed classes. */
    CP_EVAL_MAX_CLASSES = 64,
    CP_EVAL_CLASS_NETS = 16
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

/* One change of the person that no item shows: a connection, or a value that a
 * setting of the project changed. It needs the decision "keep". If the
 * proposal replaces this value, id is that of its item, which needs a decision
 * for one of the two sides. */
typedef struct {
    char id[CP_MERGE_ID_CAP];
    size_t difference;
    bool kept;
    bool replaced;
} CpEvalLink;

/* One class that nets of the result do not have although both changes together
 * give it, or that they have although no change gives it. A decision about a
 * statement can be the reason, and a person must then accept these nets.
 * requested is true if only the proposal gave the class. */
typedef struct {
    char id[CP_MERGE_ID_CAP];
    char name[CP_NAME_CAP];
    bool missing;
    bool requested;
    /* A pin that shows one of these nets does not have the correct class. */
    bool certain;
    bool kept;
    /* The first nets of the merged snapshot. */
    size_t nets[CP_EVAL_CLASS_NETS];
    size_t net_count;
} CpEvalClassChange;

/* complete is false if there are too many classes. */
typedef struct {
    CpEvalClassChange items[CP_EVAL_MAX_CLASSES];
    size_t count;
    bool complete;
} CpEvalClasses;

/* One net of one revision, with one bit for each class of its list. */
typedef struct {
    /* The net continues one of the baseline that had the class. */
    uint64_t inherited;
    /* A pin that shows the net expects the class, or a change took it away.
     * moved is the same as expected for a pin from another net. */
    uint64_t expected;
    uint64_t removed;
    uint64_t moved;
    /* The changes that have this net. Only pins from other nets expect a
     * doubtful one, and a pin that shows the net can deny it. */
    uint64_t wrong;
    uint64_t doubtful;
    uint64_t asked;
    uint64_t denied;
    /* The net continues a net of the baseline. */
    bool home;
} CpEvalClassNet;

typedef struct {
    CpEvalClassNet nets[CP_REV_COUNT][CP_SNAP_MAX_NETS];
} CpEvalClassWork;

/* What the result follows for one part: both changes together, or only one
 * side because of a decision of a person about this part. An open conflict
 * follows the current project. */
typedef enum {
    CP_PICK_BOTH = 0,
    CP_PICK_CURRENT = 1,
    CP_PICK_PROPOSED = 2
} CpEvalPick;

/* The net of one pin as a number that does not depend on names or on an order:
 * the sum of one hash for each pin of the net. name is the hash of the local
 * name of the net, and named is false if KiCad made this name from a pin. at is
 * the index of the pin in its snapshot. */
typedef struct {
    uint64_t id;
    uint64_t net;
    uint64_t name;
    size_t at;
    CpEvalPick pick;
    bool named;
    bool no_connect;
} CpEvalPin;

/* pins is in the order of the identity. ids has the identity of each pin of
 * the snapshot. */
typedef struct {
    CpEvalPin pins[CP_SNAP_MAX_PINS];
    uint64_t ids[CP_SNAP_MAX_PINS];
    size_t count;
} CpEvalPins;

/* One pin in each revision. name is 0 without a name that somebody gave. home
 * is true if the net of this side continues the net of the baseline, and away
 * is true if another net of this side does. */
typedef struct {
    uint64_t id;
    uint64_t net[CP_REV_COUNT];
    uint64_t name[CP_REV_COUNT];
    bool home[CP_REV_COUNT];
    bool away[CP_REV_COUNT];
    /* The net has pins of two nets of the baseline. */
    bool mixed[CP_REV_COUNT];
    bool present[CP_REV_COUNT];
    bool no_connect[CP_REV_COUNT];
    CpEvalPick pick;
    bool known;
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
    /* The decision about each component of the snapshot. */
    CpEvalPick picks[CP_SNAP_MAX_COMPONENTS];
} CpEvalPinWork;

enum {
    CP_EVAL_MAX_PARTS = (int)CP_REV_COUNT * CP_SNAP_MAX_COMPONENTS,
    CP_EVAL_MAX_UNITS = (int)CP_REV_COUNT * CP_SNAP_MAX_UNITS
};

/* One placed unit of one revision. */
typedef struct {
    uint64_t hash;
    unsigned number;
    size_t part;
} CpEvalUnit;

/* The identity of the parts of all revisions, with one range for each. */
typedef struct {
    uint64_t keys[CP_EVAL_MAX_PARTS];
    CpEvalUnit units[CP_EVAL_MAX_UNITS];
    size_t unit_count;
    size_t order[CP_EVAL_MAX_UNITS];
    size_t group[CP_EVAL_MAX_PARTS];
    unsigned first[CP_EVAL_MAX_PARTS];
    bool fixed[CP_EVAL_MAX_PARTS];
    bool shared[CP_EVAL_MAX_PARTS];
    /* A part without a clear identity. */
    size_t unclear;
} CpEvalParts;

/* The pins of the merged revision that are not on the correct net. */
typedef struct {
    size_t wrong;
    /* Wrong pins that do not have the change of the proposal. */
    size_t lost;
    /* Pins that do not have the change of one side, because a person decided
     * about their part. */
    size_t decided;
    uint64_t wrong_ids[CP_EVAL_MAX_BROKEN];
    uint64_t decided_ids[CP_EVAL_MAX_BROKEN];
} CpEvalPinResult;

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
    char problem_part[CP_ERROR_CAP];
    /* The sheet of a direct edit. */
    char edited[CP_SHEET_FILE_CAP];
    char outside[CP_EVAL_MAX_SCOPES][CP_SHEET_FILE_CAP];
    size_t outside_count;
    /* The second pair of sides. The first pair is in check. */
    CpCheckSide sides[2];
    CpEvalPins pins[CP_REV_COUNT];
    CpEvalPinWork pin_work;
    CpEvalParts parts;
    /* What the person changed, what the proposal asks for, and what the merged
     * project changes in the current one. */
    CpComparison human;
    CpComparison requested;
    CpComparison effect;
    CpEvalLink links[CP_EVAL_MAX_LINKS];
    size_t link_count;
    CpEvalPinResult pin_result;
    CpEvalClassWork class_work;
    CpEvalClasses classes;
    /* The classes are not correct, also if an open item hides the list. */
    bool wrong_classes;
    char broken[CP_COMPARE_TEXT_CAP];
    char decided[CP_COMPARE_TEXT_CAP];
    bool person_connections;
    bool proposed_connections;
    /* Differences of the merged project that nobody asked for, and requested
     * ones that it does not have. */
    size_t incidental;
    size_t missing;
    /* For each item of effect: the request or a decision asks for it. */
    bool asked[CP_COMPARE_STORED];
    bool compared;
    bool findings_read;
    size_t open_decisions;
    /* What the change means for the reviews next to the project. */
    CpAffected affected;
    CpEvalState state;
    char block_reason[40];
    char summary[CP_SUMMARY_CAP * 2];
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
/* The files and parts that the request permits, in eval_scope.c. complete is
 * true if the change is not only in the statements of a sheet. */
bool cp_eval_in_scope(const CpEval *e, const char *file, bool complete);
/* Record one change outside the scope. */
void cp_eval_outside(CpEval *e, const char *file, const char *reference);
/* Examine each item, and refuse a proposal with a change outside the scope.
 * The context has the proposal. */
bool cp_eval_check_scope(CpEval *e);
/* True for a sheet. */
bool cp_eval_is_sheet(const char *file);
/* True for a record that the generator makes from the plan. */
bool cp_eval_is_record(const char *file);
/* True when the person changed this record and the result does not keep it. */
bool cp_eval_replaces_edit(const CpEval *e, const char *file);
/* Compare what KiCad reads from each revision, in eval_compare.c. */
bool cp_eval_compare(CpEval *e);
/* Give each part one key in all revisions, in eval_parts.c. False when the
 * revisions put the units of a part into different parts, so that the pins
 * cannot be compared. cp_eval_unclear then names a part. */
bool cp_eval_identify(const CpSnapshot *const sides[CP_REV_COUNT],
                      CpEvalPinWork *work, CpEvalParts *parts);
/* The key of each component of one revision. */
const uint64_t *cp_eval_keys(const CpEvalParts *parts, CpEvalRevisionId id);
const char *cp_eval_unclear(const CpSnapshot *const sides[CP_REV_COUNT],
                            const CpEvalParts *parts);
/* Sets of indexes. The first item of a set is its name. */
size_t cp_eval_find(size_t *group, size_t count, size_t item);
void cp_eval_join(size_t *group, size_t count, size_t left, size_t right);
/* The connections of a snapshot, sorted by pin. work->picks has the decision
 * about each component. */
void cp_eval_pins(const CpSnapshot *snapshot, const uint64_t *keys,
                  CpEvalPinWork *work, CpEvalPins *out);
/* The identity of one pin of a part with this key. */
uint64_t cp_eval_pin_id(const CpSnapshot *snapshot, size_t pin, uint64_t key);
/* The pin with this identity in one revision, or NULL. */
const CpEvalPin *cp_eval_find_pin(const CpEvalPins *pins, uint64_t id);
/* The order of the rows by the net in one revision and then in another.
 * CP_REV_COUNT is the expected net. The net of the baseline is the last key. */
void cp_eval_sort_rows(CpEvalPinWork *work, CpEvalRevisionId first,
                       CpEvalRevisionId second);
/* Set home for this side, in eval_homes.c. If it is not clear which net
 * continues a net of the baseline, no pin of it has a home. */
void cp_eval_find_homes(CpEvalPinWork *work, CpEvalRevisionId side);
/* Find the pins of the merged revision that are not on the net that both
 * changes together give. Two pins that a side joined must be on one net, and
 * two pins that a side separated must not. A pin that a side adds to a net does
 * not hold a pin that the other side moves away from it. A pin of a part that a person
 * decided about must be on the net of the chosen side. All other pins must
 * have both changes. */
void cp_eval_check_pins(const CpEvalPins pins[CP_REV_COUNT],
                        CpEvalPinWork *work, CpEvalPinResult *result);
/* What the decisions explain, in eval_explain.c. picks has one item for each
 * component of the snapshot. */
void cp_eval_pick(const CpEval *e, const CpSnapshot *snapshot,
                  CpEvalPick *picks);
/* The side that the result follows for this item. */
CpEvalPick cp_eval_pick_of(const CpMergeItem *item);
/* Compare the classes of the merged nets with those that both changes give, in
 * eval_class.c. rows has the result of cp_eval_check_pins. */
void cp_eval_check_classes(const CpSnapshot *const sides[CP_REV_COUNT],
                           const CpEvalPins pins[CP_REV_COUNT],
                           const CpEvalPinWork *rows, CpEvalClassWork *work,
                           CpEvalClasses *result);
/* True when the person changed an object that can give a net a class. */
bool cp_eval_has_directive(const CpMergeList *items);
/* True for a difference of the connections. */
bool cp_eval_is_link(CpDiffKind kind);
/* True when an item shows this change of the person, or when the proposal has
 * the same change. */
bool cp_eval_is_shown(const CpEval *e, const CpDifference *item);
/* The proposal replaces a value that the person changed with a setting. Return
 * the next item of the proposal without a decision, or NULL. A part with more
 * than one unit has one item for each. */
const CpMergeItem *cp_eval_find_replacement(const CpEval *e,
                                            const CpDifference *item,
                                            size_t from);
/* True when one side adds a sheet symbol. */
bool cp_eval_adds_place(const CpEval *e);
/* True when units of this part have different decisions about one text. */
bool cp_eval_has_two_decisions(const CpEval *e, const CpDifference *item);
/* True when this link is about a value that the proposal removes. */
bool cp_eval_removes_value(const CpEval *e, size_t link);
/* The value of the right side of this comparison for a change of the person, or
 * NULL if the part or the field is not there. same is the value of the left
 * side. */
const char *cp_eval_value_in(const CpEval *e, const CpComparison *comparison,
                             const CpDifference *item, const char *same);
/* True when an earlier link has the same decision. */
bool cp_eval_is_repeated(const CpEval *e, size_t link);
/* Count the differences of the result that nobody asked for, and the requested
 * ones that it does not have. */
void cp_eval_judge(CpEval *e);
/* The differences that are not in the list. Notes do not count. */
size_t cp_eval_omitted(const CpComparison *comparison);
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
