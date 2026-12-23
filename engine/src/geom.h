#ifndef COPPERLINE_GEOM_H
#define COPPERLINE_GEOM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "board_types.h"

/* Measure real copper: distance, area, path length and the narrowest neck.
 *
 *     cp_geom_memory_reset(&memory)
 *     cp_geom_mesh_begin(&mesh, &memory)
 *     cp_geom_mesh_add(&mesh, &shape)          for each shape of one net
 *     cp_geom_mesh_finish(&mesh)               on one layer
 *     cp_geom_net_init(&net)                   the layers and the vias
 *     cp_geom_path, cp_geom_neck, cp_geom_cover
 *
 * A mesh divides one layer into triangles with copper and triangles without
 * copper. Overlapping shapes become one area, and the double line between a
 * zone and its holes is no edge. Thus a path stays in the copper that is there.
 *
 * All coordinates and lengths are whole nanometres. Every decision about left,
 * right, inside and outside uses exact integers, and the results do not depend
 * on the machine. There is no allocation: the caller supplies CpGeomMemory.
 *
 * Each function returns a status. The outputs have a meaning only with
 * CP_GEOM_OK, and with CP_GEOM_FULL where the function says so. Never use a
 * result after another status: the measurement did not run.
 * Keep docs/copper-geometry.md in step. */

enum {
    /* All copper must be in +/- 1 m, with the radius of its shape. KiCad
     * permits 2.1 m. The differences then fit in 31 bits and the products of
     * two differences in 63 bits. */
    CP_GEOM_MAX_NM = 1000000000,
    CP_GEOM_MAX_RADIUS_NM = 50000000,
    CP_GEOM_MAX_LAYERS = 32,
    CP_GEOM_MAX_PORTS = 64,
    /* The points of a line for a curve are on the curve. The line is at most
     * this far from it, on the inner side. Thus round copper in a mesh is up to
     * 1000 nm smaller than the real copper, and a distance to it is up to
     * 1000 nm larger. cp_geom_distance and cp_geom_depth use the exact radius. */
    CP_GEOM_ROUND_ERROR_NM = 1000,
    /* Sufficient points for each arc. */
    CP_GEOM_ARC_POINTS = 4100
};

typedef enum {
    /* A mesh or a net that is not finished. A zeroed structure has it. */
    CP_GEOM_NOT_READY = 0,
    CP_GEOM_OK = 1,
    /* No points, too few points for an area, a radius or a width that is not
     * permitted, no port, or a layer that the net does not have. */
    CP_GEOM_BAD_INPUT = 2,
    /* A coordinate, with the radius, is outside CP_GEOM_MAX_NM. */
    CP_GEOM_OUT_OF_RANGE = 3,
    /* An array of the caller is full. */
    CP_GEOM_FULL = 4,
    /* An outline crosses itself, so inside and outside are not clear. Only
     * cp_geom_mesh_finish returns it. */
    CP_GEOM_CROSSED = 5,
    /* The point, or each port of one end, is not on copper. */
    CP_GEOM_OFF_COPPER = 6,
    /* There is no copper, or no copper between the ports. */
    CP_GEOM_NOT_CONNECTED = 7,
    /* The construction or the search used its number of steps. The number
     * depends only on the size of the input and of the arrays, not on time. */
    CP_GEOM_LIMIT = 8
} CpGeomStatus;

/* ---- Shapes ------------------------------------------------------------ */

/* All points that are not farther than radius from the line through points.
 * A filled shape also has the area inside the closed line. Points can be equal,
 * and the area can be 0.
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

/* The shortest line between two objects. from is on the first one and to is on
 * the second. distance is 0 when they touch or overlap: from and to are then
 * the same point in both. */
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
 * a mesh and cp_geom_edge_distance for a zone or for a pad of several shapes. */
CpGeomStatus cp_geom_depth(const CpGeomShape *shape, CpBoardPoint point,
                           int64_t *depth);

/* The box around a shape, with its radius. */
CpGeomStatus cp_geom_box(const CpGeomShape *shape, CpBoardBox *box);

/* An arc in three points: start, a point on the arc, and end. The three points
 * are on one line for a straight track. */
typedef struct {
    CpBoardPoint start;
    CpBoardPoint mid;
    CpBoardPoint end;
} CpGeomArc;

/* The points of an arc, with its start and its end. CP_GEOM_FULL: the array has
 * only the first capacity points, so do not use it. */
