#ifndef COPPERLINE_SES_READ_H
#define COPPERLINE_SES_READ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "dsn_job.h"
#include "status.h"

/* A straight track of a router session. fixed means that the session marks it
 * as locked. added is set by cp_ses_check: the track is not locked copper of the
 * job. The added tracks and vias replace all unlocked ones of the job. kept is also set
 * there: the track is added, and it is an unlocked one of the job at its place. */
typedef struct {
    CpBoardPoint ends[2];
    uint32_t net;
    int32_t width;
    uint32_t line;
    CpBoardLayer layer;
    bool fixed;
    bool added;
    bool kept;
} CpSesWire;

typedef struct {
    CpBoardPoint position;
    uint32_t net;
    uint32_t type;
    uint32_t line;
    bool fixed;
    bool added;
    bool kept;
} CpSesVia;

/* The content of a session. The caller owns the arrays. components needs one
 * entry for each component of the job. After a refusal, line and net say where:
 * line is 0 and net is CP_BOARD_NONE when there is no position. */
typedef struct {
    CpSesWire *wires;
    uint32_t wire_capacity;
    uint32_t wire_count;
    CpSesVia *vias;
    uint32_t via_capacity;
    uint32_t via_count;
    unsigned char *components;
    uint32_t component_capacity;
    uint32_t line;
    uint32_t net;
} CpRouterSession;

/* Read a complete Specctra session that Freerouting made from a file of
 * cp_dsn_write. The reader refuses every item that it does not know, except
 * inside "parser" and "library_out": it skips these two parts, because nothing
 * uses their content. A changed
 * footprint, a pin swap and an unknown net, layer or via are errors here. A
 * session is safe to use only after cp_ses_check accepted it too. */
bool cp_ses_read(const char *text, size_t len, const CpDsnJob *job,
                 CpRouterSession *session, CpError *error);

#endif
