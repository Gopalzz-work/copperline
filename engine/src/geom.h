#ifndef COPPERLINE_GEOM_H
#define COPPERLINE_GEOM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_types.h"

/* Measure real copper: distance, area, path length and the narrowest neck.
 *
 *     cp_geom_mesh_begin(&mesh, &memory)
 *     cp_geom_mesh_add(&mesh, &shape)          for each shape of one net
 *     cp_geom_mesh_finish(&mesh)               on one layer
 *     cp_geom_net_init(&net, ...)              the layers and the vias
 *     cp_geom_path, cp_geom_neck, cp_geom_cover
 *
 * A mesh divides one layer into triangles with copper and triangles without
 * copper. Overlapping shapes become one area, and the double line between a
 * zone and its holes is no edge. Thus a path stays in the copper that is there.
 *
 * All coordinates are whole nanometres. Every decision about left, right,
 * inside and outside uses exact integers, so the result does not depend on the
 * machine or on the order of the measurements. There is no allocation: the
 * caller supplies CpGeomMemory. A full memory is an error, never a result.
 * Keep docs/copper-geometry.md in step. */

enum {
    /* Copper outside +/- 1 m has no exact result. KiCad permits 2.1 m. */
    CP_GEOM_MAX_NM = 1000000000,
    CP_GEOM_MAX_LAYERS = 32,
    /* The points of a full circle, for a round pad or track end. */
    CP_GEOM_MIN_ROUND = 16,
    CP_GEOM_MAX_ROUND = 256,
    /* A curve is at most this far from its line of points, up to a radius of
     * 13 mm. Above it, CP_GEOM_MAX_ROUND gives a radius / 13280. */
    CP_GEOM_ROUND_ERROR_NM = 1000,
    CP_GEOM_ARC_POINTS = 4099,
    /* The largest radius of a shape in a mesh. */
    CP_GEOM_MAX_RADIUS_NM = 500000000
};

typedef enum {
    CP_GEOM_OK = 0,
    /* A shape has no points, too few points for an area, or a bad radius. */
    CP_GEOM_BAD_SHAPE = 1,
    /* A coordinate is outside CP_GEOM_MAX_NM. */
    CP_GEOM_OUT_OF_RANGE = 2,
    /* The memory of the caller is full. */
    CP_GEOM_FULL = 3,
    /* An outline crosses itself, so inside and outside are not clear. */
    CP_GEOM_CROSSED = 4,
    /* A port is not on copper of its layer. */
    CP_GEOM_OFF_COPPER = 5,
    /* There is no copper between the ports. */
    CP_GEOM_NOT_CONNECTED = 6,
    /* The work limit was reached before there was a result. */
    CP_GEOM_LIMIT = 7
} CpGeomStatus;

/* ---- Shapes ------------------------------------------------------------ */

/* All points that are not farther than radius from the line through points.
 * A filled shape also has the area inside the closed line.
 *   round pad or via: 1 point     oval pad or track: 2 points
 *   rectangle: 4 points, filled   round corners: the inner 4 points, filled
 *   zone fill: its polygon, filled, radius 0
 *   arc: the points from cp_geom_arc */
typedef struct {
    const CpBoardPoint *points;
    uint32_t count;
    int32_t radius;
    bool filled;
} CpGeomShape;

/* The shortest line between two shapes. from is on the first shape and to is on
 * the second. distance is 0 when they touch or overlap: from and to are then
 * the same point in both shapes. */
typedef struct {
    int64_t distance;
    CpBoardPoint from;
    CpBoardPoint to;
} CpGeomGap;

/* Lengths are rounded to the nearest nanometre. */
CpGeomStatus cp_geom_distance(const CpGeomShape *first, const CpGeomShape *second,
                              CpGeomGap *gap);

/* How deep a point is in a shape: the distance to the edge, negative outside.
 * A via with radius r is completely in a pad when the depth is at least r. Use
 * a mesh for a zone, because its double lines count as edges here. */
CpGeomStatus cp_geom_depth(const CpGeomShape *shape, CpBoardPoint point,
                           int64_t *depth);

