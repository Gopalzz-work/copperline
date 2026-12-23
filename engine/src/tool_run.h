#ifndef COPPERLINE_TOOL_RUN_H
#define COPPERLINE_TOOL_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_write.h"
#include "tool.h"
#include "tool_call.h"
#include "view_board.h"

/* The runs of one server. A call that needs more than two seconds becomes a
 * run: the client gets its ID at once and asks for the result later. The ID is
 * the only handle, so each client of any protocol revision can use it. A run
 * ends with its server. */

enum {
    CP_RUN_COUNT = 32,
    CP_RUN_ID_CAP = 40,
    CP_RUN_TIME_CAP = 24,
    CP_RUN_AFTER_MS = 2000,
    CP_RUN_POLL_MS = 1000,
    /* A result stays for this time, if the server does not need its slot. */
    CP_RUN_KEEP_MS = 600000
};

typedef enum {
    CP_RUN_FREE = 0,
    CP_RUN_QUEUED = 1,
    CP_RUN_RUNNING = 2,
    CP_RUN_STOPPING = 3, /* The cancellation waits for the next check. */
    CP_RUN_COMPLETED = 4,
    CP_RUN_FAILED = 5,   /* The time limit passed. */
    CP_RUN_CANCELLED = 6
} CpRunState;

/* length is the size of the report without its line end. created and updated
 * are the dates for the tasks extension. */
typedef struct {
    CpRunState state;
    char id[CP_RUN_ID_CAP];
    const CpTool *tool;
    uint64_t received;
    uint64_t started;
    uint64_t ended;
    char created[CP_RUN_TIME_CAP];
    char updated[CP_RUN_TIME_CAP];
    bool worked; /* It was not only in the queue. */
    bool given;  /* The client got the result. */
    bool is_error;
    bool picture;
    size_t length;
    char report[CP_TOOL_REPLY_MAX + 1];
} CpRun;

/* Only the last picture of a run stays. picture_run is its slot. */
typedef struct {
    uint64_t start;
    unsigned long long number;
    unsigned time_limit_ms;
    CpRun runs[CP_RUN_COUNT];
    int picture_run;
    size_t picture_size;
    uint8_t picture[CP_VIEW_PNG_CAP];
} CpRunStore;

void cp_run_start(CpRunStore *store, uint64_t now, unsigned time_limit_ms);
/* Give a call a run. Return its slot, or CP_TOOL_RUN_NONE when no slot has a
 * run that ended. */
int cp_run_open(CpRunStore *store, const CpToolCall *call, CpRunState state, uint64_t now);
/* The slot of an ID, or CP_TOOL_RUN_NONE. */
int cp_run_find(const CpRunStore *store, const char *id);
void cp_run_set(CpRun *run, CpRunState state, uint64_t now);
bool cp_run_ended(const CpRun *run);
const char *cp_run_state_name(CpRunState state);
/* Write the state of a run: copperline.board-run.v1. */
void cp_run_write(CpSink *out, const CpRunStore *store, const CpRun *run,
                  const char *operation, uint64_t now);
/* Write the members of a task of the tasks extension. */
void cp_run_write_task(CpJsonWriter *w, const CpRun *run);

#endif
