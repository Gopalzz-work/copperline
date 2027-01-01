#include "measure_heat.h"
#include "geom_mesh.h"

/* The copper of a net on one layer that can take heat away: filled zones, pads and vias, but no traces. measure_solid.c makes
 * the solid copper from it. */

enum {
    SIDES = 3,
    /* An edge that is nearer to a pad than its gap by less than this is the edge of its own relief. */
    NEARER = 10000
};

bool cp_measure_is_trace(const CpMeasure *m, CpBoardRef ref)
{
    return (bool)(ref.kind == CP_BOARD_KIND_TRACK
                  || (ref.kind == CP_BOARD_KIND_SHAPE
                      && m->index->shapes[ref.index].fill != CP_BOARD_FILL_SOLID));
}

static bool has_trace(const CpMeasure *m, const CpMeasureLayerOf *of)
{
    const CpBoardNet *record = &m->index->nets[of->net];
    bool found = false;
    for (uint32_t i = 0U; !found && i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        CpBoardFacts facts;
        found = (bool)(cp_measure_is_trace(m, ref) && cp_board_facts(m->index, ref, &facts)
                       && cp_board_layer_has(facts.layers, of->layer));
    }
    return found;
}

/* The shape belongs to this piece of the bare copper. */
static bool is_of_part(const CpMeasureBare *bare, int32_t part, const CpGeomShape *shape)
{
    int32_t own = 0;
    return (bool)(bare == NULL || (cp_geom_part_at(&bare->mesh, shape->points[0], &own) == CP_GEOM_OK && own == part));
}

CpGeomStatus cp_measure_bare_add(CpMeasure *m, const CpMeasureLayerOf *of, const CpMeasureBare *bare, int32_t part,
                                 CpGeomMesh *mesh)
{
    const CpBoardNet *record = &m->index->nets[of->net];
    CpGeomStatus status = CP_GEOM_OK;
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        cp_geom_shapes_clear(&m->others);
        if (cp_measure_is_trace(m, ref)) {
            continue;
        }
        status = cp_measure_shapes(m, ref, of->layer, &m->others) ? CP_GEOM_OK : CP_GEOM_FULL;
        for (uint32_t k = 0U; status == CP_GEOM_OK && k < m->others.shape_count; ++k) {
            status = is_of_part(bare, part, &m->others.shapes[k]) ? cp_geom_mesh_add(mesh, &m->others.shapes[k])
                                                                  : CP_GEOM_OK;
        }
    }
    return status;
}

static bool build_bare(CpMeasure *m, const CpMeasureLayerOf *of, CpGeomMesh *mesh)
{
    cp_measure_trial_keep(m);
    CpGeomStatus status = cp_geom_mesh_begin(mesh, &m->memory);
    if (status == CP_GEOM_OK) {
        status = cp_measure_bare_add(m, of, NULL, 0, mesh);
        const CpGeomStatus last = cp_geom_mesh_finish(mesh);
        status = status == CP_GEOM_OK ? last : status;
    }
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
    }
    return (bool)(status == CP_GEOM_OK);
}

/* ---- The openings ------------------------------------------------------------------------------ */

/* The edges of all openings of the filled zones that are no closed holes, in CpMeasurePassages.order. */
static uint32_t find_edges(CpMeasure *m, const CpMeasureCover *fills)
{
    const CpGeomMesh *mesh = fills->mesh;
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < (uint32_t)SIDES * mesh->triangle_count; ++i) {
        const CpGeomTriangle *triangle = &mesh->triangles[i / (uint32_t)SIDES];
        const int32_t next = triangle->next[i % (uint32_t)SIDES];
        const int32_t beside = next < 0 ? 0 : mesh->triangles[next].part;
        if (triangle->part > 0 && beside <= 0 && (beside == 0 || fills->holes->closed[-beside - 1] == 0U)
            && count < (uint32_t)CP_MEASURE_PASS_NODES) {
            m->passages.order[count] = i;
            count++;
        }
    }
    return count;
}

static CpGeomSide edge_at(const CpGeomMesh *mesh, uint32_t edge)
{
    const CpGeomEdge place = {(int32_t)(edge / (uint32_t)SIDES), (int32_t)(edge % (uint32_t)SIDES)};
    return cp_geom_tri_side(mesh, place);
}

/* One of these edges is nearer to the pad than the gap of its relief. The shapes of the pad are in CpMeasure.others. */
static bool is_open(const CpMeasure *m, const CpGeomMesh *mesh, uint32_t edges, CpMeasureReliefRing ring)
{
    bool open = false;
    for (uint32_t i = 0U; !open && i < edges; ++i) {
        const CpGeomSide side = edge_at(mesh, m->passages.order[i]);
        const CpBoardPoint ends[2] = {side.from, side.to};
        const CpGeomShape line = {ends, 2U, 0, false};
        if (!cp_measure_boxes_touch(cp_measure_line_box(side), ring.box)) {
            continue;
        }
        for (uint32_t k = 0U; !open && k < m->others.shape_count; ++k) {
            CpGeomGap gap = {0, {0, 0}, {0, 0}};
            open = (bool)(cp_geom_distance(&line, &m->others.shapes[k], &gap) == CP_GEOM_OK
                          && gap.distance < ring.gap - (int64_t)NEARER);
        }
    }
    return open;
}

