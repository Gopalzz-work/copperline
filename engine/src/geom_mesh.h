#ifndef COPPERLINE_GEOM_MESH_H
#define COPPERLINE_GEOM_MESH_H

#include <stdbool.h>
#include <stdint.h>
#include "geom.h"
#include "geom_math.h"

/* The triangles of a mesh, for geom_*.c only.
 *
 * The mesh starts as a square that is larger than each permitted board. Points
 * and lines are added to it. turn of a side is the number of outlines that have
 * their area on the left of the side, minus those with it on the right. A side
 * with turn 0 is no edge and can change. Sides next to each other in two
 * triangles have opposite signs. */

enum {
    /* Half the size of the start square. */
    CP_GEOM_CORNER = 1073741823,
    CP_GEOM_NONE = -1,
    CP_GEOM_MANY = -2
};

/* The side of a triangle from corner side to the next corner. */
typedef struct {
    int32_t triangle;
    int32_t side;
} CpGeomEdge;

/* A list of triangles that uses their queued and port fields. */
typedef struct {
    int32_t head;
} CpGeomQueue;

/* Start an empty mesh in the free part of the memory. */
bool cp_geom_tri_start(CpGeomMesh *mesh);
/* Keep the first problem. Return false. */
bool cp_geom_fail(CpGeomMesh *mesh, CpGeomStatus status);

CpGeomSide cp_geom_tri_side(const CpGeomMesh *mesh, CpGeomEdge edge);
/* The same side in the triangle next to it. */
CpGeomEdge cp_geom_tri_mate(const CpGeomMesh *mesh, CpGeomEdge edge);
/* The corner number of a vertex, or CP_GEOM_NONE. */
int32_t cp_geom_tri_corner(const CpGeomTriangle *triangle, int32_t vertex);

/* A triangle that contains the point, also on its edge. */
int32_t cp_geom_tri_find(const CpGeomMesh *mesh, CpBoardPoint point);
/* The same with a start: a triangle that is near, or CP_GEOM_NONE. */
int32_t cp_geom_tri_find_from(const CpGeomMesh *mesh, int32_t near, CpBoardPoint point);
/* The same for a finished mesh. A triangle with copper wins against one without
 * copper, because a point on the edge is on the copper. */
int32_t cp_geom_tri_best(const CpGeomMesh *mesh, CpBoardPoint point);
int32_t cp_geom_tri_best_from(const CpGeomMesh *mesh, int32_t near, CpBoardPoint point);
/* The vertex at a point. Add it if necessary. CP_GEOM_NONE is a failure. */
int32_t cp_geom_tri_point(CpGeomMesh *mesh, CpBoardPoint point);
/* Add a second vertex at the place of this one. No triangle uses it. */
int32_t cp_geom_tri_copy(CpGeomMesh *mesh, int32_t vertex);
/* Add a line. Lines that cross get a common corner. */
bool cp_geom_tri_line(CpGeomMesh *mesh, const CpGeomLine *line);
/* Remove a line that is a side of a triangle. */
void cp_geom_tri_clear(CpGeomMesh *mesh, CpGeomEdge edge);
/* Change the sides that are no edges until no corner that a triangle can see is
 * in its circle. */
bool cp_geom_tri_settle(CpGeomMesh *mesh);

void cp_geom_queue_add(CpGeomMesh *mesh, CpGeomQueue *queue, int32_t triangle);
int32_t cp_geom_queue_take(CpGeomMesh *mesh, CpGeomQueue *queue);

#endif
