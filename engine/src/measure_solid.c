#include "measure_heat.h"
#include <math.h>
#include "geom_mesh.h"
#include "geom_net.h"
#include "measure_current.h"

/* Areas of filled copper that heat can use.
 *
 * Heat goes through a plane in all directions, so a trace and a narrow connection do not help
 * much. This file makes a mesh of the filled copper with the pads and vias in it, but without
 * traces. The clearance hole and the thermal relief of one via or pin do not count as a neck,
 * so the mesh is filled there. A relief of the subject pin can join another opening, such as the
 * clearance of the next pin. So the gap around each pad of this pin is filled too, and nothing else
 * of the opening. Then two triangles belong to one area if the side between them is not shorter than
 * the width. The filled places without copper are subtracted again. */

enum {
    SIDES = 3,
    /* Widths that are nearer than their error are equal. */
    SAME = 2 * CP_GEOM_ROUND_ERROR_NM + 2 * CP_GEOM_GRID_ERROR_NM,
    /* The filled holes go this far into the copper, so that no gap stays open. */
    OVERLAP = 3 * CP_GEOM_ROUND_ERROR_NM,
    /* KiCad makes a round relief and the copper around it with straight sides, each up to 5 um away from the circle. The filled
     * gap of a pad must touch all of this copper, and not only a spoke. */
    ROUND_GAP = 20000
};

/* ---- The shapes ---------------------------------------------------------------------- */

/* Add all shapes of CpMeasure.others to the mesh, with more copper around them. */
static CpGeomStatus add_list(CpMeasure *m, CpGeomMesh *mesh, int64_t more)
{
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < m->others.shape_count; ++i) {
        CpGeomShape shape = m->others.shapes[i];
        shape.radius += (int32_t)more;
        status = cp_geom_mesh_add(mesh, &shape);
    }
    return status;
}

bool cp_measure_is_trace(const CpMeasure *m, CpBoardRef ref)
{
    return (bool)(ref.kind == CP_BOARD_KIND_TRACK
                  || (ref.kind == CP_BOARD_KIND_SHAPE
                      && m->index->shapes[ref.index].fill != CP_BOARD_FILL_SOLID));
}

static CpGeomStatus add_copper(CpMeasure *m, const CpMeasureAreas *areas, CpGeomMesh *mesh)
{
    const CpBoardNet *record = &m->index->nets[areas->net];
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        cp_geom_shapes_clear(&m->others);
        if (cp_measure_is_trace(m, ref)) {
            continue;
        }
        status = cp_measure_shapes(m, ref, areas->layer, &m->others)
            ? add_list(m, mesh, 0) : CP_GEOM_FULL;
    }
    return status;
}

/* ---- Closed holes ------------------------------------------------------------------------ */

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

/* Copy one outline of a hole to CpMeasure.others, and mark its sides. */
static bool read_rim(CpMeasure *m, const CpGeomMesh *mesh, CpGeomEdge start,
                     CpMeasureSolidHole *hole)
{
    CpGeomShapes *list = &m->others;
    CpGeomEdge edge = start;
    int64_t twice = 0;
    double around = 0.0;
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
        around += cp_geom_span(side);
        *mark_of(m, edge) |= 1U << edge.side;
        edge = next_rim(mesh, edge);
    }
    const CpGeomShape shape = {list->points, list->point_count, OVERLAP, true};
    list->shapes[0] = shape;
    list->shape_count = 1U;
    const int32_t beside = mesh->triangles[start.triangle].next[start.side];
    hole->island = twice < 0 && beside >= 0 ? mesh->triangles[beside].part : 0;
    hole->area = twice / 2;
    hole->error = (int64_t)ceil(around * (double)CP_GEOM_ROUND_ERROR_NM);
    return true;
}

static CpBoardPoint middle_of(const CpGeomMesh *mesh, int32_t triangle)
{
    const int32_t *corner = mesh->triangles[triangle].vertex;
    const CpBoardPoint one = mesh->vertices[corner[0]].at;
    const CpBoardPoint two = mesh->vertices[corner[1]].at;
    const CpBoardPoint three = mesh->vertices[corner[2]].at;
    const CpBoardPoint middle = {
        (int32_t)(((int64_t)one.x + two.x + three.x) / (int64_t)SIDES),
        (int32_t)(((int64_t)one.y + two.y + three.y) / (int64_t)SIDES)};
    return middle;
}

