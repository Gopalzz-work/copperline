#include "measure_heat.h"
#include <math.h>
#include "geom_mesh.h"
#include "geom_net.h"
#include "measure_current.h"

/* The solid copper: the definition of "Neck" in docs/measurements/heat.md.
 *
 * Heat goes through a plane in all directions, so a trace and a narrow connection do not help
 * much. The solid copper is one connected piece of the bare copper, together with the ring of each thermal relief of the
 * subject pin, and with the clearance hole of each single via or pin of another net. Two places are in one area if a circle with
 * the width of the thermal pad can go from one to the other in the solid copper. In the mesh, these are the triangles with a
 * side between them that is not shorter than the width. measure_solid_size.c counts the bare copper in such an area.
 *
 * The ring of another pad of the net can join an opening, and a clearance hole can be larger than the limit. It is not clear
 * then whether it is a neck. So there is a second mesh in which all these places are filled. */

enum {
    SIDES = 3,
    /* Widths that are nearer than their error are equal. */
    SAME = 2 * CP_GEOM_ROUND_ERROR_NM + 2 * CP_GEOM_GRID_ERROR_NM,
    /* The outline of a filled hole goes this far into the copper, so that no gap stays open. A shape with a radius does this too,
     * but it makes more than ten corners from each one. */
    OVERLAP = 100,
    /* KiCad makes a round relief and the copper around it with straight sides, each up to 5 um away from the circle. The filled
     * ring of a pad must touch all of this copper, and not only a spoke. */
    ROUND_GAP = 20000
};

/* ---- The holes of the filled zones ------------------------------------------------------- */

/* The side is between the hole and the copper. */
static bool is_rim(const CpGeomMesh *mesh, CpGeomEdge edge)
{
    const int32_t next = mesh->triangles[edge.triangle].next[edge.side];
    return (bool)(next < 0
                  || mesh->triangles[next].part != mesh->triangles[edge.triangle].part);
}

static uint32_t *mark_of(CpMeasure *m, CpGeomEdge edge)
{
    return &m->passages.mark[edge.triangle];
}

/* The next side along the rim. Go around the corner at the end of this side. */
static CpGeomEdge next_rim(const CpGeomMesh *mesh, CpGeomEdge edge)
{
    CpGeomEdge next = {edge.triangle, (edge.side + 1) % (int32_t)SIDES};
    for (uint32_t i = 0U; i < mesh->triangle_count && !is_rim(mesh, next); ++i) {
        const CpGeomEdge mate = cp_geom_tri_mate(mesh, next);
        next.triangle = mate.triangle;
        next.side = (mate.side + 1) % (int32_t)SIDES;
    }
    return next;
}

/* The corner of the hole between these two others, moved away from the hole. */
static CpBoardPoint moved_out(CpBoardPoint before, CpBoardPoint at, CpBoardPoint after)
{
    const double one[2] = {(double)at.x - (double)before.x, (double)at.y - (double)before.y};
    const double two[2] = {(double)after.x - (double)at.x, (double)after.y - (double)at.y};
    const double length[2] = {hypot(one[0], one[1]), hypot(two[0], two[1])};
    if (length[0] <= 0.0 || length[1] <= 0.0) {
        return at;
    }
    const double right[2] = {one[1] / length[0] + two[1] / length[1], -one[0] / length[0] - two[0] / length[1]};
    const double turn = 1.0 + (one[0] * two[0] + one[1] * two[1]) / (length[0] * length[1]);
    const double by = (double)OVERLAP / fmax(turn, 0.5); /* At a sharp corner, up to two times the distance. */
    const CpBoardPoint out = {(int32_t)lround(by * right[0]), (int32_t)lround(by * right[1])};
    return cp_measure_moved(at, out);
}

