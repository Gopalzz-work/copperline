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
} CpBatchPlanner;

bool cp_batch_refuse(CpError *error, const char *reason, const char *message);

CpBatchClass cp_batch_class(CpObjectName type);

/* Collect the keys of all edits and sort them. */
bool cp_batch_collect(CpBatchPlanner *planner);
/* Read the board one time and find all keys. */
bool cp_batch_survey(CpBatchPlanner *planner);
CpBatchKey *cp_batch_find(CpBoardBatch *batch, const char *value, bool net);

/* Run one edit and record its changes. */
bool cp_batch_edit(CpBatchPlanner *planner, const CpBoardOp *edit);

uint64_t cp_batch_hash(const CpBoardWorkspace *board);

#endif