/* Fill one outline of a closed hole. */
static CpGeomStatus fill_rim(CpMeasure *m, const CpGeomMesh *from, CpGeomEdge start,
                             CpMeasureSolid *solid)
{
    CpMeasureSolidHole hole = {.at = middle_of(from, start.triangle),
                               .number = (uint32_t)-(from->triangles[start.triangle].part + 1)};
    if (m->solid_hole_count >= (uint32_t)CP_MEASURE_HOLES || !read_rim(m, from, start, &hole)) {
        return CP_GEOM_FULL;
    }
    m->solid_holes[m->solid_hole_count] = hole;
    m->solid_hole_count++;
    solid->hole_count++;
    return add_list(m, &solid->mesh, 0);
}

/* Read the pads of the subject pin that have a relief into CpMeasure.shapes. Return the largest gap, or a number below 0. */
static int64_t read_reliefs(CpMeasure *m, const CpMeasureAreas *areas)
{
    int64_t most = 0;
    cp_geom_shapes_clear(&m->shapes);
    for (uint32_t pad = 0U; cp_measure_own_next(m, areas->pin, &pad); ++pad) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
        const int64_t gap = cp_measure_relief_gap(m, ref, areas->layer);
        if (gap > 0 && !cp_measure_shapes(m, ref, areas->layer, &m->shapes)) {
            return -1;
        }
        most = gap > most ? gap : most;
    }
    return most;
}

/* Which holes are filled completely, in CpMeasurePassages.root: the closed ones, and those that are only between the
 * reliefs of the subject pin. There, a place can be farther than the gap from each pad. */
static bool choose_holes(CpMeasure *m, const CpMeasureAreas *areas, const CpGeomMesh *from, bool own)
{
    uint32_t *chosen = m->passages.root;
    const int64_t gap = own ? read_reliefs(m, areas) : 0;
    for (uint32_t i = 0U; i < from->hole_count; ++i) {
        chosen[i] = m->holes.closed[i] != 0U || gap > 0 ? 1U : 0U;
    }
    for (uint32_t i = 0U; gap > 0 && i < (uint32_t)SIDES * from->triangle_count; ++i) {
        const CpGeomEdge edge = {(int32_t)(i / (uint32_t)SIDES), (int32_t)(i % (uint32_t)SIDES)};
        const int32_t part = from->triangles[edge.triangle].part;
        if (part < 0 && chosen[-part - 1] != 0U && m->holes.closed[-part - 1] == 0U && is_rim(from, edge)
            && cp_measure_from_pad(&m->shapes, cp_geom_tri_side(from, edge).from) > 2 * gap) {
            chosen[-part - 1] = 0U;
        }
    }
    return (bool)(gap >= 0);
}

static CpGeomStatus fill_holes(CpMeasure *m, const CpGeomMesh *from, CpMeasureSolid *solid)
{
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; i < from->triangle_count; ++i) {
        m->passages.mark[i] = 0U;
    }
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < (uint32_t)SIDES * from->triangle_count;
         ++i) {
        const CpGeomEdge edge = {(int32_t)(i / (uint32_t)SIDES), (int32_t)(i % (uint32_t)SIDES)};
        const int32_t part = from->triangles[edge.triangle].part;
        if (part < 0 && m->passages.root[-part - 1] != 0U && is_rim(from, edge)
            && (*mark_of(m, edge) & (1U << edge.side)) == 0U) {
            status = fill_rim(m, from, edge, solid);
        }
    }
    return status;
}

/* ---- The mesh ---------------------------------------------------------------------------- */

/* The subject pin has a relief that is no closed hole, because it joins another opening. */
static bool has_overlap(CpMeasure *m, const CpMeasureAreas *areas)
{
    for (uint32_t pad = 0U; areas->pin != CP_BOARD_NONE && cp_measure_own_next(m, areas->pin, &pad); ++pad) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
        CpMeasureRelief relief;
        if (cp_measure_relief_gap(m, ref, areas->layer) == 0) {
            continue;
        }
        if (!cp_measure_relief(m, ref, areas->layer, &relief) || !relief.closed) {
            return true;
        }
    }
    return false;
}

