#ifndef COPPERLINE_ROUTE_BOARD_INNER_H
#define COPPERLINE_ROUTE_BOARD_INNER_H

#include <stdbool.h>
#include <stdint.h>
#include "geom_board.h"
#include "route_board.h"

/* Internal: shared by the route_board files.
 *
 *   route_board.c         read the board, and add new copper
 *   route_board_move.c    route several nets, and move new copper
 *   route_board_net.c     the connected parts of one net, and its scene
 *   route_board_mask.c    the openings of the solder mask
 *   route_board_object.c  the names of objects in the way, and the edits
 */

/* The object number of an item: a kind and the number of a record. The first kinds are
 * those of CpBoardKind. */
enum {
    CP_ROUTE_OBJECT_SHIFT = 27,
    CP_ROUTE_OBJECT_MASK = 134217727,
    CP_ROUTE_OBJECT_AREA = 16,
    CP_ROUTE_OBJECT_EDGE = 17,
    CP_ROUTE_OBJECT_NEW = 18,
    CP_ROUTE_OBJECT_VIA_PAD = 19,
    CP_ROUTE_OBJECT_WIRE = 20
};

uint32_t cp_route_object_number(uint32_t kind, uint32_t index);

/* Set the error and return false. */
bool cp_route_refuse(CpError *error, const char *reason, const char *message);

/* The copper layers of a set, as bits. */
uint32_t cp_route_layers(const CpBoardLayerSet *set);

/* A shape of the job as a shape of the router. */
CpGeomShape cp_route_shape(const CpDsnJob *job, const CpDsnShape *shape);

/* The clearance of the net class of a net of the job, or of copper without a net. */
int32_t cp_route_net_clearance(const CpRouteBoard *work, uint32_t net);

bool cp_route_boxes_touch(const CpBoardBox *first, const CpBoardBox *second);

/* The number of shapes that the openings of the solder mask have at most. */
uint32_t cp_route_mask_shapes(const CpBoardIndex *index);
/* Add the openings that are drawn in the region of the scene. The list has the memory for
 * them. */
bool cp_route_add_openings(CpRouteBoard *work, CpGeomShapes *list, CpError *error);
/* Close the openings that have no copper of the net. The pieces of the net are complete. */
void cp_route_close_openings(CpRouteBoard *work);

/* Replace all new copper by this copper. It can be the copper of the board itself. */
void cp_route_board_put_back(CpRouteBoard *work, const CpRouteNew *copper, uint32_t count);

/* Add an item if there is space, and count it. */
void cp_route_put_item(CpRouteBoard *work, const CpRouteItem *item);

#endif
