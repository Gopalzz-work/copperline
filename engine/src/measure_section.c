#include "measure_current.h"
#include "geom_mesh.h"

/* A cross-section that all of the current between two ends goes through.
 *
 * A cut is a straight line through the copper, from edge to edge. If a number of cuts divide
 * the two ends from each other, all of the current crosses them. The first cut is at the
 * narrowest place of the widest way. If there is still a way, the next cut is at the narrowest
 * place of this way, and so on. At the end, only the cuts around the copper of one of the two
 * ends count.
 *
 * A place between two edges of a pour is the side of two triangles, so the cut is this passage.
 * But the two triangles at the end of a long track can go along all of it. So a cut through a
 * track goes through these triangles, and each of them has a part on each side of the cut. The
 * graph then has a second node for the part on the right side. low is the number of the cut
 * through a triangle + 1, and mark is this second node. */

enum {
    CUTS = 16,       /* A net with more ways beside each other has no answer. */
    TRIES = 8,       /* Places along a track. */
    SIDES = 3,
    MARGIN = 2 * CP_GEOM_ROUND_ERROR_NM + 2 * CP_GEOM_GRID_ERROR_NM
};

/* A cut through a track is a line on one layer. All others are a passage. nodes are on the two
 * sides of the cut, and section is the area of the copper there in square nanometres. */
typedef struct {
    bool line;
    CpBoardLayer layer;
    CpGeomSide side;
    uint32_t passage;
    uint32_t nodes[2];
    double section;
} Cut;

typedef struct {
    Cut cuts[CUTS];
    uint32_t count;
    uint32_t nodes; /* With the second nodes of the triangles. */
} Cuts;

/* ---- The two parts of a triangle ------------------------------------------------------------ */

/* The node for the part of the triangle at this point. */
static uint32_t part_of(const CpMeasurePassages *graph, const Cuts *cuts, uint32_t node,
                        CpBoardPoint at)
{
    const uint32_t cut = graph->low[node];
    return cut != 0U && cp_geom_side_of(cuts->cuts[cut - 1U].side, at) < 0 ? graph->mark[node]
                                                                          : node;
}

static bool is_positive(int64_t value)
{
    return (bool)(value > 0);
}

/* The point is on the cut and not only on the line through it. */
static bool is_on(CpGeomSide cut, CpBoardPoint at)
{
    const int64_t along = cp_geom_along(cut, at);
    return (bool)(cp_geom_side_of(cut, at) == 0 && along >= 0 && along <= cp_geom_square(cut));
}

/* The cut goes through this side of a triangle. exact is false if a corner is on the cut: the
 * triangle then has no part on one of the two sides. */
static bool crosses(CpGeomSide cut, CpGeomSide side, bool *exact)
{
    const int64_t ends[2] = {cp_geom_side_of(cut, side.from), cp_geom_side_of(cut, side.to)};
    if (is_on(cut, side.from) || is_on(cut, side.to)) {
        *exact = false;
        return false;
    }
    /* The copper of the net ends before the end of the cut, so no end is on a side. */
    return (bool)(ends[0] != 0 && ends[1] != 0 && is_positive(ends[0]) != is_positive(ends[1])
                  && is_positive(cp_geom_side_of(side, cut.from))
                     != is_positive(cp_geom_side_of(side, cut.to)));
}

/* Give each triangle that the last cut goes through a second node. Return false if this is not
 * certain, or if another cut goes through the same triangle. */
static bool split_triangles(CpMeasure *m, Cuts *cuts)
{
    CpMeasurePassages *graph = &m->passages;
    Cut *cut = &cuts->cuts[cuts->count - 1U];
    const CpGeomMesh *mesh = &graph->net->layers[cut->layer];
    bool exact = true;
    for (uint32_t i = 0U; i < mesh->triangle_count && exact; ++i) {
        const uint32_t node = graph->first[cut->layer] + i;
        bool crossed = false;
        for (int32_t k = 0; k < (int32_t)SIDES && mesh->triangles[i].part > 0; ++k) {
            const CpGeomEdge edge = {(int32_t)i, k};
            crossed = (bool)(crosses(cut->side, cp_geom_tri_side(mesh, edge), &exact) || crossed);
        }
        if (crossed) {
            exact = (bool)(exact && graph->low[node] == 0U
                           && cuts->nodes < (uint32_t)CP_MEASURE_PASS_NODES);
            graph->low[node] = cuts->count;
            graph->mark[node] = cuts->nodes;
            cut->nodes[0] = node;
            cut->nodes[1] = cuts->nodes;
            cuts->nodes += exact ? 1U : 0U;
        }
    }
    return exact;
}

/* ---- Ways beside the cuts ------------------------------------------------------------------- */

static void unite(uint32_t *root, const uint32_t nodes[2])
{
    root[cp_measure_set_of(root, nodes[0])] = cp_measure_set_of(root, nodes[1]);
}

