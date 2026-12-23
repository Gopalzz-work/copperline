#include "measure_heat.h"
#include <math.h>
#include "geom_mesh.h"
#include "measure_current.h"

/* The size of an area of measure_solid.c, and the copper behind its necks. */

enum {
    SIDES = 3,
    /* The mark of a triangle. */
    INSIDE = 1, /* The triangle belongs to the area. */
    TIP = 2,    /* It is the end of the area at a corner. */
    CURVE = 1000000, /* A side of the lines for a curve is never as long as this. */
    PARTS = 100 /* A neck with less than 1/100 of the area behind it is not worth a note. */
};

/* The sum of the triangles of an area. mark in CpMeasurePassages has INSIDE or TIP for each
 * triangle of it, and stack has the tips that still need a look. */
typedef struct {
    const CpGeomMesh *mesh;
    double width;
    int64_t inside; /* Two times the area. */
    int64_t tips;
    double edge;    /* The error of the outline: its length times the error of its lines. */
    int32_t part;
    uint32_t waiting;
} Sum;

static int64_t two_areas(const CpGeomMesh *mesh, uint32_t index)
{
    const int32_t *corner = mesh->triangles[index].vertex;
    const CpBoardPoint start = mesh->vertices[corner[0]].at;
    const CpBoardPoint one = cp_measure_apart(start, mesh->vertices[corner[1]].at);
    const CpBoardPoint two = cp_measure_apart(start, mesh->vertices[corner[2]].at);
    return (int64_t)one.x * two.y - (int64_t)one.y * two.x;
}

/* The copper gets only narrower from this side on, as in a corner of a zone. This is no neck.
 * The triangle is small, so a long narrow strip does not count. */
static bool is_tip(const Sum *sum, int32_t triangle, double entry)
{
    for (int32_t i = 0; i < (int32_t)SIDES; ++i) {
        const CpGeomEdge edge = {triangle, i};
        const double span = cp_geom_span(cp_geom_tri_side(sum->mesh, edge));
        if (span > sum->width
            || (sum->mesh->triangles[triangle].turn[i] == 0 && span > entry)) {
            return false;
        }
    }
    return true;
}

/* Look at the triangle on the other side of an edge. */
static void look_behind(CpMeasure *m, Sum *sum, CpGeomEdge edge, CpMeasureAreaSize *size)
{
    const CpGeomTriangle *triangle = &sum->mesh->triangles[edge.triangle];
    const int32_t next = triangle->next[edge.side];
    const CpGeomSide side = cp_geom_tri_side(sum->mesh, edge);
    const double span = cp_geom_span(side);
    if (triangle->turn[edge.side] != 0) {
        sum->edge += span * (double)(span < (double)CURVE
                                     ? CP_GEOM_ROUND_ERROR_NM + CP_GEOM_GRID_ERROR_NM
                                     : CP_GEOM_GRID_ERROR_NM);
        return;
    }
    if (next < 0 || sum->mesh->triangles[next].part <= 0 || m->passages.mark[next] != 0U) {
        return;
    }
    if (is_tip(sum, next, span)) {
        m->passages.mark[next] = (uint32_t)TIP;
        m->passages.stack[sum->waiting] = (uint32_t)next;
        sum->waiting++;
        sum->tips += two_areas(sum->mesh, (uint32_t)next);
    } else if (span > size->neck) {
        size->neck = span;
        size->neck_at = cp_measure_middle(side.from, side.to);
    }
}

static void look_around(CpMeasure *m, Sum *sum, uint32_t triangle, CpMeasureAreaSize *size)
{
    for (int32_t i = 0; i < (int32_t)SIDES; ++i) {
        const CpGeomEdge edge = {(int32_t)triangle, i};
        look_behind(m, sum, edge, size);
    }
}

static void add_triangles(CpMeasure *m, Sum *sum, uint32_t area, CpMeasureAreaSize *size)
{
    uint32_t *mark = m->passages.mark;
    for (uint32_t i = 0U; i < sum->mesh->triangle_count; ++i) {
        const bool inside = (bool)(sum->mesh->triangles[i].part > 0
                                   && cp_measure_set_of(m->passages.root, i) == area);
        mark[i] = inside ? (uint32_t)INSIDE : 0U;
        sum->inside += inside ? two_areas(sum->mesh, i) : 0;
        sum->part = inside ? sum->mesh->triangles[i].part : sum->part;
    }
    for (uint32_t i = 0U; i < sum->mesh->triangle_count; ++i) {
        if (mark[i] == (uint32_t)INSIDE) {
            look_around(m, sum, i, size);
        }
    }
    while (sum->waiting > 0U) {
        sum->waiting--;
        look_around(m, sum, m->passages.stack[sum->waiting], size);
    }
}

