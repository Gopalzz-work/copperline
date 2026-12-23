#ifndef COPPERLINE_ROUTE_BOARD_H
#define COPPERLINE_ROUTE_BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_batch.h"
#include "board_index.h"
#include "dsn_board.h"
#include "route.h"
#include "status.h"

/* The local router on an open KiCad board.
 *
 *     cp_dsn_board_job(&index, &rules, &request, &memory, &board, &error)
 *         with request.keep_tracks = true
 *     cp_route_board_open(&work, &index, &rules, &board, &options, &memory, &error)
 *     cp_route_board_net(&work, &net, &error)           for each net
 *         cp_route_connect(&work.scene, &work.rule, &search, &result)
 *         cp_route_board_keep(&work, &result, &error)
 *     cp_route_board_edits(&work, &edits, &error)       for cp_board_batch_plan
 *
 * The copper, the holes, the areas and the rules come from the job for the external
 * router, so both routers obey the same rules of KiCad. That job has limits: see
 * dsn_board.h. It does not know the custom rules (.kicad_dru). The local router also
 * keeps new copper away from openings of the solder mask that are drawn as shapes, zones
 * or pads without copper. It does not know texts in the mask, and the openings around the
 * pads of other nets. So always check the routed board with KiCad.
 *
 * The router never changes copper that is on the board. New copper is only in the
 * edits. The copper that cp_route_board_keep adds is an obstacle for the next nets, and
 * a net can start from its own new copper.
 *
 * Nothing here allocates memory. All arrays are in the memory of the caller. The
 * index, the job and this memory must stay the same until the edits are made. */

typedef struct {
    /* The number of new tracks and vias that cp_route_board_keep can add. */
    uint32_t new_capacity;
    /* The minimums of the board (CpDsnRules.minimums). No track is narrower than
     * track_width, and no via is smaller than via_size, hole_size and via_ring permit. */
    CpDsnMinimums minimums;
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
 * pad_count 0 the router connects all pads of the net. width is the width that the
 * router wants. 0 is the width of the net class. min_width is the one that it can use
 * where there is no space, and 0 is the same as width. via_size and via_drill are the new
 * vias. 0 is the via of the net class. layers has one bit for each copper layer for new
 * tracks. 0 is each layer of the job. */
typedef struct {
    uint32_t net;
    const uint32_t *pads;
    uint32_t pad_count;
    int32_t width;
    int32_t min_width;
    int32_t via_size;
    int32_t via_drill;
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

/* Copper of the net that is on the board. parent joins the pieces that touch. */
typedef struct {
    CpGeomShape shape;
    CpBoardBox box;
    uint32_t layers;
    uint32_t parent;
    /* The pad of the job, or CP_BOARD_NONE. */
    uint32_t pad;
    /* The filled copper of a zone. */
    bool fill;
    /* KiCad makes the teardrops again when the tracks change, so no track ends there. */
    bool teardrop;
    /* Zones do not connect this pad. */
    bool no_zone;
} CpRoutePiece;

/* scene and rule are for cp_route_connect. The other fields are internal. */
typedef struct {
    CpRouteScene scene;
    CpRouteRule rule;
    CpRouteBoardOptions options;
    const CpBoardIndex *index;
    const CpDsnBoard *board;
    CpRouteItem *items;
    /* The first items are the areas of the job. Their distance follows the net. */
    uint32_t area_count;
    /* The openings of the solder mask are areas too. Each net closes those that have no
     * copper of it. */
    uint32_t mask_first;
    uint32_t mask_count;
    uint32_t item_count;
    /* The items of the board without the new copper. */
    uint32_t old_items;
    /* The items with the new copper, but without the areas for one net at the end. */
    uint32_t board_items;
    uint32_t item_capacity;
    CpBoardPoint *points;
    uint32_t point_count;
    uint32_t point_capacity;
    /* The clearance of each net of the job. In the job, a net class has a larger one when
     * the copper of a via is narrow around its hole. Here, the hole is an item. */
    int32_t *clearances;
    /* One byte for each net: its new copper can be moved. */
    unsigned char *movable;
    /* The pad of the index for each pad of the job, or CP_BOARD_NONE for a via that
     * the job has as a pad. */
    uint32_t *pads;
    CpRoutePiece *pieces;
    uint32_t piece_count;
    uint32_t piece_capacity;
    CpRouteEnd *ends;
    CpRouteNew *copper;
    uint32_t copper_count;
    size_t memory_used;
} CpRouteBoard;

/* Read the board. rules is the object that made the job. The memory must be aligned for a
 * uint64_t. A board with 5,000 pads needs about 8 MiB. On an error, work cannot be used. */
bool cp_route_board_open(CpRouteBoard *work, const CpBoardIndex *index,
                         const CpDsnRules *rules, const CpDsnBoard *board,
                         const CpRouteBoardOptions *options, const CpRouteMemory *memory,
                         CpError *error);

/* Make the scene and the rule for one net. The groups of the scene are the parts of
 * the net that are not connected yet. If there is one group, there is nothing to do, and
 * cp_route_connect says that the net is complete. The function refuses a net that
 * CpDsnBoard.uses does not give to a router. */
bool cp_route_board_net(CpRouteBoard *work, const CpRouteBoardNet *net, CpError *error);

/* Add the complete connections of the result to the board. Use the scene and the rule
 * of the last cp_route_board_net. If there is no space for all of them, nothing is
 * added. */
bool cp_route_board_keep(CpRouteBoard *work, const CpRouteResult *result, CpError *error);

/* Remove the new copper of a net. */
void cp_route_board_remove(CpRouteBoard *work, uint32_t net);

/* What a number in CpRouteResult.blockers or CpRouteItem.object is. */
typedef enum {
    /* An object of the board: ref is its record in the index. */
    CP_ROUTE_ON_BOARD = 0,
    /* The edge of the board. */
    CP_ROUTE_ON_EDGE = 1,
    /* New copper: ref.index is its number in CpRouteBoard.copper. */
    CP_ROUTE_ON_NEW = 2,
    /* An object of the board that the index has no record of, or two objects that are
     * at the same place. at is a point of it. */
    CP_ROUTE_ON_OTHER = 3
} CpRouteObjectKind;

typedef struct {
    CpRouteObjectKind kind;
    CpBoardRef ref;
    CpBoardPoint at;
} CpRouteObject;

CpRouteObject cp_route_board_object(const CpRouteBoard *work, uint32_t object);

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

bool cp_route_board_edits(const CpRouteBoard *work, CpRouteBoardEdits *edits,
                          CpError *error);

#endif
