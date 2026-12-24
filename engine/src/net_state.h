#ifndef COPPERLINE_NET_STATE_H
#define COPPERLINE_NET_STATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "net_graph.h"
#include "net_sheet.h"

/* The complete connection state of a net, as one hash.
 *
 * It has each object of the net on all sheets: its kind, its UUID, its name, the
 * number and the type of a pin, and what touches the object. It has no position,
 * so a net that only moves as a whole keeps its state. An object without a UUID
 * is known by its position only, so its state has the position.
 *
 * Here a net is as large as possible: all that touches is connected, also if
 * KiCad connects it only with a junction, and a bus is one net with all that has
 * an entry to it. An equal state then says that nothing changed which a rule of
 * KiCad can use for the net. */

/* Why the net can be another one for KiCad. */
typedef enum {
    CP_DOUBT_NONE = 0,
    /* A name has a text variable, which only KiCad resolves. */
    CP_DOUBT_VARIABLE = 1,
    /* A sheet file has the bus aliases of an earlier format. */
    CP_DOUBT_ALIAS = 2,
    /* A sheet cannot be read, or the project is over a limit. */
    CP_DOUBT_LIMIT = 3
} CpDoubt;

enum {
    /* A label of the same sheet has a text variable. */
    CP_FLAG_VARIABLE = 1,
    CP_FLAG_BUS = 2
};

typedef struct {
    CpNetGraph graph;
    /* One sheet file: each object, and what touches it. */
    uint64_t object[CP_RV_MAX_DRIVERS];
    uint64_t touch[CP_RV_MAX_DRIVERS];
    uint64_t sums[CP_GRAPH_MAX_NODES];
    /* The flags CP_FLAG_VARIABLE and CP_FLAG_BUS of each net. */
    uint8_t flags[CP_GRAPH_MAX_NODES];
    CpDoubt doubt;
    bool alias;
    /* All texts of the project that have a text variable. */
    uint64_t variables;
} CpNetState;

void cp_state_start(CpNetState *state, const CpSnapshot *snapshot);
/* The first step, for the text of each sheet file. */
void cp_state_text(CpNetState *state, const char *file, const char *text,
                   size_t length);
/* The first step for a file: follow it. The nets are then those of
 * CP_RV_ALL_LINES, with all that touches. */
void cp_state_follow(CpNetState *state, const CpNetSheet *x);
/* The first step for each use of the file. */
void cp_state_add(CpNetState *state, const CpNetSheet *x);
/* After the first step of all files. */
void cp_state_join(CpNetState *state);
/* The second step, for a file and then for each use of it. */
void cp_state_touch(CpNetState *state, const CpNetSheet *x);
void cp_state_sum(CpNetState *state, const CpNetSheet *x);
/* The state of a net after the last step, and why it is not sure. */
uint64_t cp_state_of(const CpNetState *state, uint32_t top);
CpDoubt cp_state_doubt(const CpNetState *state, uint32_t top);

#endif
