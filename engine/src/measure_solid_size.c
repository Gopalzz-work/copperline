#include "measure_heat.h"
#include <math.h>
#include "geom_math.h"
#include "geom_mesh.h"
#include "measure_current.h"

/* The size of an area of measure_solid.c, and the copper behind its necks. */

enum {
    SIDES = 3,
    CORNERS = 2 * SIDES + 2, /* Of a triangle after three cuts, with one to spare. */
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

/* ---- A hole at the end of an area ---------------------------------------------------- */

/* A triangle, or the part of it that is in another one, from a near point. */
typedef struct {
    double x[CORNERS];
    double y[CORNERS];
    int count;
} Shape;

static Shape triangle_shape(const CpGeomMesh *mesh, uint32_t index, CpBoardPoint origin)
{
    Shape shape = {.count = (int)SIDES};
    for (int i = 0; i < (int)SIDES; ++i) {
        const CpBoardPoint at = mesh->vertices[mesh->triangles[index].vertex[i]].at;
        shape.x[i] = (double)at.x - (double)origin.x;
        shape.y[i] = (double)at.y - (double)origin.y;
    }
    return shape;
}

/* The part of the shape on the left side of one side of the triangle. */
static Shape cut_shape(const Shape *shape, const Shape *triangle, int side)
{
    const int last = (side + 1) % (int)SIDES;
    const double right = triangle->x[last] - triangle->x[side];
    const double up = triangle->y[last] - triangle->y[side];
    Shape part = {.count = 0};
    for (int i = 0; i < shape->count; ++i) {
        const int k = (i + 1) % shape->count;
        const double one = right * (shape->y[i] - triangle->y[side]) - up * (shape->x[i] - triangle->x[side]);
        const double two = right * (shape->y[k] - triangle->y[side]) - up * (shape->x[k] - triangle->x[side]);
        if (one >= 0.0) {
            part.x[part.count] = shape->x[i];
            part.y[part.count] = shape->y[i];
            part.count++;
        }
        if ((one >= 0.0) != (two >= 0.0)) {
            const double along = one / (one - two);
            part.x[part.count] = shape->x[i] + along * (shape->x[k] - shape->x[i]);
            part.y[part.count] = shape->y[i] + along * (shape->y[k] - shape->y[i]);
            part.count++;
        }
    }
    return part;
}

/* The area that two triangles have in common. */
static double common_area(Shape one, const Shape *two)
{
    double twice = 0.0;
    for (int side = 0; side < (int)SIDES && one.count > 0; ++side) {
        one = cut_shape(&one, two, side);
    }
    for (int i = 0; i < one.count; ++i) {
        const int k = (i + 1) % one.count;
        twice += one.x[i] * one.y[k] - one.y[i] * one.x[k];
    }
    return 0.5 * twice;
}

static bool touches(const CpGeomMesh *mesh, uint32_t index, CpBoardBox box)
{
    const int32_t *corner = mesh->triangles[index].vertex;
    const CpGeomSide side = {mesh->vertices[corner[0]].at, mesh->vertices[corner[1]].at};
    const CpBoardPoint third = mesh->vertices[corner[2]].at;
    const CpBoardBox last = {third, third};
    return cp_measure_boxes_touch(cp_measure_both_boxes(cp_measure_line_box(side), last), box);
}

/* The triangles behind the ends of the area, in CpMeasurePassages.order. */
static uint32_t find_ends(CpMeasure *m, const CpGeomMesh *mesh)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        bool end = false;
        for (int32_t k = 0; !end && k < (int32_t)SIDES; ++k) {
            const int32_t next = mesh->triangles[i].next[k];
            end = (bool)(mesh->triangles[i].part > 0 && m->passages.mark[i] == 0U && next >= 0
                         && m->passages.mark[next] != 0U);
        }
        if (end) {
            m->passages.order[count] = i;
            count++;
        }
    }
    return count;
}

/* An end of the area is possibly in the hole. */
static bool is_cut(const CpMeasure *m, const CpGeomMesh *mesh, uint32_t ends, CpBoardBox box)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < ends; ++i) {
        found = touches(mesh, m->passages.order[i], box);
    }
    return found;
}

/* The triangles of the area that touch a box, in CpMeasurePassages.low. */
typedef struct {
    const CpGeomMesh *mesh;
    CpBoardPoint origin;
    uint32_t count;
} Near;

static Near find_near(CpMeasure *m, const CpGeomMesh *mesh, CpBoardBox box)
{
    Near near = {mesh, box.min, 0U};
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        if (m->passages.mark[i] != 0U && touches(mesh, i, box)) {
            m->passages.low[near.count] = i;
            near.count++;
        }
    }
    return near;
}

/* The part of a triangle of another mesh that is in these triangles. */
static double part_inside(const CpMeasure *m, const Near *near, const CpGeomMesh *other, uint32_t index)
{
    const Shape shape = triangle_shape(other, index, near->origin);
    double area = 0.0;
    for (uint32_t i = 0U; i < near->count; ++i) {
        const Shape own = triangle_shape(near->mesh, m->passages.low[i], near->origin);
        area += common_area(shape, &own);
    }
    return area;
}

/* The area of the hole in the triangles with a mark. */
static double hole_inside(CpMeasure *m, const CpMeasureCover *cover, const CpGeomMesh *mesh, uint32_t hole)
{
    const Near near = find_near(m, mesh, m->holes.boxes[hole]);
    double area = 0.0;
    for (int32_t index = m->holes.first[hole]; index >= 0; index = m->holes.next[index]) {
        area += part_inside(m, &near, cover->mesh, (uint32_t)index);
    }
    return area;
}

