#ifndef COPPERLINE_GEOM_H
#define COPPERLINE_GEOM_H

#include <stdbool.h>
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
 * The holes that are drilled in pads and vias are not cut out: near them the
 * real copper is less.
 *
 * All coordinates and lengths are whole nanometres. Every decision about left,
 * right, inside and outside uses exact integers. A length, a width and the points
 * of a curve use floating point: where another machine rounds in another way, they
 * can differ inside the errors below. There is no allocation: the caller supplies
 * CpGeomMemory.
 *
 * Each measurement returns a status. The outputs have a meaning only with
 * CP_GEOM_OK, and with another status where the function says so.
 * CP_GEOM_OFF_COPPER and CP_GEOM_NOT_CONNECTED are also results: the function
 * looked at all copper of the mesh or net. A mesh without copper also gives
 * them, so make sure that the net has copper. After any other status the
 * measurement did not run, so it is never a pass. A function returns the status
 * of a mesh that has a problem.
 *
 * The results have these errors. When the difference to a limit is not larger
 * than the error, the measurement does not decide. E is CP_GEOM_ROUND_ERROR_NM.
 * Use int64_t for a calculation, divide last, and round up:
 *   - A corner of a mesh is a whole nanometre, and outlines get more corners
 *     where they cross. An edge can differ by CP_GEOM_GRID_ERROR_NM and a neck
 *     by two times this. The corner where two edges cross at the angle a can move
 *     by CP_GEOM_GRID_ERROR_NM / sin a. A track of 250,000 nm at 45 degrees can
 *     have a neck of 249,999 nm. The order of the shapes can change a result by
 *     this error.
 *   - Lines take the place of a curve, with an error of E to the center of the
 *     curve. In a mesh, round pads, vias, ends of tracks and the outer side of an
 *     arc lose copper. The inner side of an arc gets copper. So each curved edge
 *     can make a distance larger or smaller by E, a neck between two curved
 *     edges differs by up to 2 * E, and an area differs by up to E times the
 *     length of its curved edges. cp_geom_distance, cp_geom_depth and
 *     cp_geom_box use the exact radius: there, only an arc in the points of a
 *     shape has the error.
 *   - Where a curved edge crosses another edge, curved or straight, a small error
 *     of the edge moves the corner far. r is the smaller radius of the curved
 *     edges. When the other edge is around a round opening with the radius q, such
 *     as the inner side of an arc or a hole in a zone, and r is smaller than q,
 *     use r * q / (q - r) in place of r.
 *       - The neck between the two points where the same two edges cross differs
 *         by up to 8 * E * r / width, and width is the result.
 *       - Another neck at such a corner, for example to a hole or to the other
 *         side of a track, does not show the error in its result. It differs by
 *         up to 2 * sqrt(E * r) for each such corner.
 *       - The length of a path around the corner differs by up to two times the
 *         error of the neck there.
 *   - When 8 * E * r / width is not smaller than the width, the connection itself
 *     is not sure: the mesh can lose an overlap that is smaller than 2 * E, and
 *     at the inner side of an arc it can close a gap that is smaller than E. Use
 *     cp_geom_distance for such shapes, also after CP_GEOM_NOT_CONNECTED or
 *     CP_GEOM_OFF_COPPER.
 *   - cp_geom_neck has more errors at a port and at a link: see CpGeomNeck.
 *   - A line that crosses an edge at the angle a finds it with the error of the
 *     edge divided by the sine of a. This applies to the ends of an opening.
 *   - A length along arcs is smaller. For each full turn, cp_geom_length is
 *     smaller by up to 2,100 nm and cp_geom_path by up to 6,300 nm. The errors
 *     of all arcs add up. cp_geom_arc_length is exact. */