/* The box around a shape, with its radius. */
CpGeomStatus cp_geom_box(const CpGeomShape *shape, CpBoardBox *box);

/* An arc in three points: start, a point on the arc, and end. The three points
 * are on one line for a straight track. The result has at most capacity
 * points, with the first and the last point of the arc. CP_GEOM_ARC_POINTS are
 * always sufficient. */
typedef struct {
    CpBoardPoint start;
    CpBoardPoint mid;
    CpBoardPoint end;
} CpGeomArc;

CpGeomStatus cp_geom_arc(const CpGeomArc *arc, CpBoardPoint *points,
                         uint32_t capacity, uint32_t *count);

/* The length of a line of points, for example of a track. */
int64_t cp_geom_length(const CpBoardPoint *points, uint32_t count);

/* ---- Copper of one layer ----------------------------------------------- */

/* One corner of the mesh. triangle is one triangle with this corner. before and
 * after are the corners next to it on the edge of the copper, which is on the
 * left. They are -1 for none and -2 when two edges touch at this corner. cost
 * and back belong to the search. */
typedef struct {
    CpBoardPoint at;
    double cost;
    int32_t back;
    int32_t triangle;
    int32_t before;
    int32_t after;
} CpGeomVertex;

/* A triangle has its corners counterclockwise for x to the right and y up.
 * next[i] and turn[i] belong to the side from corner i to corner i + 1.
 * part is the number of the copper piece, from 1. It is 0 for the area around
 * the copper, and negative for a hole in the copper: each hole has a number.
 * queued, port, back and cost belong to the construction and the search. */
typedef struct {
    int32_t vertex[3];
    int32_t next[3];
    int16_t turn[3];
    int16_t queued;
    int32_t part;
    int32_t port;
    int32_t back;
    double cost;
} CpGeomTriangle;

typedef struct {
    CpBoardPoint from;
    CpBoardPoint to;
    int32_t turn;
} CpGeomLine;

/* One entry of the search queue. */
typedef struct {
    double key;
    double cost;
    int32_t root;
    int32_t left;
    int32_t right;
    int32_t side;
} CpGeomStep;

/* The arrays of the caller. All meshes of a net can use one memory: each mesh
 * keeps its part, and the next one starts after it. Set the used counts to 0 to
 * use the memory again. A mesh with n corners has at most 2 n triangles. The
 * lines and the steps are empty between two calls. */
typedef struct {
    CpGeomVertex *vertices;
    uint32_t vertex_capacity;
    uint32_t vertices_used;
    CpGeomTriangle *triangles;
    uint32_t triangle_capacity;
    uint32_t triangles_used;
    CpGeomLine *lines;
    uint32_t line_capacity;
    uint32_t lines_used;
    CpGeomStep *steps;
    uint32_t step_capacity;
} CpGeomMemory;

/* The copper of one net, or of any other set of shapes, on one layer. area is
 * in square nanometres. */
typedef struct {
    CpGeomMemory *memory;
    CpGeomVertex *vertices;
    uint32_t vertex_count;
    CpGeomTriangle *triangles;
    uint32_t triangle_count;
    CpGeomStatus status;
    CpBoardBox box;
    uint32_t shape_count;
    uint32_t piece_count;
    uint32_t hole_count;
    double area;
    int32_t last;
} CpGeomMesh;

void cp_geom_mesh_begin(CpGeomMesh *mesh, CpGeomMemory *memory);
/* Add copper. The first problem stays in the mesh, and finish returns it. */
CpGeomStatus cp_geom_mesh_add(CpGeomMesh *mesh, const CpGeomShape *shape);
/* Join the shapes and find the pieces and the holes. A mesh without a shape is
 * permitted: it has no copper. */
CpGeomStatus cp_geom_mesh_finish(CpGeomMesh *mesh);

/* The piece of copper at a point, from 1. 0 is outside, and a negative number
 * is a hole. A point on the edge is on the copper. */
int32_t cp_geom_part_at(const CpGeomMesh *mesh, CpBoardPoint point);
/* The area of one piece or hole, in square nanometres. */
double cp_geom_part_area(const CpGeomMesh *mesh, int32_t part);

