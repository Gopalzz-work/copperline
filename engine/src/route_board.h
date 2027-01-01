#ifndef COPPERLINE_ROUTE_BOARD_H
#define COPPERLINE_ROUTE_BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_batch.h"
#include "board_index.h"
#include "dsn_board.h"
#include "route.h"
#include "ses_check.h"
#include "status.h"

/* The local router on an open KiCad board.
 *
 *     cp_dsn_board_job(&index, &rules, &request, &memory, &board, &error)
 *         with request.keep_tracks = true
 *     cp_route_board_open(&work, &source, &options, &memory, &scratch, &error)
 *     cp_route_board_run(&work, &net, &scratch, &result, &error)      for each net
 *     cp_route_board_check(&work, &scratch, &error)                   one time
 *         cp_route_board_answer(&work, &net)                          for each net
 *     cp_route_board_edits(&work, &edits, &error)                     for cp_board_batch_plan
 *
 * The copper, the holes, the areas and the rules come from the job for the external
 * router, so both routers obey the same rules of KiCad. That job has limits: see
 * dsn_board.h. It does not use the custom rules (.kicad_dru). The local router also
 * keeps new copper away from the shapes on the layer "Margin", as from the board edge, and
 * from openings of the solder mask that are drawn as shapes, zones or pads without copper. It
 * does not know texts in the mask, and the openings around the pads of other nets.
 *
 * The router never changes copper that is on the board. New copper is only in the
 * edits. The new copper of a net is an obstacle for the next nets, and a net can start
 * from its own new copper.
 *
 * cp_route_board_run says what the router did. Only cp_route_board_answer says if a net is
 * connected. It uses the check of ses_check.h on all copper of the board and all new copper, and
 * no data of the router. Before this check, and after each change of the new copper, the answer is
 * CP_ROUTE_NOT_CHECKED, and there are no edits.
 *
 * A complete net is still no proof for the board. Fill the zones, and then check the
 * routed board with the DRC of KiCad. It can report solder_mask_bridge or starved_thermal for a
 * complete net, and a new track can cut a zone of another net: with through_zones, and also where the zone
 * has no filling in the file. These functions do not look for that. CpRouteNetFacts.cut is always false
 * here, so a net can be complete although new copper cuts its zone. Only cp_route_plan_run finds
 * these zones (route_move.h).
 *
 * Nothing here allocates memory. All arrays are in the memory of the caller. The
 * index, the job and this memory must stay the same until the edits are made. The scratch memory
 * is free after each call. */

enum {
    /* The largest number of pieces of copper of one net: pads, tracks, vias and parts of zones. */
    CP_ROUTE_MAX_PIECES = 8192
};

/* rules is the object that made the job. */
typedef struct {
    const CpBoardIndex *index;
    const CpDsnRules *rules;
    const CpDsnBoard *board;
} CpRouteBoardSource;

typedef struct {
    /* The number of new tracks and vias of all nets together. */
    uint32_t new_capacity;
    /* The distance from a new via to a pad without a hole of its own net, so that the
     * solder does not flow into the hole. */
    int32_t via_to_pad;
    /* The distance from new copper to an opening of the solder mask without copper of the
     * net (solder_mask_to_copper_clearance of the board). */
    int32_t mask_clearance;
    /* If false, the filled copper of a zone of another net is copper as each other one. If
     * true, a new track can go through it. KiCad must then fill the zones again, and the
     * zone can become two parts. A teardrop is always copper. */
    bool through_zones;
} CpRouteBoardOptions;

/* The net to route. pads has the records of the pads to connect, in the index. With
 * pad_count 0 the router connects all copper of the net, except the zones. width is the width that the
 * router wants. 0 is the width of the net class. min_width is the one that it can use
 * where there is no space, and 0 is the same as width. A width below the net class is only
 * used when one of the two is in the request. No width is below the minimum of the board. A new
 * via is the via of the net class. layers has one bit for each copper layer for new
 * tracks. 0 is each layer of the job, and another layer is refused. */
typedef struct {
    uint32_t net;
    const uint32_t *pads;
    uint32_t pad_count;
    int32_t width;
    int32_t min_width;
    uint32_t layers;
    bool no_vias;
    /* A new via can be in a pad without a hole of its own net. */
    bool via_in_pad;
} CpRouteBoardNet;

/* A new track, or a via with both points equal. size is the width of a track or the
 * diameter of a via. drill is 0 for a track. */
