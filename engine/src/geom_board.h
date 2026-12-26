#ifndef COPPERLINE_GEOM_BOARD_H
#define COPPERLINE_GEOM_BOARD_H

#include "board_index.h"
#include "geom.h"

/* The real copper of a board for the measurements in geom.h.
 *
 * One mesh has all copper of one net on one layer. Mesh number i is copper layer
 * number i of the board, so that a link and a port can name a layer directly:
 *
 *     cp_geom_memory_reset(&memory)
 *     cp_geom_board_mesh(index, net, layer, &list, &memory, &meshes[layer])
 *     cp_geom_board_links(index, net, links, capacity, &link_count)
 *     cp_geom_net_init(&net)
 *     cp_geom_board_ports for cp_geom_path
 *     cp_geom_board_exits for cp_geom_neck
 *
 * The holes in pads and vias are not cut out: their copper goes around the hole
 * and is counted as if the hole was filled.
 *
 * The board can have copper without an outline in the index, for example a text.
 * cp_board_unmeasured gives the number of such objects on a layer. When it is not
 * 0, a measurement of the copper on this layer is not complete. The same is true
 * when hatched or unfilled of a mesh or of a list is not 0. */

/* Shapes with their points, in arrays of the caller. */
typedef struct {
    CpGeomShape *shapes;
    uint32_t shape_capacity;
    uint32_t shape_count;
    CpBoardPoint *points;
    uint32_t point_capacity;
    uint32_t point_count;
    /* Shapes with a hatch. The list has only their lines, not the hatch. */
    uint32_t hatched;
    /* Zones on the layer that have no filled copper on any layer. KiCad must fill
     * them before a measurement of their copper can pass. KiCad fills all layers of a
     * zone together, so one without copper on only this layer is complete: other
     * copper takes its place, or it had only islands there. */
    uint32_t unfilled;
} CpGeomShapes;

/* Remove all shapes from the list. */
void cp_geom_shapes_clear(CpGeomShapes *list);

/* Add the copper of one pad, track, via, zone or shape on one copper layer to
 * the list. An object without copper on this layer adds nothing. The copper of
 * a pad or via that KiCad keeps only with a connection is added only when a
 * track, a via or another pad of its net touches it. The points of a zone stay
 * in the index, so the list is valid only until the next change of the index. */
CpGeomStatus cp_geom_board_shapes(const CpBoardIndex *index, CpBoardRef ref,
                                  CpBoardLayer layer, CpGeomShapes *list);

/* Add the middle line of a graphic shape on any layer, without its width and its
 * fill. An outline goes back to its start. KiCad measures the distance to the edge of
 * the board from this line. */
CpGeomStatus cp_geom_board_line(const CpBoardIndex *index, uint32_t shape,
                                CpGeomShapes *list);

/* Build the mesh with all copper of a net on one copper layer. The function clears
 * the list and uses it as work space for one object at a time. hatched and unfilled of
 * the mesh have the same meaning as in the list. When one of them is not 0, copper is
 * missing in the mesh, and no measurement with it is a pass. */
CpGeomStatus cp_geom_board_mesh(const CpBoardIndex *index, uint32_t net,
                                CpBoardLayer layer, CpGeomShapes *list,
                                CpGeomMemory *memory, CpGeomMesh *mesh);

/* The link of a via or of a pad with a plated hole. Return false for each other object,
 * and for a hole without a plating on all layers. */
bool cp_geom_board_link(const CpBoardIndex *index, CpBoardRef ref, CpGeomLink *link);

/* The links of a net, in the order of its items: each via and each pad with a plated hole.
 * layers has no layer of a back drill. width is the circumference of the hole. With CP_GEOM_CUT
 * count is correct, but the array has only the first capacity links. */
CpGeomStatus cp_geom_board_links(const CpBoardIndex *index, uint32_t net,
                                 CpGeomLink *links, uint32_t capacity, uint32_t *count);

/* The ports of a pad or via: the middle of its copper on each copper layer. The
 * list is work space. */
CpGeomStatus cp_geom_board_ports(const CpBoardIndex *index, CpBoardRef ref,
                                 CpGeomShapes *list, CpGeomPort *ports,
                                 uint32_t capacity, uint32_t *count);