/* Make the outline of a hole a little larger. Corners that are very near each other become one. */
static void widen(CpGeomShapes *list)
{
    CpBoardPoint *points = list->points;
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < list->point_count; ++i) {
        const CpGeomSide step = {points[count > 0U ? count - 1U : 0U], points[i]};
        if (count == 0U || cp_geom_span(step) > 0.5 * (double)OVERLAP) {
            points[count] = points[i];
            count++;
        }
    }
    const CpBoardPoint first = points[0];
    CpBoardPoint before = points[count - 1U];
    for (uint32_t i = 0U; count >= (uint32_t)SIDES && i < count; ++i) {
        const CpBoardPoint at = points[i];
        points[i] = moved_out(before, at, i + 1U < count ? points[i + 1U] : first);
        before = at;
    }
    list->point_count = count;
    list->shapes[0].count = count;
    if (count < (uint32_t)SIDES) {
        /* The hole is smaller than the error, such as at the crossing of two edges in a hatched zone. A small disc or a line covers it. */
        list->shapes[0].radius = (int32_t)OVERLAP;
        list->shapes[0].filled = false;
    }
}

/* Copy one outline of a hole to CpMeasure.others, and mark its sides. outer is true for the outline around the hole, and false
 * for that of copper in it. */
static bool read_rim(CpMeasure *m, const CpGeomMesh *mesh, CpGeomEdge start, bool *outer)
{
    CpGeomShapes *list = &m->others;
    CpGeomEdge edge = start;
    int64_t twice = 0;
    cp_geom_shapes_clear(list);
    const CpBoardPoint origin = cp_geom_tri_side(mesh, start).from;
    while ((*mark_of(m, edge) & (1U << edge.side)) == 0U) {
        const CpGeomSide side = cp_geom_tri_side(mesh, edge);
        const CpBoardPoint one = cp_measure_apart(origin, side.from);
        const CpBoardPoint two = cp_measure_apart(origin, side.to);
        if (list->point_count >= list->point_capacity) {
            return false;
        }
        list->points[list->point_count] = side.from;
        list->point_count++;
        twice += (int64_t)one.x * two.y - (int64_t)one.y * two.x;
        *mark_of(m, edge) |= 1U << edge.side;
        edge = next_rim(mesh, edge);
    }
    const CpGeomShape shape = {list->points, list->point_count, 0, true};
    list->shapes[0] = shape;
    list->shape_count = 1U;
    *outer = (bool)(twice > 0);
    return true;
}

/* Fill the hole with this side, if the solid copper is around it. */
static CpGeomStatus fill_rim(CpMeasure *m, const CpGeomMesh *fills, CpGeomEdge start, CpMeasureSolid *solid)
{
    bool outer = false;
    int32_t part = 0;
    if (!read_rim(m, fills, start, &outer)) {
        return CP_GEOM_FULL;
    }
    /* A rounded corner can be beside the copper: then look at the next one. */
    for (uint32_t i = 0U; outer && part <= 0 && i < m->others.point_count; ++i) {
        part = cp_geom_part_at(&solid->bare->mesh, m->others.points[i], &part) == CP_GEOM_OK ? part : 0;
    }
    if (!outer || part != solid->part) {
        return CP_GEOM_OK;
    }
    widen(&m->others);
    return cp_geom_mesh_add(&solid->mesh, &m->others.shapes[0]);
}

/* ---- The rings of the pads --------------------------------------------------------------- */

/* The gap of a pad whose ring is filled, or 0. The pad must connect to the solid copper. */
static int64_t ring_gap(CpMeasure *m, const CpMeasureSolid *solid, uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    const CpBoardCopper *copper = cp_board_copper_at(m->index, ref, solid->bare->layer);
    if (copper == NULL
        || solid->bare->mesh.triangles[cp_geom_tri_best(&solid->bare->mesh, copper->center)].part != solid->part) {
        return 0;
    }
    return cp_measure_relief_gap(m, ref, solid->bare->layer);
}