/* The shortest line from a shape to the copper. distance is 0 when copper is in
 * the shape. Return CP_GEOM_NOT_CONNECTED for a mesh without copper. */
CpGeomStatus cp_geom_mesh_distance(const CpGeomMesh *mesh, const CpGeomShape *shape,
                                   CpGeomGap *gap);

/* The shortest line from a point to an outer edge of the copper. Holes, such as
 * the clearance around a via, are not an outer edge. */
CpGeomStatus cp_geom_rim_distance(const CpGeomMesh *mesh, CpBoardPoint point,
                                  CpGeomGap *gap);

/* A part of a line without copper beneath it. part is 0 or a hole. */
typedef struct {
    CpBoardPoint from;
    CpBoardPoint to;
    int64_t length;
    int32_t part;
} CpGeomOpening;

/* The openings along a line, for example of a plane beneath a track. count is
 * the number of all openings. The array has the first capacity of them. */
typedef struct {
    CpGeomOpening *openings;
    uint32_t capacity;
    uint32_t count;
    int64_t length;
    int64_t open_length;
} CpGeomCover;

CpGeomStatus cp_geom_cover(const CpGeomMesh *mesh, const CpBoardPoint *points,
                           uint32_t count, CpGeomCover *cover);

/* ---- Copper of one net ------------------------------------------------- */

/* A connection between layers: a via, or a pad with a plated hole. layers has
 * one bit for each layer of the net that it touches. width is the copper that a
 * neck compares, for example the circumference of the hole. 0 is no limit. */
typedef struct {
    CpBoardPoint at;
    uint32_t layers;
    int32_t width;
} CpGeomLink;

/* depth is the position of each layer in the board, in nanometres. A path
 * through a link gets the difference as length. state belongs to the search: it
 * needs layer_count entries for each link. */
typedef struct {
    double cost;
    int32_t back;
    int32_t triangle;
    int32_t next;
} CpGeomLinkState;

typedef struct {
    CpGeomMesh *layers;
    const int64_t *depth;
    uint32_t layer_count;
    const CpGeomLink *links;
    uint32_t link_count;
    CpGeomLinkState *state;
    uint32_t state_capacity;
} CpGeomNet;

/* Check the net and find the copper of each link. A link that is not on copper
 * of one of its layers does not connect that layer. */
CpGeomStatus cp_geom_net_init(CpGeomNet *net);

/* A point on one layer. A pad is one or more ports: a pad with a plated hole
 * has one on each layer. */
typedef struct {
    CpBoardPoint at;
    uint32_t layer;
} CpGeomPort;

typedef struct {
    const CpGeomPort *from;
    uint32_t from_count;
    const CpGeomPort *to;
    uint32_t to_count;
} CpGeomEnds;

/* The shortest path in the copper. stops has the corners of the path, with the
 * two ports. A change of the layer is two stops at the same point. stop_count
 * is the number of all stops. The array has them only when they fit in
 * stop_capacity. length contains the depth between the layers. */
typedef struct {
    CpGeomPort *stops;
    uint32_t stop_capacity;
    uint32_t stop_count;
    uint32_t link_count;
    int64_t length;
    int64_t vertical;
} CpGeomPath;

CpGeomStatus cp_geom_path(CpGeomNet *net, const CpGeomEnds *ends, CpGeomPath *path);

/* The narrowest neck of the widest way between the ports. No wider track fits
 * from one port to the other. from and to are the two edges of the copper at
 * the neck. link is the via that limits the way, or -1. Several ways next to
 * each other do not add up: four spokes of 0.5 mm give 0.5 mm. The pads
 * themselves are not a neck. When no edge comes between the ports, the result
 * is the narrower width of the copper at the two ports. */
typedef struct {
    int64_t width;
    CpBoardPoint from;
    CpBoardPoint to;
    uint32_t layer;
    int32_t link;
} CpGeomNeck;

CpGeomStatus cp_geom_neck(CpGeomNet *net, const CpGeomEnds *ends, CpGeomNeck *neck);

#endif