/* Join the parts of two triangles at a point of the side between them. */
static void join_parts(CpMeasurePassages *graph, const Cuts *cuts, const CpGeomStep *step,
                       CpBoardPoint at)
{
    const uint32_t parts[2] = {part_of(graph, cuts, (uint32_t)step->root, at),
                               part_of(graph, cuts, (uint32_t)step->left, at)};
    unite(graph->root, parts);
}

/* Join the parts of two triangles beside each other. */
static void join_side(CpMeasure *m, const Cuts *cuts, const CpGeomStep *step)
{
    CpMeasurePassages *graph = &m->passages;
    const CpBoardLayer layer = cp_measure_node_layer(graph, (uint32_t)step->root);
    const CpGeomMesh *mesh = &graph->net->layers[layer];
    const int32_t first = (int32_t)graph->first[layer];
    const uint32_t cut = graph->low[step->root];
    bool exact = true;
    for (int32_t i = 0; i < (int32_t)SIDES; ++i) {
        const CpGeomEdge edge = {step->root - first, i};
        const CpGeomSide side = cp_geom_tri_side(mesh, edge);
        if (mesh->triangles[edge.triangle].next[i] != step->left - first) {
            continue;
        }
        join_parts(graph, cuts, step, side.from);
        if (cut != 0U && cut == graph->low[step->left]
            && crosses(cuts->cuts[cut - 1U].side, side, &exact)) {
            join_parts(graph, cuts, step, side.to);
        }
    }
}

/* Join a hole with the triangle around its middle, and not with that of the passage: this is
 * the triangle around the middle of a circle that covers the hole. */
static void join_hole(CpMeasure *m, const Cuts *cuts, const CpGeomStep *step)
{
    CpMeasurePassages *graph = &m->passages;
    const CpGeomNet *net = graph->net;
    const uint32_t link = (uint32_t)step->root - cp_measure_first_link(graph);
    const CpBoardLayer layer = cp_measure_node_layer(graph, (uint32_t)step->left);
    const int32_t triangle = net->state[link * net->layer_count + layer].triangle;
    if (triangle >= 0) {
        const uint32_t nodes[2] = {
            (uint32_t)step->root,
            part_of(graph, cuts, graph->first[layer] + (uint32_t)triangle, net->links[link].at)};
        unite(graph->root, nodes);
    }
}

/* Join an end with the copper at its positions beside this passage. */
static void join_door(CpMeasure *m, const Cuts *cuts, const CpGeomStep *step)
{
    CpMeasurePassages *graph = &m->passages;
    const CpMeasureEnd *end = &graph->ends[(uint32_t)step->root - graph->first_end];
    for (uint32_t i = end->first_door; i < end->first_door + end->door_count; ++i) {
        const CpMeasureDoor *door = &graph->doors[i];
        if (door->node == (uint32_t)step->left) {
            const uint32_t nodes[2] = {(uint32_t)step->root,
                                       part_of(graph, cuts, door->node, door->at)};
            unite(graph->root, nodes);
        }
    }
}

static bool is_cut(const Cuts *cuts, uint32_t passage)
{
    for (uint32_t i = 0U; i < cuts->count; ++i) {
        if (!cuts->cuts[i].line && cuts->cuts[i].passage == passage) {
            return true;
        }
    }
    return false;
}