/* Fill the gaps around the pads of the subject pin. */
static CpGeomStatus fill_gaps(CpMeasure *m, const CpMeasureAreas *areas, CpMeasureSolid *solid)
{
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t pad = 0U; status == CP_GEOM_OK && solid->pin != CP_BOARD_NONE
         && cp_measure_own_next(m, solid->pin, &pad); ++pad) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
        const int64_t gap = cp_measure_relief_gap(m, ref, areas->layer);
        if (gap == 0) {
            continue;
        }
        const CpBoardBox box = cp_measure_larger_box(m->index->pads[pad].box, gap + (int64_t)ROUND_GAP);
        cp_geom_shapes_clear(&m->others);
        status = cp_measure_shapes(m, ref, areas->layer, &m->others)
            ? add_list(m, &solid->mesh, gap + (int64_t)ROUND_GAP) : CP_GEOM_FULL;
        solid->gaps = solid->has_gaps ? cp_measure_both_boxes(solid->gaps, box) : box;
        solid->has_gaps = true;
    }
    return status;
}

static CpGeomStatus fill_mesh(CpMeasure *m, const CpMeasureAreas *areas, const CpGeomMesh *from,
                              CpMeasureSolid *solid)
{
    cp_measure_trial_keep(m);
    CpGeomStatus status = cp_geom_mesh_begin(&solid->mesh, &m->memory);
    if (status != CP_GEOM_OK) {
        return status;
    }
    status = add_copper(m, areas, &solid->mesh);
    if (status == CP_GEOM_OK) {
        status = choose_holes(m, areas, from, (bool)(solid->pin != CP_BOARD_NONE))
            ? fill_holes(m, from, solid) : CP_GEOM_FULL;
    }
    if (status == CP_GEOM_OK) {
        status = fill_gaps(m, areas, solid);
    }
    const CpGeomStatus last = cp_geom_mesh_finish(&solid->mesh);
    status = status == CP_GEOM_OK ? last : status;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < solid->hole_count; ++i) {
        CpMeasureSolidHole *hole = &m->solid_holes[solid->first_hole + i];
        hole->triangle = cp_geom_tri_best(&solid->mesh, hole->at);
    }
    return status;
}

/* cp_measure_is_closed reads the objects in these boxes. An answer with a mesh from before
 * depends on them too. */
static void read_holes(CpMeasure *m, const CpMeasureCover *cover, bool hatched)
{
    if (hatched) {
        cp_measure_say_hatched(m);
    }
    const CpBoardLayerSet all = {{UINT64_MAX, UINT64_MAX}};
    for (uint32_t i = 0U; i < cover->mesh->hole_count; ++i) {
        cp_measure_reads_area(m, all, m->holes.boxes[i]);
    }
}

bool cp_measure_solid_cover(CpMeasure *m, const CpMeasureAreas *areas, const CpMeasureSolid *solid, CpMeasureCover *cover)
{
    const CpMeasureCover start = {.net = areas->net, .layer = areas->layer, .pair = {CP_BOARD_NONE, CP_BOARD_NONE},
                                  .every = CP_BOARD_NONE};
    const CpGeomMesh *mesh = cp_measure_mesh(m, areas->net, areas->layer);
    *cover = start;
    return (bool)(mesh != NULL && cp_measure_cover_of(m, solid->divided ? &solid->bare : mesh, cover));
}

/* The trace is possibly in the relief of a pad of its net. */
static bool is_in_relief(const CpMeasure *m, CpBoardRef trace, CpBoardLayer layer)
{
    CpBoardFacts facts;
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    bool found = false;
    if (!cp_board_facts(m->index, trace, &facts) || !cp_board_layer_has(facts.layers, layer)) {
        return false;
    }
    const CpBoardSearch search = {cp_measure_layer_set(1U << layer),
                                  cp_measure_larger_box(facts.box, (int64_t)CP_MEASURE_RELIEF_MAX)};
    while (!found && cp_board_search_next(m->index, &search, &ref)) {
        found = (bool)(ref.kind == CP_BOARD_KIND_PAD && m->index->pads[ref.index].net == facts.net
                       && cp_measure_relief_gap(m, ref, layer) > 0);
    }
    return found;
}

