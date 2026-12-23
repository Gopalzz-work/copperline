#ifndef COPPERLINE_BOARD_BATCH_PART_H
#define COPPERLINE_BOARD_BATCH_PART_H

#include "board_batch.h"

/* Shared steps of the batch. Only the board_batch files use them. */

/* The order of KiCad for the objects in a board file. */
typedef enum {
    CP_CLASS_HEAD = 0,
    CP_CLASS_FOOTPRINT,
    CP_CLASS_GRAPHIC,
    CP_CLASS_TRACK,
    CP_CLASS_ZONE,
    CP_CLASS_GROUP,
    CP_CLASS_TAIL,
    CP_CLASS_COUNT
} CpBatchClass;

/* Facts of the board from one pass. ends has the end of the last object of each
 * class or of an earlier class. groups covers all groups and tuning patterns. */
typedef struct {
    CpObjectSpan layers;
    CpObjectSpan setup;
    CpObjectSpan groups;
    size_t ends[CP_CLASS_COUNT];
    bool filled;
    bool crlf;
} CpBatchSurvey;

typedef struct {
    CpBoardBatch *batch;
    const CpBatchRequest *request;
    CpObjectText board;
    CpBatchSurvey survey;
    size_t edit;
    CpError *error;
    bool deleted;
} CpBatchPlanner;

/* The object of one edit. top is the text of the object on the board. part is
 * the text or graphic in a footprint that the edit names, or the complete
 * object. */
typedef struct {
    CpBatchPatch *patch;
    CpObjectText top;
    CpObjectSpan part;
    bool nested;
    size_t old_start;
    size_t old_len;
    CpObjectPlace place;
} CpBatchTarget;

bool cp_batch_refuse(CpError *error, const char *reason, const char *message);

CpBatchClass cp_batch_class(CpObjectName type);

/* Collect the keys of all edits and sort them. */
bool cp_batch_collect(CpBatchPlanner *planner);
/* Read the board one time and find all keys. */
bool cp_batch_survey(CpBatchPlanner *planner);
CpBatchKey *cp_batch_find(CpBoardBatch *batch, const char *value, bool net);
/* token is a value of the board. */
CpBatchKey *cp_batch_find_token(CpBoardBatch *batch, CpObjectText token, bool net);
void cp_batch_key_init(CpBatchKey *key, CpObjectText value, bool net);
/* Sort the keys and remove repeated ones. */
void cp_batch_sort_keys(CpBoardBatch *batch);

/* Find the groups of all keys. */
bool cp_batch_survey_groups(CpBatchPlanner *planner);
/* Refuse an object of the board in a locked group, or in a tuning pattern unless
 * patterns is true. */
bool cp_batch_check_groups(CpBatchPlanner *planner, CpObjectText object, bool patterns);
/* After all edits: remove the deleted objects from their groups. A group without
 * members is deleted too, and leaves its own groups. */
bool cp_batch_leave_groups(CpBatchPlanner *planner);
/* The same two steps for a part of a footprint and the groups in the footprint.
 * footprint is its position on the board. */
bool cp_batch_check_inner(CpBatchPlanner *planner, const CpBatchTarget *target);
bool cp_batch_leave_inner(CpBatchPlanner *planner, const char *deleted, size_t footprint);
bool cp_batch_copy_uuid(CpObjectText object, char out[CP_OBJECT_UUID_CAP]);

/* The change of the object at this position of the board, or NULL. */
CpBatchPatch *cp_batch_patch_at(CpBoardBatch *batch, size_t start);
/* The current text of the object at a position of the board. */
bool cp_batch_current(CpBatchPlanner *planner, size_t start, CpBatchTarget *target);
/* Start a new text in the memory, and record it as the change of the object. */
size_t cp_batch_begin(CpBoardBatch *batch);
bool cp_batch_store(CpBatchPlanner *planner, const CpBatchTarget *target, size_t start);
/* Refuse the edit and name the object that prevents it. */
bool cp_batch_conflict(CpBatchPlanner *planner, CpObjectText object, const char *reason,
                       const char *message);

/* Run one edit and record its changes. */
bool cp_batch_edit(CpBatchPlanner *planner, const CpBoardOp *edit);

uint64_t cp_batch_hash(const CpBoardWorkspace *board);

/* The digest of one object on the board. */
void cp_batch_digest_item(CpObjectText object, CpDigestItem *item);
/* Only the identity: the UUID, or without a UUID the name of the list. */
bool cp_batch_digest_identity(const char *type, const char *uuid, CpDigestItem *item);
void cp_batch_digest_uuid(const CpDigestItem *item, char out[CP_OBJECT_UUID_CAP]);

#endif
