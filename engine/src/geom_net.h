#ifndef COPPERLINE_GEOM_NET_H
#define COPPERLINE_GEOM_NET_H

#include <stdbool.h>
#include <stdint.h>
#include "geom.h"
#include "geom_mesh.h"

/* Parts that the two searches in geom_path.c and geom_neck.c share. */

/* The triangles of the ports, or CP_GEOM_NONE for a port without copper. */
typedef struct {
    int32_t from[CP_GEOM_MAX_PORTS];
    int32_t to[CP_GEOM_MAX_PORTS];
    uint32_t skipped;
} CpGeomPlaces;

/* A queue with the smallest key first, in the steps of the memory. */
typedef struct {
    CpGeomStep *steps;
    uint32_t capacity;
    uint32_t count;
} CpGeomHeap;

/* Check the net and the ends, and find the triangles of the ports. */
CpGeomStatus cp_geom_ends_find(const CpGeomNet *net, const CpGeomEnds *ends,
                               CpGeomPlaces *places);
CpGeomHeap cp_geom_heap(const CpGeomNet *net);
bool cp_geom_heap_push(CpGeomHeap *heap, const CpGeomStep *step);
bool cp_geom_heap_pop(CpGeomHeap *heap, CpGeomStep *step);

/* A large circle in the copper that covers a point: see geom_room.c. The triangle
 * has copper and contains the point. The width is not larger than enough. */
CpGeomCircle cp_geom_circle_at(const CpGeomMesh *mesh, int32_t triangle, CpBoardPoint point,
                               double enough);
/* The points of two edges that the circle touches. They are the same when it
 * touches only one. */
CpGeomSide cp_geom_circle_touch(const CpGeomMesh *mesh, const CpGeomCircle *circle);

#endif
