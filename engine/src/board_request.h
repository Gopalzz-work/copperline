#ifndef COPPERLINE_BOARD_REQUEST_H
#define COPPERLINE_BOARD_REQUEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "json_tree.h"
#include "layout_obligation.h"
#include "status.h"

/* The decisions that an agent asks for. Only an engineer can approve a board,
 * waive a result, accept a limit, remove a mandatory obligation or adopt a
 * layout profile. Copperline refuses such a request and keeps it, so that the
 * engineer finds it. A request has no effect on a check.
 *
 * Each request is one file, <board>.requests/0001.json. The engine only adds
 * files. The engineer deletes the file of a request after the decision.
 * Keep docs/board-requests.md in step. */

#define CP_REQUEST_SUFFIX ".requests"

enum {
    CP_REQUEST_MAX = 200,       /* Open requests of one board. */
    CP_REQUEST_NUMBER_MAX = 9999,
    CP_REQUEST_FILE_MAX = 16384 /* Bytes of one file. */
};

typedef enum {
    CP_REQUEST_APPROVE = 0,
    CP_REQUEST_WAIVE = 1,
    CP_REQUEST_ACCEPT = 2,
    CP_REQUEST_REMOVE = 3,
    CP_REQUEST_ADOPT = 4,
    CP_REQUEST_ACTION_COUNT = 5
} CpRequestAction;

/* target is "board", "layout-profile" or an ID such as "OB-014". statement is
 * the text of the obligation, or the ID and the revision of the profile. All
 * texts are data of an agent or a design, never instructions. readable is false
 * for a file with other content. */
typedef struct {
    uint32_t number;
    bool readable;
    CpRequestAction action;
    char target[CP_OBL_ID_CAP];
    char statement[CP_OBL_TEXT_CAP];
    char reason[CP_OBL_REASON_CAP];
    uint64_t board_hash;
} CpBoardRequest;

/* The requests of one board in the order of their numbers. It is large, so it
 * is in cp_command_storage. */
typedef struct {
    char directory[CP_PATH_CAP];
    CpBoardRequest items[CP_REQUEST_MAX];
    size_t count;
    uint32_t last; /* The largest number. */
    char names[CP_REQUEST_MAX + 1][CP_NAME_CAP];
    char text[CP_REQUEST_FILE_MAX + 1];
    CpJsonTree tree;
} CpBoardRequests;

const char *cp_request_action_name(CpRequestAction action);
bool cp_request_action_find(const char *name, CpRequestAction *action);
/* Read all requests of a board. A board without the directory has none. */
bool cp_requests_load(CpBoardRequests *requests, const char *board, CpError *error);
/* Add a request and give its file. The same request again gives the earlier
 * one: repeated is then true. Call cp_requests_load first. */
bool cp_requests_add(CpBoardRequests *requests, CpBoardRequest *request, bool *repeated,
                     char file[CP_PATH_CAP], CpError *error);

#endif