/* The ports of a pad or via for cp_geom_neck: the same ports, and positions
 * 2,000 nm outside the edge where other copper continues. So the copper of the pad
 * itself does not limit a way that leaves it. It limits only a way through its
 * hole. meshes has the mesh of the net for each copper layer.
 *
 * All shapes of a pad together are one pad. The contacts are on a line around it, 150 nm
 * outside its edge. Each part of this line with other copper is one contact. Thus a gap
 * between straight edges of up to CP_GEOM_GRID_ERROR_NM is no gap, one of more than 250 nm
 * is always a gap, and one between them can be either. Each curved edge can make both limits
 * wrong by CP_GEOM_ROUND_ERROR_NM. With one curved edge, a gap of more than 1,250 nm is always
 * a gap, and at the inner side of an arc a smaller one can give a wide contact. Two circles
 * that overlap by less than 2,000 nm can be without a contact.
 *
 * A part of the outline of a filled shape that has no area, such as a line that goes out and
 * back, also gets contacts. No copper joins them to the pad, so cp_geom_path finds no way from
 * the ports of the pad.
 *
 * The width of a port is the largest distance from an end of its contact to another point of
 * it, or 0 for a contact all around an edge of the pad. More than INT32_MAX nm gives
 * INT32_MAX. An end of the contact has the errors of the two edges in geom.h, and 150 nm
 * more, divided by the sine of the angle between these edges. So the error is large where
 * the other copper goes away from the pad at a small angle. A contact that goes around
 * corners can also be up to 400 nm wider.
 *
 * A position beside a curve is 1,000 to 3,000 nm outside the edge. In an inside corner of
 * the pad, it can be in the pad. A contact has no position when its copper ends less than
 * this distance from the pad.
 *
 * The distance between two positions of a contact is not larger than the area of the pad
 * divided by half of the length of its edge, or 1/64 of this length. For a long pad, the
 * first value is its width. Around one edge of the pad, 128 contacts are possible. More
 * give CP_GEOM_FULL.
 *
 * During the call, the memory of the meshes needs room for a mesh of the pad. The pad with
 * a radius of 2,000 nm more must be in the limits of geom.h. The meshes stay valid. A mesh
 * with a problem gives its status. */
CpGeomStatus cp_geom_board_exits(const CpBoardIndex *index, CpBoardRef ref,
                                 const CpGeomMesh *meshes, CpGeomShapes *list,
                                 CpGeomPort *ports, uint32_t capacity, uint32_t *count);

/* The same for one layer, whose mesh is mesh. The other meshes are not necessary. The caller sets
 * ports and capacity. */
typedef struct {
    CpGeomPort *ports;
    uint32_t capacity;
    uint32_t count;
} CpGeomPositions;
CpGeomStatus cp_geom_board_layer_exits(const CpBoardIndex *index, CpBoardRef ref,
                                       CpBoardLayer layer, const CpGeomMesh *mesh,
                                       CpGeomShapes *list, CpGeomPositions *exits);

/* The same for shapes that are not on the board, for example a new via. middle is the first
 * position: a point in the shapes, on their layer. */
CpGeomStatus cp_geom_shape_exits(const CpGeomShapes *shapes, CpGeomPort middle,
                                 const CpGeomMesh *mesh, CpGeomPositions *exits);

/* One contact of a pad or via with other copper on one layer: see cp_geom_board_exits.
 * at is the middle of it. length is along the edge of the pad. width is 0 for a contact
 * all around. */
typedef struct {
    CpBoardPoint at;
    int32_t width;
    int64_t length;
} CpGeomContact;

/* The contacts of a pad or via. mesh has the copper of the net on this layer. */
typedef struct {
    CpGeomContact *list;
    uint32_t capacity;
    uint32_t count;
} CpGeomContacts;
CpGeomStatus cp_geom_board_contacts(const CpBoardIndex *index, CpBoardRef ref,
                                    CpBoardLayer layer, const CpGeomMesh *mesh,
                                    CpGeomShapes *list, CpGeomContacts *contacts);

/* Positions with copper on a line around a pad or via, on one layer. The line has this
 * distance from the edge, for example a little more than the gap of a thermal relief.
 * The copper is not always connected to the pad. */
typedef struct {
    CpGeomPort *ports;
    uint32_t capacity;
    uint32_t count;
    int32_t distance;
} CpGeomRing;
CpGeomStatus cp_geom_board_ring(const CpBoardIndex *index, CpBoardRef ref, CpBoardLayer layer,
                                const CpGeomMesh *mesh, CpGeomShapes *list, CpGeomRing *ring);

/* Positions just inside the edge of a pad or via on one layer, for a path that starts
 * at the edge and not in the middle. The caller sets ports and capacity. About half of
 * the capacity is used. A path from the best position is longer than one from the edge
 * by up to error. */
typedef struct {
    CpGeomPort *ports;
    uint32_t capacity;
    uint32_t count;
    int64_t error;
} CpGeomRim;

CpGeomStatus cp_geom_board_rim(const CpBoardIndex *index, CpBoardRef ref, CpBoardLayer layer,
                               CpGeomShapes *list, CpGeomRim *rim);

#endif