/* The pads with a thermal relief that joins another opening. */
static bool find_open_pads(CpMeasure *m, const CpMeasureCover *fills, CpMeasureBare *bare)
{
    const CpBoardNet *record = &m->index->nets[bare->net];
    const uint32_t edges = find_edges(m, fills);
    for (uint32_t i = 0U; edges > 0U && i < record->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[record->first_item + i].index;
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
        const int64_t gap = cp_measure_relief_gap(m, ref, bare->layer);
        const CpMeasureReliefRing ring = {cp_measure_larger_box(m->index->pads[pad].box, gap), gap};
        cp_geom_shapes_clear(&m->others);
        if (gap == 0) {
            continue;
        }
        if (!cp_measure_shapes(m, ref, bare->layer, &m->others)) {
            return false;
        }
        if (!is_open(m, fills->mesh, edges, ring)) {
            continue;
        }
        bare->many = (bool)(bare->open_count >= (uint32_t)CP_MEASURE_OPEN_PADS);
        if (bare->many) {
            break;
        }
        bare->open[bare->open_count] = pad;
        bare->open_count++;
    }
    return true;
}

/* ---- The store ---------------------------------------------------------------------------------- */

/* An answer with a mesh from before depends on the objects at the holes too. */
static bool look_at_holes(CpMeasure *m, CpMeasureBare *bare, CpMeasureCover *fills)
{
    if (!cp_measure_fill_cover(m, bare->net, bare->layer, NULL, fills)) {
        return false;
    }
    if (fills->mesh->triangle_count > (uint32_t)CP_MEASURE_PASS_NODES
        || bare->mesh.triangle_count > (uint32_t)CP_MEASURE_PASS_NODES) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    for (uint32_t i = 0U; i < fills->mesh->hole_count; ++i) {
        (void)cp_measure_is_closed(m, fills, -(int32_t)i - 1);
        bare->hatched = (bool)(bare->hatched || cp_measure_hole_hatched(fills, i));
        bare->large = (bool)(bare->large || fills->holes->large[i] != 0U);
    }
    return true;
}

const CpMeasureBare *cp_measure_bare(CpMeasure *m, uint32_t net, CpBoardLayer layer, CpMeasureCover *fills)
{
    const CpGeomMesh *mesh = cp_measure_mesh(m, net, layer);
    if (mesh == NULL) {
        return NULL;
    }
    const CpMeasureCopper *copper = &m->coppers[m->copper_of[net] - 1U];
    for (uint32_t i = 0U; i < m->bare_count; ++i) {
        CpMeasureBare *old = &m->bares[i];
        if (old->name == copper->name && old->text == copper->text && old->round == m->history.round
            && old->layer == layer) {
            return look_at_holes(m, old, fills) ? old : NULL;
        }
    }
    if (m->bare_count >= (uint32_t)CP_MEASURE_BARES) {
        m->bare_count = 0U;
        m->solid_count = 0U; /* A solid has the place of its bare copper. */
    }
    CpMeasureBare *bare = &m->bares[m->bare_count];
    const CpMeasureBare start = {.name = copper->name, .text = copper->text, .round = m->history.round, .net = net,
                                 .layer = layer, .mesh = *mesh};
    const CpMeasureLayerOf of = {net, layer};
    *bare = start;
    if ((has_trace(m, &of) && !build_bare(m, &of, &bare->mesh)) || !look_at_holes(m, bare, fills)
        || !find_open_pads(m, fills, bare)) {
        return NULL;
    }
    m->bare_count++;
    return bare;
}

int32_t cp_measure_bare_part(CpMeasure *m, uint32_t net, CpBoardLayer layer, CpBoardPoint at)
{
    CpMeasureCover fills;
    const CpMeasureBare *bare = cp_measure_bare(m, net, layer, &fills);
    return bare == NULL ? 0 : bare->mesh.triangles[cp_geom_tri_best(&bare->mesh, at)].part;
}

/* The piece has a filled drawing. */
static bool has_drawing(CpMeasure *m, const CpMeasureBare *bare, int32_t part)
{
    const CpBoardNet *record = &m->index->nets[bare->net];
    bool found = false;
    for (uint32_t i = 0U; !found && i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        cp_geom_shapes_clear(&m->others);
        if (ref.kind == CP_BOARD_KIND_SHAPE && !cp_measure_is_trace(m, ref)
            && cp_measure_shapes(m, ref, bare->layer, &m->others)) {
            found = (bool)(m->others.shape_count > 0U && is_of_part(bare, part, &m->others.shapes[0]));
        }
    }
    return found;
}

bool cp_measure_bare_filled(CpMeasure *m, const CpMeasureLayerOf *of, int32_t part)
{
    CpMeasureCover fills;
    const CpMeasureBare *bare = cp_measure_bare(m, of->net, of->layer, &fills);
    int32_t last = 0;
    bool found = (bool)(bare != NULL && has_drawing(m, bare, part));
    for (uint32_t i = 0U; bare != NULL && !found && i < fills.mesh->triangle_count; ++i) {
        const CpGeomTriangle *triangle = &fills.mesh->triangles[i];
        int32_t own = 0;
        if (triangle->part > 0 && triangle->part != last
            && cp_geom_part_at(&bare->mesh, fills.mesh->vertices[triangle->vertex[0]].at, &own) == CP_GEOM_OK && own > 0) {
            /* One corner is sufficient for a connected area. A rounded corner can be beside the copper: then look at the next one. */
            last = triangle->part;
            found = (bool)(own == part);
        }
    }
    return found;
}