CpGeomStatus cp_geom_arc(const CpGeomArc *arc, CpBoardPoint *points,
                         uint32_t capacity, uint32_t *count);

/* The length of a line of points, for example of a track. */
CpGeomStatus cp_geom_length(const CpBoardPoint *points, uint32_t count,
                            int64_t *length);

/* ---- Copper of one layer ----------------------------------------------- */

/* One corner of the mesh. triangle is one triangle with this corner. before and
 * after are the corners next to it on the edge of the copper. They are -1 for
 * none and -2 when two edges touch at this corner. cost and back belong to the
 * search. */
typedef struct {
    CpBoardPoint at;
    double cost;
    int32_t back;
    int32_t triangle;
    int32_t before;
    int32_t after;
} CpGeomVertex;

/* The corners a, b, c are in the order with (b - a) x (c - a) > 0. On the
 * screen, with y down, this is clockwise. next[i] is the triangle at the side
 * from corner i to corner i + 1, and turn[i] is not 0 when this side is an edge
 * of the copper. part is the number of the copper piece, from 1. It is 0 for
 * the area around the copper, and negative for a hole in the copper: each hole
 * has a number. The other fields belong to the construction and the search. */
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

/* The arrays of the caller. All meshes of a net can use one memory: a finished
 * mesh keeps its part, and the next one starts after it.
 *
 * vertices: for the largest mesh, all points of its shapes, with 16 to 512 for
 * each round one, and the points where outlines cross. The finished mesh is
 * smaller. triangles: 2 for each vertex. lines: 1 for each vertex. steps: for
 * the search only. An array that is too small gives CP_GEOM_FULL. */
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
    bool open;
} CpGeomMemory;

/* Use the arrays from their start again. All meshes in the memory are then not
 * valid. Call it one time before the first mesh. */
void cp_geom_memory_reset(CpGeomMemory *memory);

/* The copper of one net, or of any other set of shapes, on one layer. area is
 * in square nanometres. The box is empty for a mesh without copper. */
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
    int64_t area;
    int32_t last;
    bool open;
} CpGeomMesh;

/* Start a mesh. A memory builds one mesh at a time: until its finish, begin of
 * another mesh returns CP_GEOM_NOT_READY. */
CpGeomStatus cp_geom_mesh_begin(CpGeomMesh *mesh, CpGeomMemory *memory);
/* Add copper. The points are copied. After a problem the mesh accepts no more
 * shapes, and finish returns the same status. */
CpGeomStatus cp_geom_mesh_add(CpGeomMesh *mesh, const CpGeomShape *shape);
/* Join the shapes and find the pieces and the holes. A mesh without a shape is
 * permitted: it has no copper. A mesh with a problem gives its memory back, and
 * the finished meshes stay valid. */
CpGeomStatus cp_geom_mesh_finish(CpGeomMesh *mesh);

/* The piece of copper at a point, from 1. 0 is outside, and a negative number
 * is a hole. A point on the edge is on the copper. */
CpGeomStatus cp_geom_part_at(const CpGeomMesh *mesh, CpBoardPoint point,
                             int32_t *part);
/* The area of one piece or hole, in square nanometres. A part that the mesh
 * does not have gives CP_GEOM_BAD_INPUT. */
CpGeomStatus cp_geom_part_area(const CpGeomMesh *mesh, int32_t part, int64_t *area);

/* The shortest line from a shape to the copper. distance is 0 when copper is in
 * the shape. Return CP_GEOM_NOT_CONNECTED for a mesh without copper. */
CpGeomStatus cp_geom_mesh_distance(const CpGeomMesh *mesh, const CpGeomShape *shape,
                                   CpGeomGap *gap);

/* ANY is each edge of the copper. OUTER is only an edge next to the area around
 * all copper: not the edge of a hole, such as the clearance around a via, and
 * not the edge of copper in a hole. */
typedef enum {
    CP_GEOM_EDGE_ANY = 0,
    CP_GEOM_EDGE_OUTER = 1
} CpGeomEdgeKind;

/* The shortest line from a shape in the copper to an edge of the copper, for
 * example from a track to the edge of its plane. distance is 0 when an edge
 * goes through the shape. Return CP_GEOM_OFF_COPPER when the complete shape is
 * not on copper for ANY, or outside all copper for OUTER. */
CpGeomStatus cp_geom_edge_distance(const CpGeomMesh *mesh, const CpGeomShape *shape,
                                   CpGeomEdgeKind kind, CpGeomGap *gap);