typedef struct {
    CpBoardPoint points[2];
    uint32_t net;
    int32_t size;
    int32_t drill;
    uint32_t layer;
} CpRouteNew;

/* Copper of the net. parent joins the pieces that touch. */
typedef struct {
    CpGeomShape shape;
    CpBoardBox box;
    uint32_t layers;
    uint32_t parent;
    /* The pad of the job, or CP_BOARD_NONE. */
    uint32_t pad;
    /* The filled copper of a zone. */
    bool fill;
    /* Zones do not connect this pad. */
    bool no_zone;
} CpRoutePiece;

/* What the check found for a net of the job. open is the number of missing connections. alone is
 * the same without the zones. minimum is the smallest width that a request permits, or 0. */
typedef struct {
    uint32_t open;
    uint32_t alone;
    int32_t minimum;
    /* The clearance of the net. In the job, a net class has a larger one when the copper of a via
     * is narrow around its hole. Here, the hole is an item. */
    int32_t clearance;
    uint32_t pads;
    /* Before the route, copper of the net touches copper or a hole of another net. */
    bool contact;
    /* A zone of the net can lose copper, because of new or removed copper. Only cp_route_plan_run sets this.
     * Without a plan it is always false, also for a zone without a filling. */
    bool cut;
} CpRouteNetFacts;

/* scene and rule are those of the last cp_route_board_run. facts is the result of the last
 * check: use it only when checked is true. The other fields are internal. */
typedef struct {
    CpRouteScene scene;
    CpRouteRule rule;
    CpSesResult facts;
    bool checked;
    /* After a check that refused the new copper: its net and its number in copper, or
     * CP_BOARD_NONE. */
    uint32_t refused_net;
    uint32_t refused_copper;

    CpRouteBoardOptions options;
    CpRouteBoardSource source;
    CpDsnJob job;
    CpRouteItem *items;
    /* The first items are the areas of the job. Their distance follows the net. */
    uint32_t area_count;
    /* The clearance of each area. It is larger than that of the job when the area is a drawing that
     * touches copper of a net with a larger clearance. */
    int32_t *area_clearances;
    /* The openings of the solder mask are areas too. Each net closes those that have no
     * copper of it. */
    uint32_t mask_first;
    uint32_t mask_count;
    uint32_t item_count;
    /* The first item of the pads. They have the order of the pads and their copper in the job. */
    uint32_t pad_first;
    /* The items of the board without the new copper. */
    uint32_t old_items;
    /* The items with the new copper, but without the areas for one net at the end. */
    uint32_t board_items;
    uint32_t item_capacity;
    /* An array was full, so something is missing in the scene. No function uses such a scene. */
    bool full;
    /* Not all copper of the net is an end, so a missing way is no proof. */
    bool ends_left_out;
    CpBoardPoint *points;
    uint32_t point_count;
    uint32_t point_capacity;
    /* The points without those of the areas for one net. */
    uint32_t board_points;
    /* The box of each item. An item that cannot be measured has a box around everything. */
    CpBoardBox *boxes;
    /* The work of the last cp_route_board_net, and its largest value. It is a part of the work of
     * cp_route_board_run. */
    uint64_t steps;
    uint64_t step_limit;
    /* One for each net of the index, and one more for copper without a net. */
    CpRouteNetFacts *nets;
    /* The connected part of each pad of the job, without the zones, from the last check. */
    uint32_t *parts;
    CpRoutePiece *pieces;
    uint32_t piece_count;
    uint32_t piece_capacity;
    CpRouteEnd *ends;
    CpRouteNew *copper;
    uint32_t copper_count;
    size_t memory_used;
} CpRouteBoard;

/* Read the board. The memory must be aligned for a uint64_t. A board with 5,000 pads needs about
 * 8 MiB. scratch needs CP_ROUTE_MEMORY, and more for a very large board. The function refuses a
 * board with a short circuit (board_short), as cp_ses_trial does. On an error, work cannot be
 * used. */
bool cp_route_board_open(CpRouteBoard *work, const CpRouteBoardSource *source,
                         const CpRouteBoardOptions *options, const CpRouteMemory *memory,
                         const CpRouteMemory *scratch, CpError *error);

/* Route one net, and add the complete connections to the new copper. The caller sets the arrays
 * of the result, as for cp_route_connect. The outcome is CP_ROUTE_REFUSED with an error when the
 * router did not start: for example for a net that CpDsnBoard.uses does not give to a router. If
 * there is no space for all new copper of the net, nothing is added.
 *
 * CP_ROUTE_COMPLETE says that the router has nothing more to do. It is no answer for the net: see
 * cp_route_board_answer. */