enum {
    /* All copper must be in +/- 1 m, with the radius of its shape. KiCad
     * permits 2.1 m. The differences then fit in 31 bits and the products of
     * two differences in 63 bits. */
    CP_GEOM_MAX_NM = 1000000000,
    CP_GEOM_MAX_RADIUS_NM = 50000000,
    CP_GEOM_MAX_LAYERS = 32,
    CP_GEOM_MAX_PORTS = 512,
    /* The points of a line for a curve are on the curve. The line is at most
     * this far from it, on the side of the center. */
    CP_GEOM_ROUND_ERROR_NM = 1000,
    /* The most sides for a full circle: sufficient for CP_GEOM_MAX_RADIUS_NM. */
    CP_GEOM_ROUND_MAX = 512,
    /* The tolerance for the position of an edge in a mesh. Each point where
     * outlines cross is rounded, and very thin gaps between shapes that almost
     * touch are filled. */
    CP_GEOM_GRID_ERROR_NM = 50,
    /* Sufficient points for each arc in the range. */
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
    /* A work array of the caller is too small. There is no result. Make the
     * arrays larger and start again. */
    CP_GEOM_FULL = 4,
    /* An outline crosses itself and goes around a part of its area in the wrong
     * direction, so inside and outside are not clear. cp_geom_mesh_add finds it.
     * An outline can go around an area more than once. */
    CP_GEOM_CROSSED = 5,
    /* The point, or each port of one end, is not on copper. */
    CP_GEOM_OFF_COPPER = 6,
    /* The mesh has no copper, or there is no copper between the ports. */
    CP_GEOM_NOT_CONNECTED = 7,
    /* The construction or the search used its number of steps. The number
     * depends only on the size of the input and of the arrays, not on time. */
    CP_GEOM_LIMIT = 8,
    /* All numbers are correct, but the array for the list of the results is too
     * small. A function that can return it says so. */
    CP_GEOM_CUT = 9
} CpGeomStatus;

/* ---- Shapes ------------------------------------------------------------ */

/* All points that are not farther than radius from the line through points.
 * A filled shape also has the area inside the closed line. Points can be equal,
 * and the area can be 0. A line without a radius adds no copper to a mesh.
 *   round pad or via: 1 point     oval pad or track: 2 points
 *   rectangle: 4 points, filled   round corners: the inner 4 points, filled
 *   zone fill: its polygon, filled, radius 0
 *   arc: the points from cp_geom_arc
 *   round copper above CP_GEOM_MAX_RADIUS_NM: the points of two arcs, filled */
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

/* The value is rounded to the nearest nanometre. The outline of a filled shape
 * must not cross itself: only a mesh finds this. This applies to cp_geom_depth
 * also. */
CpGeomStatus cp_geom_distance(const CpGeomShape *first, const CpGeomShape *second,
                              CpGeomGap *gap);
/* No part of the two shapes is nearer than this distance from cp_geom_distance, also not by less than a nanometre. This is
 * so if each line of about this length goes along an axis from a corner to a side or to a corner: its length is then
 * a whole number. False for 0. */
bool cp_geom_exact(const CpGeomShape *first, const CpGeomShape *second, int64_t distance);

/* How deep a point is in a shape: the distance to the edge, negative outside.
 * A via with radius r is completely in a pad when the depth is at least r. At the
 * inner side of a corner the value is a lower limit. Use a mesh and
 * cp_geom_edge_distance for a zone or for a pad of several shapes. */
CpGeomStatus cp_geom_depth(const CpGeomShape *shape, CpBoardPoint point,
                           int64_t *depth);

/* The box around a shape, with its radius. */
CpGeomStatus cp_geom_box(const CpGeomShape *shape, CpBoardBox *box);

/* An arc in three points: start, a point on the arc, and end. A full circle has
 * its end at its start, and mid is opposite. Three points on one line give the
 * line through them in this order. */
typedef struct {
    CpBoardPoint start;
    CpBoardPoint mid;
    CpBoardPoint end;
} CpGeomArc;

/* The points of an arc, with its start and its end. The complete arc must be in
 * the range. A capacity of CP_GEOM_ARC_POINTS is always sufficient. An array that
 * is too small gives CP_GEOM_FULL. */
CpGeomStatus cp_geom_arc(const CpGeomArc *arc, CpBoardPoint *points,
                         uint32_t capacity, uint32_t *count);

/* The exact length of an arc, rounded to the nearest nanometre. Three points on
 * one line give the length of the line through them. */
CpGeomStatus cp_geom_arc_length(const CpGeomArc *arc, int64_t *length);