static bool is_marked(const CpMeasure *m, const CpGeomMesh *mesh, CpBoardPoint at)
{
    return (bool)(m->passages.mark[cp_geom_tri_best(mesh, at)] != 0U);
}

static int32_t part_at(const CpGeomMesh *mesh, CpBoardPoint at)
{
    return mesh->triangles[cp_geom_tri_best(mesh, at)].part;
}

/* The filled holes are no copper. part is the piece of copper with the area. */
static void subtract_holes(CpMeasure *m, const CpMeasureAreas *areas, int32_t part,
                           CpMeasureAreaSize *size)
{
    const CpMeasureSolid *solid = areas->solid;
    for (uint32_t i = 0U; i < solid->hole_count; ++i) {
        const CpMeasureSolidHole *hole = &m->solid_holes[solid->first_hole + i];
        if (m->passages.mark[hole->triangle] != 0U) {
            size->area -= hole->area;
            size->error += hole->error;
        } else if (solid->mesh.triangles[hole->triangle].part == part) {
            size->behind -= hole->area;
        } else {
            /* The hole is in another piece. */
        }
    }
}

/* The area of the pads and vias on the layer: all of them, or those in the copper with a mark. */
static double pad_area(CpMeasure *m, const CpMeasureAreas *areas, bool all)
{
    const CpBoardNet *record = &m->index->nets[areas->net];
    double area = 0.0;
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        const CpBoardCopper *copper = cp_board_copper_at(m->index, ref, areas->layer);
        CpMeasurePad pad = {.area = 0.0};
        if (copper == NULL || (!all && !is_marked(m, &areas->solid->mesh, copper->center))) {
            continue;
        }
        const bool read = (bool)(copper->outline == CP_BOARD_OUTLINE_CUSTOM
                                 && ref.kind == CP_BOARD_KIND_PAD
                                 && cp_measure_read_pad(m, ref.index, areas->layer, &pad));
        area += read ? pad.area : (double)copper->size.x * (double)copper->size.y;
    }
    return area;
}

/* The copper with a mark is larger than all its pads and vias, so it has filled copper. */
static bool is_filled(CpMeasure *m, const CpMeasureAreas *areas, int64_t area)
{
    /* To find the triangle of each pad takes time, and most areas are large. */
    return (bool)((double)area > pad_area(m, areas, true)
                  || (double)area > pad_area(m, areas, false));
}

bool cp_measure_area_size(CpMeasure *m, const CpMeasureAreas *areas, uint32_t area,
                          CpMeasureAreaSize *size)
{
    const CpMeasureAreaSize empty = {.area = 0};
    const CpGeomMesh *mesh = &areas->solid->mesh;
    Sum sum = {.mesh = mesh, .width = (double)areas->width};
    int64_t piece = 0;
    *size = empty;
    add_triangles(m, &sum, area, size);
    if (cp_geom_part_area(mesh, sum.part, &piece) != CP_GEOM_OK) {
        return false;
    }
    size->area = (sum.inside + sum.tips) / 2;
    size->behind = piece - size->area;
    /* Each edge can move by the error of the grid, and a short one is possibly a part of a
     * curve. A tip can count or not. */
    size->error = (int64_t)ceil(sum.edge) + sum.tips / 2;
    subtract_holes(m, areas, sum.part, size);
    size->has_neck = (bool)(size->neck > 0.0 && size->behind > size->area / (int64_t)PARTS);
    size->filled = is_filled(m, areas, size->area - size->error);
    return (bool)!m->full;
}

bool cp_measure_area_joins(CpMeasure *m, const CpMeasureAreas *areas, CpBoardPoint at)
{
    const CpGeomMesh *mesh = cp_measure_mesh(m, areas->net, areas->layer);
    if (mesh == NULL) {
        return false;
    }
    const int32_t part = mesh->triangles[cp_geom_tri_best(mesh, at)].part;
    for (uint32_t i = 0U; i < areas->solid->hole_count; ++i) {
        if (m->solid_holes[areas->solid->first_hole + i].island == part) {
            return false;
        }
    }
    return (bool)(part > 0);
}

int64_t cp_measure_narrow_area(CpMeasure *m, const CpMeasureAreas *areas, CpBoardPoint at)
{
    const CpGeomMesh *mesh = &areas->solid->mesh;
    const int32_t part = part_at(mesh, at);
    const int64_t square = areas->width * areas->width;
    int64_t piece = 0;
    if (part <= 0) {
        return 0;
    }
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        m->passages.mark[i] = mesh->triangles[i].part == part ? (uint32_t)INSIDE : 0U;
    }
    if (cp_geom_part_area(mesh, part, &piece) != CP_GEOM_OK || !is_filled(m, areas, piece)) {
        return 0;
    }
    return piece < square ? piece : square;
}