/* Step through the pads whose rings are filled. Start with *item = 0, and add 1. */
static bool ring_next(CpMeasure *m, const CpMeasureSolid *solid, uint32_t *item, uint32_t *pad)
{
    const CpBoardNet *record = &m->index->nets[solid->bare->net];
    if (!solid->all) {
        *pad = *item;
        const bool found = (bool)(solid->pin != CP_BOARD_NONE && cp_measure_own_next(m, solid->pin, pad));
        *item = *pad;
        return found;
    }
    *pad = *item < record->pad_count ? m->index->net_items[record->first_item + *item].index : CP_BOARD_NONE;
    return (bool)(*item < record->pad_count);
}

/* Read all these pads into CpMeasure.shapes. Return the largest gap, or a number below 0. */
static int64_t read_rings(CpMeasure *m, const CpMeasureSolid *solid)
{
    int64_t most = 0;
    uint32_t pad = 0U;
    cp_geom_shapes_clear(&m->shapes);
    for (uint32_t i = 0U; ring_next(m, solid, &i, &pad); ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
        const int64_t gap = ring_gap(m, solid, pad);
        if (gap > 0 && !cp_measure_shapes(m, ref, solid->bare->layer, &m->shapes)) {
            return -1;
        }
        most = gap > most ? gap : most;
    }
    return most;
}

/* Which holes are filled completely, in CpMeasurePassages.root: the closed ones, and those that are only between the
 * filled rings. There, a place can be farther than the gap from each pad. */
static bool choose_holes(CpMeasure *m, const CpMeasureCover *fills, const CpMeasureSolid *solid)
{
    uint32_t *chosen = m->passages.root;
    const CpGeomMesh *mesh = fills->mesh;
    const int64_t gap = read_rings(m, solid);
    for (uint32_t i = 0U; i < mesh->hole_count; ++i) {
        chosen[i] = gap > 0 || fills->holes->closed[i] != 0U || (solid->all && fills->holes->large[i] != 0U) ? 1U : 0U;
    }
    for (uint32_t i = 0U; gap > 0 && i < (uint32_t)SIDES * mesh->triangle_count; ++i) {
        const CpGeomEdge edge = {(int32_t)(i / (uint32_t)SIDES), (int32_t)(i % (uint32_t)SIDES)};
        const int32_t hole = -(mesh->triangles[edge.triangle].part + 1);
        if (hole >= 0 && chosen[hole] != 0U && fills->holes->closed[hole] == 0U
            && !(solid->all && fills->holes->large[hole] != 0U) && is_rim(mesh, edge)
            && cp_measure_from_pad(&m->shapes, cp_geom_tri_side(mesh, edge).from) > 2 * gap) {
            chosen[hole] = 0U;
        }
    }
    return (bool)(gap >= 0);
}

static CpGeomStatus fill_holes(CpMeasure *m, const CpMeasureCover *fills, CpMeasureSolid *solid)
{
    const CpGeomMesh *mesh = fills->mesh;
    CpGeomStatus status = choose_holes(m, fills, solid) ? CP_GEOM_OK : CP_GEOM_FULL;
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        m->passages.mark[i] = 0U;
    }
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < (uint32_t)SIDES * mesh->triangle_count; ++i) {
        const CpGeomEdge edge = {(int32_t)(i / (uint32_t)SIDES), (int32_t)(i % (uint32_t)SIDES)};
        const int32_t part = mesh->triangles[edge.triangle].part;
        if (part < 0 && m->passages.root[-part - 1] != 0U && is_rim(mesh, edge)
            && (*mark_of(m, edge) & (1U << edge.side)) == 0U) {
            status = fill_rim(m, mesh, edge, solid);
        }
    }
    return status;
}

/* KiCad makes no copper that is narrower than the smallest width of the zone. So the corner between two reliefs is open for a
 * half of this width more. */