/* A trace does not count as copper for the heat. But it divides the relief of a pad, and then the place of the trace is no
 * hole. So look for the holes in a mesh without traces. */
static bool find_divided(CpMeasure *m, const CpMeasureAreas *areas, CpMeasureSolid *solid)
{
    const CpBoardNet *record = &m->index->nets[areas->net];
    for (uint32_t i = 0U; !solid->divided && i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        solid->divided = (bool)(cp_measure_is_trace(m, ref) && is_in_relief(m, ref, areas->layer));
    }
    if (!solid->divided) {
        return true;
    }
    cp_measure_trial_keep(m);
    CpGeomStatus status = cp_geom_mesh_begin(&solid->bare, &m->memory);
    if (status == CP_GEOM_OK) {
        status = add_copper(m, areas, &solid->bare);
        const CpGeomStatus last = cp_geom_mesh_finish(&solid->bare);
        status = status == CP_GEOM_OK ? last : status;
    }
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
    }
    return (bool)(status == CP_GEOM_OK);
}

/* Look at each hole. Return false if there are too many triangles. */
static bool look_at_holes(CpMeasure *m, const CpMeasureAreas *areas, CpMeasureSolid *solid, CpMeasureCover *cover)
{
    if (!find_divided(m, areas, solid) || !cp_measure_solid_cover(m, areas, solid, cover)) {
        return false;
    }
    if (cover->mesh->triangle_count > (uint32_t)CP_MEASURE_PASS_NODES) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    for (uint32_t i = 0U; i < cover->mesh->hole_count; ++i) {
        (void)cp_measure_is_closed(m, cover, -(int32_t)i - 1);
        solid->hatched = (bool)(solid->hatched || cp_measure_hole_hatched(m, i));
    }
    return true;
}

/* A mesh from before, or NULL. */
static const CpMeasureSolid *old_solid(const CpMeasure *m, const CpMeasureCopper *copper, CpBoardLayer layer, uint32_t pin)
{
    for (uint32_t i = 0U; i < m->solid_count; ++i) {
        const CpMeasureSolid *old = &m->solids[i];
        if (old->name == copper->name && old->text == copper->text
            && old->round == m->history.round && old->layer == layer && old->pin == pin) {
            return old;
        }
    }
    return NULL;
}

/* A mesh from before, or a new one, or NULL. */
static const CpMeasureSolid *find_solid(CpMeasure *m, const CpMeasureAreas *areas, uint32_t pin)
{
    CpMeasureCover cover;
    if (cp_measure_mesh(m, areas->net, areas->layer) == NULL) {
        return NULL;
    }
    const CpMeasureCopper *copper = &m->coppers[m->copper_of[areas->net] - 1U];
    const CpMeasureSolid *old = old_solid(m, copper, areas->layer, pin);
    if (old != NULL) {
        if (!cp_measure_solid_cover(m, areas, old, &cover)) {
            return NULL;
        }
        read_holes(m, &cover, old->hatched);
        return old;
    }
    if (m->solid_count >= (uint32_t)CP_MEASURE_SOLIDS
        || m->solid_hole_count > (uint32_t)CP_MEASURE_HOLES / 2U) {
        m->solid_count = 0U;
        m->solid_hole_count = 0U;
    }
    CpMeasureSolid *solid = &m->solids[m->solid_count];
    const CpMeasureSolid start = {.name = copper->name, .text = copper->text,
                                  .round = m->history.round, .layer = areas->layer, .pin = pin,
                                  .first_hole = m->solid_hole_count};
    *solid = start;
    if (!look_at_holes(m, areas, solid, &cover)) {
        return NULL;
    }
    const CpGeomStatus status = fill_mesh(m, areas, cover.mesh, solid);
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
    areas->solid = find_solid(m, areas, has_overlap(m, areas) ? areas->pin : CP_BOARD_NONE);
    if (areas->solid == NULL) {
        return false;
    }
    const CpGeomMesh *mesh = &areas->solid->mesh;
    if (mesh->triangle_count > (uint32_t)CP_MEASURE_PASS_NODES) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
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