/* The passage that limits the widest way that crosses no cut, or CP_BOARD_NONE without a way. */
static uint32_t find_limit(CpMeasure *m, const CpMeasureTie *ways, const Cuts *cuts)
{
    CpMeasurePassages *graph = &m->passages;
    const uint32_t ends[2] = {graph->first_end + ways->one, graph->first_end + ways->two};
    cp_measure_sets_start(graph->root, cuts->nodes);
    for (uint32_t i = 0U; i < graph->passage_count; ++i) {
        const CpGeomStep *step = &m->steps[i];
        const uint32_t root = (uint32_t)step->root;
        if (is_cut(cuts, i)) {
            continue;
        }
        if (root < cp_measure_first_link(graph)) {
            join_side(m, cuts, step);
        } else if (root < graph->first_end) {
            join_hole(m, cuts, step);
        } else if (root == ends[0] || root == ends[1]) {
            join_door(m, cuts, step);
        }
        if (cp_measure_set_of(graph->root, ends[0]) == cp_measure_set_of(graph->root, ends[1])) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

/* ---- One cut -------------------------------------------------------------------------------- */

static bool is_outside(const CpGeomMesh *mesh, CpBoardPoint at)
{
    int32_t part = 1;
    return (bool)(cp_geom_part_at(mesh, at, &part) == CP_GEOM_OK && part <= 0);
}

/* The current starts everywhere in a pad, so no cut can go through one of the two ends. */
static bool is_beside_ends(CpMeasure *m, const CpMeasureTie *ways, const Cut *cut)
{
    return (bool)(!cp_measure_touches_end(m, ways->one, cut->layer, cut->side)
                  && !cp_measure_touches_end(m, ways->two, cut->layer, cut->side));
}

/* Forget the triangles of the last cut. */
static void take_back(CpMeasurePassages *graph, Cuts *cuts, uint32_t nodes)
{
    for (uint32_t i = 0U; i < graph->first_end; ++i) {
        graph->low[i] = graph->low[i] == cuts->count ? 0U : graph->low[i];
    }
    cuts->nodes = nodes;
    cuts->count--;
}

/* Cut through a track where nothing else of the net is beside it: first in the middle, and then
 * nearer to both of its ends. */
static bool cut_track(CpMeasure *m, const CpMeasureTie *ways, CpBoardRef track, Cuts *cuts)
{
    static const uint32_t eighths[TRIES - 1] = {4U, 3U, 5U, 2U, 6U, 1U, 7U};
    CpMeasurePassages *graph = &m->passages;
    Cut *cut = &cuts->cuts[cuts->count];
    CpBoardPoint line[2];
    cut->line = true;
    cut->layer = m->index->tracks[track.index].layer;
    for (size_t i = 0U; i < sizeof eighths / sizeof eighths[0]; ++i) {
        const uint32_t nodes = cuts->nodes;
        if (!cp_measure_track_section(m, track, eighths[i], line)) {
            return false;
        }
        cut->side.from = line[0];
        cut->side.to = line[1];
        const CpGeomMesh *mesh = &graph->net->layers[cut->layer];
        if (!is_outside(mesh, line[0]) || !is_outside(mesh, line[1])
            || !is_beside_ends(m, ways, cut)) {
            continue;
        }
        cuts->count++;
        if (split_triangles(m, cuts)) {
            return true;
        }
        take_back(graph, cuts, nodes);
    }
    return false;
}

/* Cut at the narrowest place of a way. Return false if this is not possible. */
static bool cut_way(CpMeasure *m, uint32_t net, const CpMeasureTie *way, Cuts *cuts)
{
    const CpGeomStep *step = &m->steps[way->passage];
    CpMeasureNeck neck;
    CpMeasureNarrowest narrow;
    cp_measure_passage_neck(m, way->passage, &neck);
    if (cuts->count >= (uint32_t)CUTS || !cp_measure_look_at_neck(m, net, &neck, &narrow)) {
        return false;
    }
    const double copper = (double)m->stack.copper[neck.layer];
    Cut *cut = &cuts->cuts[cuts->count];
    const Cut next = {false, neck.layer, {neck.from, neck.to}, way->passage,
                      {(uint32_t)step->root, (uint32_t)step->left},
                      (double)(narrow.width + narrow.error + (int64_t)MARGIN) * copper};
    *cut = next;
    if (narrow.track) {
        cut->section = (double)narrow.width * copper;
        return cut_track(m, way, narrow.object, cuts);
    }
    if ((uint32_t)step->root >= cp_measure_first_link(&m->passages)
        || !is_beside_ends(m, way, cut)) {
        return false; /* The current can go to a hole or a pad from all of its sides. */
    }
    cuts->count++;
    return true;
}

/* All cuts between the copper of this end and the other copper. */
static double section_around(CpMeasurePassages *graph, const Cuts *cuts, uint32_t end)
{
    const uint32_t set = cp_measure_set_of(graph->root, graph->first_end + end);
    double total = 0.0;
    for (uint32_t i = 0U; i < cuts->count; ++i) {
        const Cut *cut = &cuts->cuts[i];
        const bool one = (bool)(cp_measure_set_of(graph->root, cut->nodes[0]) == set);
        const bool two = (bool)(cp_measure_set_of(graph->root, cut->nodes[1]) == set);
        total += one != two ? cut->section : 0.0;
    }
    return total;
}

double cp_measure_section(CpMeasure *m, uint32_t net, const CpMeasureTie *ways)
{
    CpMeasurePassages *graph = &m->passages;
    Cuts cuts = {.count = 0U, .nodes = graph->node_count};
    CpMeasureTie way = *ways;
    cp_measure_zero(graph->low, graph->node_count * sizeof graph->low[0]);
    way.passage = find_limit(m, ways, &cuts);
    while (way.passage != CP_BOARD_NONE) {
        if (!cut_way(m, net, &way, &cuts)) {
            return 0.0;
        }
        way.passage = find_limit(m, ways, &cuts);
    }
    /* find_limit went through all passages, so the sets are complete. */
    const double sections[2] = {section_around(graph, &cuts, ways->one),
                                section_around(graph, &cuts, ways->two)};
    return sections[0] < sections[1] ? sections[0] : sections[1];
}