/* The length of a line of points, for example of a track without arcs. */
CpGeomStatus cp_geom_length(const CpBoardPoint *points, uint32_t count,
                            int64_t *length);

/* ---- Copper of one layer ----------------------------------------------- */

/* One corner of the mesh. triangle is one triangle with this corner. before and
 * after are the corners next to it on the edge of the copper, or -1 for none.
 * Areas of copper that only touch at a corner have a corner each, at the same
 * place. cost and back belong to the search. */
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
 * from corner i to corner i + 1, or negative when there is none. turn[i] is not
 * 0 when this side is an edge of the copper. part is the number of the copper
 * piece, from 1. It is 0 for the area around the copper, and negative for a hole
 * in the copper: each hole has a number. The other fields belong to the
 * construction and the search. */
typedef struct {
    int32_t vertex[3];
    int32_t next[3];
    int16_t turn[3];
    int16_t queued;
    int32_t part;
    int32_t port;
    int32_t circle;
    int32_t back;
    double cost;
} CpGeomTriangle;

/* A line that is not in the triangles yet. vertex and next belong to a side that
 * waits for a triangle. */
typedef struct {
    CpBoardPoint from;
    CpBoardPoint to;
    int32_t turn;
    int32_t vertex;
    int32_t next;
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

/* A circle in the copper, with its diameter. triangle has its center. next is the
 * next circle in the list of this triangle. */
typedef struct {
    double width;
    CpBoardPoint center;
    int32_t triangle;
    int32_t next;
} CpGeomCircle;

/* The points of a circle with radius 1. */
typedef struct {
    double x;
    double y;
} CpGeomVector;
typedef struct {
    CpGeomVector points[CP_GEOM_ROUND_MAX];
    uint32_t count;
} CpGeomRound;

/* The arrays of the caller. Start with a zeroed structure and set the arrays
 * and their capacities. The functions set the other fields. All meshes of a net
 * use one memory: a finished mesh keeps its part, and the next one starts after
 * it. A mesh that is built again gets a new part, and its old part is free only
 * after a reset. All searches in one memory share the steps, so only one can run
 * at a time.
 *
 * An array that is too small gives CP_GEOM_FULL and never a wrong number. The
 * arrays need room for all finished meshes and for the largest mesh during its
 * construction:
 *   vertices   8 for each mesh, all points of the shapes, 16 to 512 more for
 *              each point of a shape with a radius, and each point where
 *              outlines cross or areas touch. A finished mesh has only the
 *              corners of its edge, and up to about two more for each of them.
 *   triangles  2 for each vertex
 *   lines      2 for each vertex of the largest mesh
 *   steps      for the search: 4 for each triangle of the net
 *
 * circles is for the ports of the two ends in cp_geom_neck, and round for the last shape with a
 * radius. The structure has 33 KB, so do not put it on the stack. */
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
    CpGeomCircle circles[2][CP_GEOM_MAX_PORTS];
    CpGeomRound round;
    uint32_t stamp;
    bool building;
} CpGeomMemory;

/* Use the arrays from their start again. All meshes and nets in the memory are
 * then not valid. Call it one time before the first mesh. */
void cp_geom_memory_reset(CpGeomMemory *memory);

/* The copper of one net, or of any other set of shapes, on one layer. area is
 * in square nanometres. The box is empty for a mesh without copper. stamp
 * belongs to the last net with this mesh. Do not copy a mesh: the copy uses the
 * same triangles, and a net does not find that another net changed them. hatched
 * and unfilled are the objects of a board that are not completely in the mesh: see
 * cp_geom_board_mesh. They are 0 in a mesh from other shapes.
 *
 * larger is normally 0. When you set it after cp_geom_mesh_begin, the edge of each shape is
 * this distance farther out, up to CP_GEOM_MAX_RADIUS_NM. A curve has as many lines as
 * without it, so each edge is parallel to the same edge in a mesh of the shapes
 * themselves. */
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
    int32_t recent; /* The last vertex of cp_geom_tri_point. */
    int32_t hint;   /* This vertex can be the next one of cp_geom_tri_point. */
    int32_t near;   /* This vertex is near to the next one. */
    bool unsettled; /* cp_geom_tri_settle can have work. */
    uint32_t stamp;
    bool building;
    int32_t larger;
    uint32_t hatched;
    uint32_t unfilled;
} CpGeomMesh;