/* The pad always counts, also a corner of it that is behind a neck: two gaps of a relief can come so near to each other. */
static bool add_pad(CpMeasure *m, const CpMeasureAreas *areas, CpMeasureAreaSize *size)
{
    CpGeomMesh pad;
    cp_geom_shapes_clear(&m->others);
    if (!cp_measure_shapes(m, areas->pad, areas->layer, &m->others)) {
        return false;
    }
    const CpGeomStatus status = cp_measure_pad_mesh(m, &pad);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    double outside = (double)pad.area;
    const Near near = find_near(m, &areas->solid->mesh, pad.box);
    for (uint32_t i = 0U; i < pad.triangle_count; ++i) {
        outside -= pad.triangles[i].part > 0 ? part_inside(m, &near, &pad, i) : 0.0;
    }
    const int64_t more = cp_geom_round(fmax(outside, 0.0));
    size->area += more;
    size->behind -= more;
    return true;
}

/* The area of one piece of copper of the plane in the triangles with a mark. */
static double piece_inside(CpMeasure *m, const Near *near, const CpMeasureCover *cover, int32_t part)
{
    double area = 0.0;
    for (uint32_t i = 0U; i < cover->mesh->triangle_count; ++i) {
        area += cover->mesh->triangles[i].part == part ? part_inside(m, near, cover->mesh, i) : 0.0;
    }
    return area;
}

/* The same for the copper in a hole. It does not connect to the copper around the hole. */
static double islands_inside(CpMeasure *m, const CpMeasureCover *cover, const CpMeasureSolid *solid, uint32_t number)
{
    const Near near = find_near(m, &solid->mesh, m->holes.boxes[number]);
    double area = 0.0;
    for (uint32_t i = 0U; i < solid->hole_count; ++i) {
        const CpMeasureSolidHole *hole = &m->solid_holes[solid->first_hole + i];
        area += hole->number == number && hole->island > 0 ? piece_inside(m, &near, cover, hole->island) : 0.0;
    }
    return area;
}

/* The place is in a closed hole, or in copper in such a hole. subtract_holes has this place already. */
static bool is_in_hole(const CpMeasure *m, const CpMeasureSolid *solid, int32_t part)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < solid->hole_count; ++i) {
        const CpMeasureSolidHole *hole = &m->solid_holes[solid->first_hole + i];
        found = part > 0 ? (bool)(hole->island == part) : (bool)(part < 0 && hole->number == (uint32_t)-(part + 1));
    }
    return found;
}

/* The piece of copper that has a pad of the subject pin with a relief, or 0. */
static int32_t own_part(CpMeasure *m, const CpMeasureAreas *areas, const CpGeomMesh *mesh)
{
    int32_t part = 0;
    for (uint32_t pad = 0U; part <= 0 && cp_measure_own_next(m, areas->solid->pin, &pad); ++pad) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
        const CpBoardCopper *copper = cp_board_copper_at(m->index, ref, areas->layer);
        part = copper != NULL && cp_measure_relief_gap(m, ref, areas->layer) > 0 ? part_at(mesh, copper->center) : 0;
    }
    return part;
}

/* The filled gaps of the reliefs of the subject pin have places without copper, and copper that does not connect. */
static void subtract_gaps(CpMeasure *m, const CpMeasureAreas *areas, CpMeasureAreaSize *size)
{
    const CpMeasureSolid *solid = areas->solid;
    const CpBoardBox box = solid->gaps;
    CpMeasureCover cover;
    if (!solid->has_gaps || !cp_measure_cover(m, areas->net, areas->layer, NULL, &cover)) {
        return;
    }
    const int32_t own = own_part(m, areas, cover.mesh);
    const Near near = find_near(m, &solid->mesh, box);
    double area = 0.0;
    for (uint32_t i = 0U; i < cover.mesh->triangle_count; ++i) {
        const int32_t part = cover.mesh->triangles[i].part;
        area += part != own && touches(cover.mesh, i, box) && !is_in_hole(m, solid, part)
            ? part_inside(m, &near, cover.mesh, i) : 0.0;
    }
    const double around = 2.0 * ((double)box.max.x - (double)box.min.x + (double)box.max.y - (double)box.min.y);
    size->area -= cp_geom_round(area);
    size->error += (int64_t)ceil(around * (double)CP_GEOM_ROUND_ERROR_NM);
}

/* The filled holes are no copper, and copper in them does not connect. part is the piece of copper with the area. If the
 * area ends in a hole, only the part of the hole in the area counts. */
static void subtract_holes(CpMeasure *m, const CpMeasureAreas *areas, int32_t part,
                           CpMeasureAreaSize *size)
{
    const CpMeasureSolid *solid = areas->solid;
    CpMeasureCover cover = {.mesh = NULL};
    const uint32_t ends = find_ends(m, &solid->mesh);
    const bool known = (bool)(ends > 0U && cp_measure_cover(m, areas->net, areas->layer, NULL, &cover));
    for (uint32_t i = 0U; i < solid->hole_count; ++i) {
        const CpMeasureSolidHole *hole = &m->solid_holes[solid->first_hole + i];
        if (hole->area <= 0) {
            continue; /* The outline of copper in a hole. */
        }
        if (known && is_cut(m, &solid->mesh, ends, m->holes.boxes[hole->number])) {
            const int64_t inside = cp_geom_round(hole_inside(m, &cover, &solid->mesh, hole->number)
                                                 + islands_inside(m, &cover, solid, hole->number));
            size->area -= inside;
            size->error += hole->error;
            size->behind -= solid->mesh.triangles[hole->triangle].part == part ? hole->area - inside : 0;
        } else if (m->passages.mark[hole->triangle] != 0U) {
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
    subtract_gaps(m, areas, size);
    if (areas->pad.kind != CP_BOARD_KIND_NONE && !add_pad(m, areas, size)) {
        return false;
    }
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