static int32_t more_than_gap(const CpMeasure *m, const CpMeasureBare *bare)
{
    int32_t most = (int32_t)ROUND_GAP;
    for (uint32_t i = 0U; i < m->index->counts.zones; ++i) {
        const CpBoardZone *zone = &m->index->zones[i];
        if (zone->net == bare->net && !zone->rule_area && cp_board_layer_has(zone->layers, bare->layer)) {
            most = zone->min_thickness / 2 > most ? zone->min_thickness / 2 : most;
        }
    }
    return most;
}

static CpGeomStatus fill_rings(CpMeasure *m, CpMeasureSolid *solid)
{
    const int32_t more = more_than_gap(m, solid->bare);
    CpGeomStatus status = CP_GEOM_OK;
    uint32_t pad = 0U;
    for (uint32_t i = 0U; status == CP_GEOM_OK && ring_next(m, solid, &i, &pad); ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
        const int64_t gap = ring_gap(m, solid, pad);
        cp_geom_shapes_clear(&m->others);
        if (gap == 0) {
            continue;
        }
        status = cp_measure_shapes(m, ref, solid->bare->layer, &m->others) ? CP_GEOM_OK : CP_GEOM_FULL;
        for (uint32_t k = 0U; status == CP_GEOM_OK && k < m->others.shape_count; ++k) {
            CpGeomShape shape = m->others.shapes[k];
            shape.radius += (int32_t)gap + more;
            status = cp_geom_mesh_add(&solid->mesh, &shape);
        }
    }
    return status;
}

/* ---- The mesh ---------------------------------------------------------------------------- */

static CpGeomStatus build_solid(CpMeasure *m, const CpMeasureCover *fills, CpMeasureSolid *solid)
{
    const CpMeasureLayerOf of = {solid->bare->net, solid->bare->layer};
    cp_measure_trial_keep(m);
    CpGeomStatus status = cp_geom_mesh_begin(&solid->mesh, &m->memory);
    if (status != CP_GEOM_OK) {
        return status;
    }
    status = cp_measure_bare_add(m, &of, solid->bare, solid->part, &solid->mesh);
    status = status == CP_GEOM_OK ? fill_holes(m, fills, solid) : status;
    status = status == CP_GEOM_OK ? fill_rings(m, solid) : status;
    const CpGeomStatus last = cp_geom_mesh_finish(&solid->mesh);
    status = status == CP_GEOM_OK ? last : status;
    return status == CP_GEOM_OK && solid->mesh.triangle_count > (uint32_t)CP_MEASURE_PASS_NODES ? CP_GEOM_FULL : status;
}

/* The pad belongs to the subject pin. */
static bool is_own(CpMeasure *m, uint32_t pin, uint32_t pad)
{
    uint32_t next = pad;
    return (bool)(pin != CP_BOARD_NONE && cp_measure_own_next(m, pin, &next) && next == pad);
}

/* A ring of the pin joins another opening, and unsure is true if that of another pad does. */
static bool has_open_ring(CpMeasure *m, const CpMeasureBare *bare, CpMeasureAreas *areas)
{
    bool open = bare->many;
    areas->unsure = (bool)(bare->large || bare->many);
    for (uint32_t i = 0U; i < bare->open_count; ++i) {
        const bool own = is_own(m, areas->pin, bare->open[i]);
        open = (bool)(open || own);
        areas->unsure = (bool)(areas->unsure || !own);
    }
    return open;
}

/* A mesh from before, or a new one, or NULL. */
static const CpMeasureSolid *find_solid(CpMeasure *m, CpMeasureAreas *areas)
{
    CpMeasureCover fills;
    const CpMeasureBare *bare = cp_measure_bare(m, areas->net, areas->layer, &fills);
    if (bare == NULL) {
        return NULL;
    }
    const uint32_t pin = has_open_ring(m, bare, areas) && !areas->all ? areas->pin : CP_BOARD_NONE;
    for (uint32_t i = 0U; i < m->solid_count; ++i) {
        const CpMeasureSolid *old = &m->solids[i];
        if (old->bare == bare && old->part == areas->part && old->pin == pin && old->all == areas->all) {
            return old;
        }
    }
    m->solid_count = m->solid_count >= (uint32_t)CP_MEASURE_SOLIDS ? 0U : m->solid_count;
    CpMeasureSolid *solid = &m->solids[m->solid_count];
    const CpMeasureSolid start = {.bare = bare, .part = areas->part, .pin = pin, .all = areas->all};
    *solid = start;
    const CpGeomStatus status = build_solid(m, &fills, solid);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return NULL;
    }
    m->solid_count++;
    return solid;
}