/* Start a mesh. A memory builds one mesh at a time: until its finish, begin of
 * another mesh returns CP_GEOM_NOT_READY. Always call finish after a begin with
 * CP_GEOM_OK, also after a problem. */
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

/* The connected copper of a mesh without the copper in a box. groups has space for each vertex of the mesh.
 * cp_geom_cut_group gives the group of a point: two points of one piece with different groups are only connected through
 * the box. It gives CP_GEOM_NONE, -1, for a point in the box or without copper. cp_geom_cut_largest gives the group with
 * more than a half of the copper of a piece, or CP_GEOM_NONE if this is not certain. */
void cp_geom_cut(const CpGeomMesh *mesh, CpBoardBox box, int32_t *groups);
int32_t cp_geom_cut_group(const CpGeomMesh *mesh, CpBoardBox box, int32_t *groups, CpBoardPoint at);
int32_t cp_geom_cut_largest(const CpGeomMesh *mesh, CpBoardBox box, int32_t *groups, int32_t part);

/* The shortest line from a shape to the copper. from is on the shape and to is on
 * the copper. distance is 0 when they touch. Return CP_GEOM_NOT_CONNECTED for a
 * mesh without copper: nothing was examined. */
CpGeomStatus cp_geom_mesh_distance(const CpGeomMesh *mesh, const CpGeomShape *shape,
                                   CpGeomGap *gap);

/* ANY is each edge of the copper. OUTER is only an edge next to the area around
 * all copper: not the edge of a hole, such as the clearance around a via, and
 * not the edge of copper in a hole. */
typedef enum {
    CP_GEOM_EDGE_ANY = 0,
    CP_GEOM_EDGE_OUTER = 1
} CpGeomEdgeKind;

/* The shortest line from a shape on the copper to an edge of the copper, for
 * example from a track to the edge of the plane beneath it. from is on the shape
 * and to is on the edge. distance is 0 when an edge goes through the shape.
 * Return CP_GEOM_OFF_COPPER when no part of the shape is on copper, for example
 * above a hole, or because the mesh has no copper. A part of the shape can be
 * above a hole: use cp_geom_cover to find it. */
CpGeomStatus cp_geom_edge_distance(const CpGeomMesh *mesh, const CpGeomShape *shape,
                                   CpGeomEdgeKind kind, CpGeomGap *gap);

/* The same for a shape above a plane in which some holes do not count, such as the
 * clearance around one via. closed has one entry for each hole: that for the part -(i + 1)
 * is closed[i], and it is not 0 if the hole counts as copper. NULL closes no hole.
 * distance is 0 when a part of the shape is not above the plane. beside is the part on the
 * other side of the edge, 0 or a hole, or the part at a shape without copper beneath it.
 * Return CP_GEOM_NOT_CONNECTED for a mesh without copper. */
CpGeomStatus cp_geom_plane_edge(const CpGeomMesh *mesh, const CpGeomShape *shape,
                                const uint8_t *closed, CpGeomGap *gap, int32_t *beside);

/* A part of a line without copper beneath it. part is 0 or a hole. */
typedef struct {
    CpBoardPoint from;
    CpBoardPoint to;
    int64_t length;
    int32_t part;
} CpGeomOpening;

/* The openings along a line, for example of a plane beneath a track. Only the
 * line itself is examined, not the width of the track. A line on the edge of the
 * copper is on the copper. length is the length of the line. A line without a
 * length gives CP_GEOM_BAD_INPUT, because nothing was examined. A mesh without
 * copper is one opening. The caller sets openings and capacity. count and
 * open_length are for all openings. With CP_GEOM_CUT they are correct, and the
 * array has the first capacity openings. */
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

/* The search uses one entry for each link and layer. The circle covers the link. */
typedef struct {
    double cost;
    int32_t back;
    int32_t triangle;
    int32_t next;
    CpGeomCircle circle;
} CpGeomLinkState;

