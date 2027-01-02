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
    PLACE = 5, /* The area can end up to 1/5 of the square of the width before or behind a neck. */
    PARTS = 100 /* A neck with less than 1/100 of the area behind it is not worth a note. */
};

/* The sum of the triangles of an area. mark in CpMeasurePassages has INSIDE or TIP for each
 * triangle of it, and stack has the tips that still need a look. */
typedef struct {
    const CpGeomMesh *mesh;
    double width;
    int64_t tips; /* Two times their area. */
    uint32_t waiting;
    uint32_t necks;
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

/* The error of the outline of the copper at this triangle: its length times the error of its lines. */
static double edge_error(const CpGeomMesh *mesh, uint32_t index)
{
    double error = 0.0;
    for (int32_t i = 0; i < (int32_t)SIDES; ++i) {
        const CpGeomEdge edge = {(int32_t)index, i};
        const double span = cp_geom_span(cp_geom_tri_side(mesh, edge));
        if (mesh->triangles[index].turn[i] != 0) {
            error += span * (double)(span < (double)CURVE ? CP_GEOM_ROUND_ERROR_NM + CP_GEOM_GRID_ERROR_NM
                                                          : CP_GEOM_GRID_ERROR_NM);
        }
    }
    return error;
}

/* Look at the triangle on the other side of an edge. */
static void look_behind(CpMeasure *m, Sum *sum, CpGeomEdge edge, CpMeasureAreaSize *size)
{
    const CpGeomTriangle *triangle = &sum->mesh->triangles[edge.triangle];
    const int32_t next = triangle->next[edge.side];
    const CpGeomSide side = cp_geom_tri_side(sum->mesh, edge);
    const double span = cp_geom_span(side);
    if (triangle->turn[edge.side] != 0 || next < 0 || sum->mesh->triangles[next].part <= 0 || m->passages.mark[next] != 0U) {
        return;
    }
    if (is_tip(sum, next, span)) {
        m->passages.mark[next] = (uint32_t)TIP;
        m->passages.stack[sum->waiting] = (uint32_t)next;
        sum->waiting++;
        sum->tips += two_areas(sum->mesh, (uint32_t)next);
    } else {
        sum->necks++;
        if (span > size->neck) {
            size->neck = span;
            size->neck_at = cp_measure_middle(side.from, side.to);
        }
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

/* ---- The bare copper in an area -------------------------------------------------------- */

/* The triangle touches one of the ends of the area, so it is possibly only partly in the area. */
static bool is_at_end(const CpMeasure *m, const CpGeomMesh *mesh, uint32_t ends, CpBoardBox box)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < ends; ++i) {
        found = touches(mesh, m->passages.order[i], box);
    }
    return found;
}

static CpBoardBox triangle_box(const CpGeomMesh *mesh, uint32_t index)
{
    const int32_t *corner = mesh->triangles[index].vertex;
    const CpGeomSide side = {mesh->vertices[corner[0]].at, mesh->vertices[corner[1]].at};
    const CpBoardPoint third = mesh->vertices[corner[2]].at;
    const CpBoardBox last = {third, third};
    return cp_measure_both_boxes(cp_measure_line_box(side), last);
}

/* A triangle of the solid mesh that is near this triangle of the bare copper: that of a triangle beside it. */
static int32_t near_of(const CpMeasure *m, const CpGeomMesh *bare, uint32_t index)
{
    int32_t near = CP_GEOM_NONE;
    for (int32_t i = 0; near < 0 && i < (int32_t)SIDES; ++i) {
        const int32_t next = bare->triangles[index].next[i];
        near = next >= 0 && next < (int32_t)index && m->passages.stack[next] != 0U ? (int32_t)m->passages.stack[next] - 1
                                                                                  : near;
    }
    return near;
}

static CpBoardPoint middle_of(const CpGeomMesh *mesh, uint32_t index)
{
    const int32_t *corner = mesh->triangles[index].vertex;
    const CpBoardPoint one = mesh->vertices[corner[0]].at;
    const CpBoardPoint two = mesh->vertices[corner[1]].at;
    const CpBoardPoint three = mesh->vertices[corner[2]].at;
    const CpBoardPoint middle = {(int32_t)(((int64_t)one.x + two.x + three.x) / (int64_t)SIDES),
                                 (int32_t)(((int64_t)one.y + two.y + three.y) / (int64_t)SIDES)};
    return middle;
}

/* The count of the bare copper in an area. ends is the number of triangles in CpMeasurePassages.order. */
typedef struct {
    const CpMeasureSolid *solid;
    uint32_t ends;
} Count;

/* The part of this triangle of the bare copper that is in the area, as two times its area. */
static double inside_of(CpMeasure *m, const Count *count, uint32_t index)
{
    const CpMeasureSolid *solid = count->solid;
    const CpGeomMesh *bare = &solid->bare->mesh;
    const CpBoardBox box = triangle_box(bare, index);
    const int32_t place = cp_geom_tri_best_from(&solid->mesh, near_of(m, bare, index), middle_of(bare, index));
    m->passages.stack[index] = (uint32_t)place + 1U;
    if (is_at_end(m, &solid->mesh, count->ends, box)) {
        const Near near = find_near(m, &solid->mesh, box);
        return 2.0 * part_inside(m, &near, bare, index);
    }
    return m->passages.mark[place] != 0U ? (double)two_areas(bare, index) : 0.0;
}

/* The bare copper is what counts. Its outline has the error of its lines. */
static void count_bare(CpMeasure *m, const CpMeasureAreas *areas, CpMeasureAreaSize *size)
{
    const CpMeasureSolid *solid = areas->solid;
    const CpGeomMesh *bare = &solid->bare->mesh;
    const Count count = {solid, find_ends(m, &solid->mesh)};
    double inside = 0.0;
    double all = 0.0;
    double edge = 0.0;
    for (uint32_t i = 0U; i < bare->triangle_count; ++i) {
        m->passages.stack[i] = 0U;
        if (bare->triangles[i].part != solid->part) {
            continue;
        }
        const double twice = (double)two_areas(bare, i);
        const double part = count.ends > 0U ? inside_of(m, &count, i) : twice;
        all += twice;
        inside += part;
        edge += part > 0.0 ? edge_error(bare, i) : 0.0;
    }
    size->area = cp_geom_round(0.5 * inside);
    size->behind = cp_geom_round(0.5 * (all - inside));
    size->error += (int64_t)ceil(edge);
}

/* The middle of this pad or via is in a larger pad of the net, such as that of a thermal via. */
static bool is_in_larger(CpMeasure *m, const CpMeasureAreas *areas, CpBoardRef ref, const CpBoardCopper *copper)
{
    const CpBoardSearch search = {cp_measure_layer_set(1U << areas->layer), {copper->center, copper->center}};
    CpBoardRef other = {CP_BOARD_KIND_NONE, 0U};
    bool found = false;
    while (!found && cp_board_search_next(m->index, &search, &other)) {
        const CpBoardCopper *large = other.kind == CP_BOARD_KIND_PAD ? cp_board_copper_at(m->index, other, areas->layer) : NULL;
        cp_geom_shapes_clear(&m->others);
        if (large == NULL || (other.kind == ref.kind && other.index == ref.index) || m->index->pads[other.index].net != areas->net
            || (double)large->size.x * (double)large->size.y <= (double)copper->size.x * (double)copper->size.y
            || !cp_measure_shapes(m, other, areas->layer, &m->others)) {
            continue;
        }
        found = (bool)(cp_measure_from_pad(&m->others, copper->center) == 0);
    }
    return found;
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
        if (copper == NULL
            || (!all && (!is_marked(m, &areas->solid->mesh, copper->center) || is_in_larger(m, areas, ref, copper)))) {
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

/* A neck is a line, but the copper gets narrower along a way. So the place where the area ends has an error. */
static int64_t neck_error(const Sum *sum, int64_t behind)
{
    const double error = (double)sum->necks * sum->width * sum->width / (double)PLACE;
    return error < (double)behind ? cp_geom_round(error) : behind;
}

bool cp_measure_area_size(CpMeasure *m, const CpMeasureAreas *areas, uint32_t area,
                          CpMeasureAreaSize *size)
{
    const CpMeasureAreaSize empty = {.area = 0};
    Sum sum = {.mesh = &areas->solid->mesh, .width = (double)areas->width};
    *size = empty;
    add_triangles(m, &sum, area, size);
    size->error = sum.tips / 2; /* A tip can count or not. */
    count_bare(m, areas, size);
    if (areas->pad.kind != CP_BOARD_KIND_NONE && !add_pad(m, areas, size)) {
        return false;
    }
    size->has_neck = (bool)(size->neck > 0.0 && size->behind > size->area / (int64_t)PARTS);
    size->filled = is_filled(m, areas, size->area - size->error);
    size->error += neck_error(&sum, size->behind);
    return (bool)!m->full;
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