/* ---- Areas ----------------------------------------------------------------------------- */

static void join(CpMeasure *m, uint32_t one, uint32_t two)
{
    uint32_t *root = m->passages.root;
    root[cp_measure_set_of(root, two)] = cp_measure_set_of(root, one);
}

/* All corners of the triangle are in the shapes of CpMeasure.others. */
static bool is_in_pad(const CpMeasure *m, const CpGeomMesh *mesh, uint32_t triangle)
{
    for (uint32_t i = 0U; i < (uint32_t)SIDES; ++i) {
        const CpBoardPoint at = mesh->vertices[mesh->triangles[triangle].vertex[i]].at;
        if (cp_measure_from_pad(&m->others, at) > (int64_t)SAME) {
            return false;
        }
    }
    return (bool)(mesh->triangles[triangle].part > 0);
}

/* The copper of the pad is one area, also if other copper divides it into small triangles. */
static bool join_pad(CpMeasure *m, const CpMeasureAreas *areas)
{
    const CpGeomMesh *mesh = &areas->solid->mesh;
    const uint32_t first = cp_measure_area_at(m, areas,
        cp_board_copper_at(m->index, areas->pad, areas->layer)->center);
    cp_geom_shapes_clear(&m->others);
    if (!cp_measure_shapes(m, areas->pad, areas->layer, &m->others)) {
        return false;
    }
    for (uint32_t i = 0U; first != CP_BOARD_NONE && i < mesh->triangle_count; ++i) {
        if (is_in_pad(m, mesh, i)) {
            join(m, first, i);
        }
    }
    return true;
}

bool cp_measure_areas(CpMeasure *m, CpMeasureAreas *areas)
{
    areas->solid = find_solid(m, areas);
    if (areas->solid == NULL) {
        return false;
    }
    const CpGeomMesh *mesh = &areas->solid->mesh;
    cp_measure_sets_start(m->passages.root, mesh->triangle_count);
    for (uint32_t i = 0U; i < (uint32_t)SIDES * mesh->triangle_count; ++i) {
        const CpGeomEdge edge = {(int32_t)(i / (uint32_t)SIDES), (int32_t)(i % (uint32_t)SIDES)};
        const CpGeomTriangle *triangle = &mesh->triangles[edge.triangle];
        if (triangle->part > 0 && triangle->turn[edge.side] == 0
            && triangle->next[edge.side] > edge.triangle
            && cp_geom_span(cp_geom_tri_side(mesh, edge)) >= (double)(areas->width - SAME)) {
            join(m, (uint32_t)edge.triangle, (uint32_t)triangle->next[edge.side]);
        }
    }
    return (bool)(areas->pad.kind == CP_BOARD_KIND_NONE || join_pad(m, areas));
}

uint32_t cp_measure_area_at(CpMeasure *m, const CpMeasureAreas *areas, CpBoardPoint at)
{
    const CpGeomMesh *mesh = &areas->solid->mesh;
    const int32_t triangle = cp_geom_tri_best(mesh, at);
    if (mesh->triangles[triangle].part <= 0) {
        return CP_BOARD_NONE;
    }
    const CpGeomCircle circle = cp_geom_circle_at(mesh, triangle, at, (double)areas->width);
    if (circle.width < (double)(areas->width - SAME)) {
        return CP_BOARD_NONE;
    }
    return cp_measure_set_of(m->passages.root, (uint32_t)circle.triangle);
}