/* A part of a line without copper beneath it. part is 0 or a hole. */
typedef struct {
    CpBoardPoint from;
    CpBoardPoint to;
    int64_t length;
    int32_t part;
} CpGeomOpening;

/* The openings along a line, for example of a plane beneath a track. length is
 * the length of the line. count and open_length are for all openings. With
 * CP_GEOM_FULL they are correct, and the array has the first capacity openings. */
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

/* A connection between layers: a via, or a pad with a plated hole. Bit i of
 * layers is the mesh CpGeomNet.layers[i], not the layer of the board. Its
 * copper must be in the mesh of each layer. width is the copper that a neck
 * compares, for example the circumference of the hole. It must be above 0.
 * INT32_MAX is no limit. */
typedef struct {
    CpBoardPoint at;
    uint32_t layers;
    int32_t width;
} CpGeomLink;

/* The search uses one entry for each link and layer. */
typedef struct {
    double cost;
    int32_t back;
    int32_t triangle;
    int32_t next;
} CpGeomLinkState;

/* depth is the position of each layer in the board, in nanometres. A path
 * through a link gets the difference as length. The caller sets all fields up
 * to state_capacity. cp_geom_net_init sets the others: joints is the number of
 * places where a link touches a layer, and joints_skipped is the number of
 * places without copper, which connect nothing. */
typedef struct {
    CpGeomMesh *layers;
    const int64_t *depth;
    uint32_t layer_count;
    const CpGeomLink *links;
    uint32_t link_count;
    CpGeomLinkState *state;
    uint32_t state_capacity;
    CpGeomStatus status;
    uint32_t joints;
    uint32_t joints_skipped;
} CpGeomNet;

/* Check the net and find the copper of each link. All layers must be finished
 * meshes in the same memory. A net does not permit two searches at the same
 * time. */
CpGeomStatus cp_geom_net_init(CpGeomNet *net);

/* A point on one layer of the net. area is the copper of the pad at this port,
 * or NULL. cp_geom_neck uses it. */
typedef struct {
    CpBoardPoint at;
    uint32_t layer;
    const CpGeomShape *area;
} CpGeomPort;

/* The two ends of a measurement. Each one has 1 to CP_GEOM_MAX_PORTS ports: a
 * pad with a plated hole has one on each layer. A port without copper is
 * skipped. An end without a port on copper gives CP_GEOM_OFF_COPPER. */
typedef struct {
    const CpGeomPort *from;
    uint32_t from_count;
    const CpGeomPort *to;
    uint32_t to_count;
} CpGeomEnds;

/* One corner of a path. */
typedef struct {
    CpBoardPoint at;
    uint32_t layer;
} CpGeomStop;

/* The shortest path in the copper. stops has the corners of the path, with the
 * two ports. A change of the layer is two stops at the same point. length
 * contains vertical, the depth between the layers. ports_skipped is the number
 * of ports without copper. With CP_GEOM_FULL all numbers are correct, but stops
 * is not written. */
typedef struct {
    CpGeomStop *stops;
    uint32_t stop_capacity;
    uint32_t stop_count;
    uint32_t link_count;
    uint32_t ports_skipped;
    int64_t length;
    int64_t vertical;
} CpGeomPath;

CpGeomStatus cp_geom_path(CpGeomNet *net, const CpGeomEnds *ends, CpGeomPath *path);

/* The narrowest neck of the widest way between the ports: no wider track fits.
 * from and to are the two edges of the copper at the neck.
 *
 * A neck does not count when the circle with the line from - to as its diameter
 * is completely in the area of a port: the pad then has this copper itself. The
 * connection of a track to its pad always counts.
 *
 * link is the link that limits the way, or -1. from and to are then its
 * position, and layer is the layer where the way enters it.
 *
 * open is true when no neck is between the ports. width is then the copper at
 * the narrower port: from the nearest edge through the port to the other side.
 *
 * Several ways next to each other do not add up: four spokes of 0.5 mm give
 * 0.5 mm. The thickness of the copper is not compared. */
typedef struct {
    int64_t width;
    CpBoardPoint from;
    CpBoardPoint to;
    uint32_t layer;
    int32_t link;
    bool open;
    uint32_t ports_skipped;
} CpGeomNeck;

CpGeomStatus cp_geom_neck(CpGeomNet *net, const CpGeomEnds *ends, CpGeomNeck *neck);

#endif