CpRouteOutcome cp_route_board_run(CpRouteBoard *work, const CpRouteBoardNet *net,
                                  const CpRouteMemory *scratch, CpRouteResult *result,
                                  CpError *error);

/* Remove the new copper of a net. */
void cp_route_board_remove(CpRouteBoard *work, uint32_t net);

/* Check all new copper together with the board (cp_ses_check). Return false when the check
 * refuses it, or when it cannot examine all of it. Then there is no answer, and there are no
 * edits. */
bool cp_route_board_check(CpRouteBoard *work, const CpRouteMemory *scratch, CpError *error);

typedef enum {
    /* Nothing is known, or only KiCad can say if the net is good. doubt has the reason. */
    CP_ROUTE_NOT_CHECKED = 0,
    /* All copper of the net is connected, without a zone. With a plan, also no zone of the net loses a
     * connection to a pad because of the call (route_move.h). Without a plan, a zone can lose one. */
    CP_ROUTE_NET_COMPLETE = 1,
    /* The pads of the request are connected, without a zone. Other copper of the net is not. */
    CP_ROUTE_NET_JOINED = 2,
    /* A connection is missing. */
    CP_ROUTE_NET_OPEN = 3
} CpRouteNetState;

/* Why a net cannot be complete, although no connection is missing. */
typedef enum {
    /* There was no check after the last change. */
    CP_ROUTE_DOUBT_NO_CHECK = 0,
    CP_ROUTE_DOUBT_NONE = 1,
    /* The net is not for a router (CpDsnBoard.uses), or it has less than two pads. */
    CP_ROUTE_DOUBT_NET = 2,
    /* The holes of a new via and of another via or pad are too near (near_vias). */
    CP_ROUTE_DOUBT_HOLES = 3,
    /* KiCad possibly brings back unused copper that is too near to other copper (near_rings). */
    CP_ROUTE_DOUBT_RINGS = 4,
    /* The project has custom rules, or the caller did not look for them. */
    CP_ROUTE_DOUBT_RULES = 5,
    /* Only a zone makes the connection, or a zone of the net can lose copper in this call (CpRoutePlan.cut).
     * KiCad must fill the zones first. */
    CP_ROUTE_DOUBT_ZONES = 6,
    /* Before the route, copper of the net possibly touches copper of another net. */
    CP_ROUTE_DOUBT_CONTACT = 7
} CpRouteDoubt;

/* missing is the number of missing connections of the net, or CP_BOARD_NONE when it is not known.
 * by_zones is the number of connections that only a zone makes. They are not in missing. */
typedef struct {
    CpRouteNetState state;
    CpRouteDoubt doubt;
    uint32_t missing;
    uint32_t by_zones;
} CpRouteBoardAnswer;

/* The state of a net after cp_route_board_check. Use the request of cp_route_board_run. */
CpRouteBoardAnswer cp_route_board_answer(const CpRouteBoard *work, const CpRouteBoardNet *net);

/* What a number in CpRouteResult.blockers or CpRouteItem.object is. */
typedef enum {
    /* An object of the board: ref is its record in the index. A pad or via of the net itself is
     * in the way when a via in it is not permitted, or when its unused copper has no space. */
    CP_ROUTE_ON_BOARD = 0,
    /* The edge of the board. */
    CP_ROUTE_ON_EDGE = 1,
    /* New copper: ref.index is its number in CpRouteBoard.copper. */
    CP_ROUTE_ON_NEW = 2
} CpRouteObjectKind;

typedef struct {
    CpRouteObjectKind kind;
    CpBoardRef ref;
} CpRouteObject;

CpRouteObject cp_route_board_object(uint32_t object);

/* The edits that make the new copper on the board. The caller supplies the arrays. ops
 * and specs need one entry for each piece of new copper, and text needs space for the
 * names of its nets and layers. */
typedef struct {
    CpBoardOp *ops;
    CpObjectSpec *specs;
    uint32_t capacity;
    char *text;
    size_t text_capacity;
    uint32_t count;
} CpRouteBoardEdits;

/* Return false without a successful check after the last change of the new copper. */
bool cp_route_board_edits(const CpRouteBoard *work, CpRouteBoardEdits *edits,
                          CpError *error);

#endif