/* depth is the position of each layer in the board, in nanometres. A path
 * through a link gets the difference as length. The caller sets all fields up
 * to state_capacity. cp_geom_net_init sets the others: joints is the number of
 * places where a link touches a layer, and joints_skipped is the number of
 * places without copper, which connect nothing. measured is true after the first
 * cp_geom_neck, which measures the copper at each link for all later ones.
 *
 * cp_geom_net_init puts the links into the meshes. So a mesh serves only the
 * last net that was initialised with it. A search returns CP_GEOM_NOT_READY
 * when another net used one of the meshes later, or when a mesh was built
 * again: call cp_geom_net_init again. Do not change the links, the depth or the
 * state after it. */
typedef struct {
    CpGeomMesh *layers;
    const int64_t *depth;
    uint32_t layer_count;
    const CpGeomLink *links;
    uint32_t link_count;
    CpGeomLinkState *state;
    uint32_t state_capacity;
    CpGeomStatus status;
    uint32_t stamp;
    uint32_t joints;
    uint32_t joints_skipped;
    bool measured;
} CpGeomNet;

/* Check the net and find the copper of each link. All layers must be finished
 * meshes in the same memory. */
CpGeomStatus cp_geom_net_init(CpGeomNet *net);

/* The copper of one layer of a net without its links, as a net with one layer. It uses the
 * meshes of the net and is valid as long as the net. The net stays valid. */
CpGeomStatus cp_geom_net_layer(const CpGeomNet *net, uint32_t layer, CpGeomNet *single);

/* A point on one layer of the net. layer is the position in CpGeomNet.layers,
 * not the layer of the board. This applies to each layer in the results also.
 * width is a limit for a neck that starts or ends here, for example the width of the
 * contact between a pad and a track. 0 is no limit. A path does not use it. */
typedef struct {
    CpBoardPoint at;
    uint32_t layer;
    int32_t width;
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

/* The shortest path in the copper. The caller sets stops and stop_capacity.
 * stops has the corners of the path, with the two ports. A change of the layer
 * is two stops at the same point. length contains vertical, the depth between
 * the layers. ports_skipped is the number of ports without copper, also with
 * CP_GEOM_OFF_COPPER and CP_GEOM_NOT_CONNECTED. With CP_GEOM_CUT all numbers are
 * correct, but stops is not written. */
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

/* The narrowest place of the widest way between the ports.
 *
 * width is the diameter of the largest circle that can move in the copper from
 * one end to the other. At the port where it starts, at the port where it ends,
 * and at each link that it uses, the circle covers the position. It can use a link
 * only when the width of the link is not smaller than its diameter. So width is
 * the width of a straight track, and it is the length of a neck: the shortest line
 * from edge to edge in the narrowest place that the way cannot avoid.
 *
 * from and to are the two points of the edges at the narrowest place. They are the
 * same point when the circle touches only one edge there. link is the link on the
 * way when its own width is the result. from and to are then its position, and
 * layer is the layer where the way enters it. In all other results link is -1.
 * When the width of a port is the result, from and to are the position of the port.
 *
 * The copper of a pad also counts. To measure only the copper outside a pad, use
 * positions directly outside its edge as the ports of one end, with the width of the
 * contact: cp_geom_board_exits gives them. The function starts at the best one, and
 * skips those without copper.
 *
 * The result has the errors in the list at the start of this file, and these:
 *   - The circle can miss a position by CP_GEOM_ROUND_ERROR_NM.
 *   - The function can miss a neck that is narrower than the copper beside it by
 *     less than the error of the neck. width is then larger by less than this
 *     error.
 *   - When a position is beside a neck, a larger circle on the other side of the
 *     neck can cover it. The function does not always find the best circle. width
 *     is then smaller, but not smaller than 0.86 times the width for a circle that
 *     starts and ends with its center at the positions.
 *
 * Several ways next to each other do not add up: four spokes of 0.5 mm give
 * 0.5 mm. The thickness of the copper is not compared. ports_skipped is the same
 * as for a path. */
typedef struct {
    int64_t width;
    CpBoardPoint from;
    CpBoardPoint to;
    uint32_t layer;
    int32_t link;
    uint32_t ports_skipped;
} CpGeomNeck;

CpGeomStatus cp_geom_neck(CpGeomNet *net, const CpGeomEnds *ends, CpGeomNeck *neck);

#endif
