#ifndef COPPERLINE_ROUTE_BOARD_INNER_H
#define COPPERLINE_ROUTE_BOARD_INNER_H

#include <stdbool.h>
#include <stdint.h>
#include "geom_board.h"
#include "route_board.h"
#include "route_inner.h"

/* Internal: shared by the route_board files.
 *
 *   route_board.c         read the board, and add new copper
 *   route_board_contact.c copper of two nets that touches before the route
 *   route_board_net.c     the connected parts of one net, and its scene
 *   route_board_arc.c     arcs that are a circle for KiCad
 *   route_board_ring.c    the unused copper that KiCad brings back
 *   route_board_mask.c    the openings of the solder mask
 *   route_board_check.c   the check of the new copper, and the answer
 *   route_board_object.c  the names of objects in the way, and the edits
 */

/* The object number of an item: a kind and the number of a record. The first kinds are
 * those of CpBoardKind. */
enum {
    CP_ROUTE_OBJECT_SHIFT = 27,
    CP_ROUTE_OBJECT_MASK = 134217727,
    CP_ROUTE_OBJECT_EDGE = 17,
    CP_ROUTE_OBJECT_NEW = 18,
    /* The corners of the area around a pad with unused copper. */
    CP_ROUTE_RING_POINTS = 4,
    /* The work to compare one side of a shape with one side of another one. */
    CP_ROUTE_STEPS_PER_PAIR = 4,
    /* In area_clearances: new copper of each net can be at the side of this area. */
    CP_ROUTE_ONLY_AREA = -1
};

uint32_t cp_route_object_number(uint32_t kind, uint32_t index);

/* Set the error and return false. */
bool cp_route_refuse(CpError *error, const char *reason, const char *message);

/* The copper layers of a set, as bits. */
uint32_t cp_route_layers(const CpBoardLayerSet *set);
/* All copper layers of the board. */
uint32_t cp_route_all_layers(const CpRouteBoard *work);

/* A shape of the job as a shape of the router. */
CpGeomShape cp_route_shape(const CpDsnJob *job, const CpDsnShape *shape);

/* The clearance of the net class of a net of the job, or of copper without a net. */
int32_t cp_route_net_clearance(const CpRouteBoard *work, uint32_t net);
/* The clearance of the class of the job. It can be larger. */
int32_t cp_route_class_clearance(const CpDsnJob *job, uint32_t net);

bool cp_route_boxes_touch(const CpBoardBox *first, const CpBoardBox *second);

/* Add an item. When there is no space, full is set. */
void cp_route_put_item(CpRouteBoard *work, const CpRouteItem *item);

/* The number of arcs of the board, and the lines across the openings of those that are almost a
 * circle. Each line is one item with two points. */
uint32_t cp_route_arc_count(const CpBoardIndex *index);
void cp_route_add_arcs(CpRouteBoard *work);

/* The number of shapes that the openings of the solder mask have at most. */
uint32_t cp_route_mask_shapes(const CpBoardIndex *index);
/* Add the openings that are drawn in the region of the scene. The list has the memory for
 * them. */
bool cp_route_add_openings(CpRouteBoard *work, CpGeomShapes *list, CpError *error);
/* Close the openings that have no copper of the net. The pieces of the net are complete. */
void cp_route_close_openings(CpRouteBoard *work);

/* Close the places where new copper of the net would bring back unused copper that has no
 * space. */
void cp_route_close_rings(CpRouteBoard *work);

/* Find the nets whose copper touches copper of another net on the board before a route. Copper that
 * touches copper of a net with a larger clearance gets that clearance. Return
 * false when there is not sufficient memory. */
bool cp_route_mark_contacts(CpRouteBoard *work, const CpRouteMemory *scratch, CpError *error);

/* Look for a short circuit on the board before a route (cp_ses_trial). */
bool cp_route_board_trial(const CpRouteBoard *work, const CpRouteMemory *scratch, CpError *error);

/* Make the scene and the rule for one net. The groups of the scene are the parts of
 * the net that are not connected yet. */
bool cp_route_board_net(CpRouteBoard *work, const CpRouteBoardNet *net, CpError *error);

/* Add one piece of new copper that cp_route_board_run made for the same board without some of its
 * own tracks. minimum is the smallest width of its request. Nothing is measured here: use
 * cp_route_board_check. */
bool cp_route_board_put(CpRouteBoard *work, const CpRouteNew *copper, int32_t minimum, CpError *error);

/* Add the complete connections of a result to the new copper. It must be the result for the scene
 * and the rule of the last cp_route_board_net. */
bool cp_route_board_keep(CpRouteBoard *work, const CpRouteResult *result, CpError *error);

#endif
