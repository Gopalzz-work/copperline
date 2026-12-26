#include "measure_return.h"

/* CP_OBL_RETURN_UNCONNECTED_COPPER: copper that connects to no pad.
 *
 * Copper of a net connects only to copper of the same net. Copper without a net, such as a
 * shape of a footprint or a text as polygons, connects to each copper that it touches. */

/* The layer of the first copper of a node. */
static CpBoardLayer first_layer(const CpMeasureNode *node)
{
    uint32_t layer = 0U;
    while (layer < (uint32_t)CP_GEOM_MAX_LAYERS && (node->layers & (1U << layer)) == 0U) {
        layer++;
    }
    return (CpBoardLayer)layer;
}

/* A point on the copper of a node. */
static CpBoardPoint point_of(CpMeasure *m, const CpMeasureNode *node)
{
    if (node->polygon != CP_BOARD_NONE) {
        return m->index->points[m->index->polygons[node->polygon].first_point];
    }
    cp_geom_shapes_clear(&m->shapes);
    if (cp_measure_shapes(m, node->ref, first_layer(node), &m->shapes)
        && m->shapes.shape_count > 0U) {
        return m->shapes.shapes[0].points[0];
    }
    return node->box.min;
}

/* The nodes stay from the last net, so give their places at once. */
static void place_nodes(CpMeasure *m)
{
    const CpMeasureJoin *join = &m->join;
    for (uint32_t i = 0U; i < join->count && !m->answer->value.places_cut; ++i) {
        if (join->pad[i] || !cp_measure_node_counts(m, i)) {
            continue;
        }
        const CpMeasurePlace place = {
            point_of(m, &join->nodes[i]), first_layer(&join->nodes[i]), join->nodes[i].ref,
            {CP_BOARD_KIND_NONE, 0U}};
        cp_measure_place(m, &place);
    }
}

static uint32_t loose_count(const CpMeasureJoined *joined)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < (uint32_t)CP_MEASURE_LOOSE_KINDS; ++i) {
        count += joined->loose[i];
    }
    return count;
}

/* The nets with loose copper. Each one gives a place, so more than the places are not necessary. */
typedef struct {
    uint32_t nets[CP_MEASURE_PLACES + 1];
    uint32_t count;
} LooseNets;

/* If a part of the copper is not known, such as a zone without a fill, this part can connect the loose
 * copper to a pad. So the loose copper is then not compared. */
static void drop_unknown(CpMeasure *m, CpMeasureJoined *joined)
{
    const uint32_t loose = loose_count(joined);
    if (m->answer->value.incomplete && loose > 0U) {
        cp_measure_skipped(m, loose);
        joined->examined -= loose;
        cp_measure_clear(joined->loose, sizeof joined->loose / sizeof joined->loose[0]);
    }
}

/* Connect the copper of one net. */
static bool join_known(CpMeasure *m, uint32_t net, CpMeasureJoined *joined)
{
    const bool before = m->answer->value.incomplete;
    m->answer->value.incomplete = false;
    const bool done = cp_measure_joined(m, net, joined);
    if (done) {
        drop_unknown(m, joined);
    }
    m->answer->value.incomplete = (bool)(m->answer->value.incomplete || before);
    return done;
}

static void add_joined(CpMeasureJoined *sum, const CpMeasureJoined *joined)
{
    sum->examined += joined->examined;
    for (uint32_t i = 0U; i < (uint32_t)CP_MEASURE_LOOSE_KINDS; ++i) {
        sum->loose[i] += joined->loose[i];
    }
}

/* ---- Copper without a net ------------------------------------------------------------- */

static uint32_t count_of(const CpBoardCounts *counts, CpBoardKind kind)
{
    if (kind == CP_BOARD_KIND_TRACK) {
        return counts->tracks;
    }
    if (kind == CP_BOARD_KIND_VIA) {
        return counts->vias;
    }
    return kind == CP_BOARD_KIND_ZONE ? counts->zones : counts->shapes;
}

/* Add all objects of this kind without a net. */
static bool add_without_net(CpMeasure *m, CpBoardKind kind)
{
    const uint32_t count = count_of(&m->index->counts, kind);
    for (uint32_t i = 0U; i < count; ++i) {
        const CpBoardRef ref = {kind, i};
        CpBoardFacts facts;
        if (kind == CP_BOARD_KIND_SHAPE
            && (m->index->shapes[i].layer >= (CpBoardLayer)m->index->copper_count
                || m->index->shapes[i].net != CP_BOARD_NONE)) {
            continue;
        }
        if (cp_board_facts(m->index, ref, &facts) && facts.net == CP_BOARD_NONE
            && !cp_measure_node_object(m, ref)) {
            return false;
        }
    }
    return true;
}

/* A pad of any net, or copper with a net, holds the copper that touches it. The other copper
 * can be a mistake, but then KiCad reports a short circuit. */
static bool is_held(CpMeasure *m, uint32_t node)
{
    CpMeasureJoin *join = &m->join;
    const CpBoardLayerSet layers = {{join->nodes[node].layers, 0U}};
    const CpBoardSearch search = {layers, join->nodes[node].box};
    const uint32_t count = join->count;
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    bool held = false;
    while (!held && cp_board_search_next(m->index, &search, &ref)) {
        CpBoardFacts facts;
        if (!cp_board_facts(m->index, ref, &facts)
            || (ref.kind != CP_BOARD_KIND_PAD && facts.net == CP_BOARD_NONE)) {
            continue;
        }
        (void)cp_measure_node_object(m, ref);
        for (uint32_t i = count; !held && i < join->count; ++i) {
            held = cp_measure_nodes_touch(m, &join->nodes[node], &join->nodes[i]);
        }
        join->count = count;
    }
    return held;
}

static bool join_without_net(CpMeasure *m, CpMeasureJoined *joined)
{
    const CpMeasureJoined empty = {.name = 0U};
    CpMeasureJoin *join = &m->join;
    const bool before = m->answer->value.incomplete;
    m->answer->value.incomplete = false;
    *joined = empty;
    join->count = 0U;
    if (!add_without_net(m, CP_BOARD_KIND_TRACK)
        || !add_without_net(m, CP_BOARD_KIND_VIA)
        || !add_without_net(m, CP_BOARD_KIND_ZONE)
        || !add_without_net(m, CP_BOARD_KIND_SHAPE)) {
        return false;
    }
    join->used = join->count;
    cp_measure_join_pairs(m);
    for (uint32_t i = 0U; i < join->count; ++i) {
        join->pad[i] = is_held(m, i);
    }
    cp_measure_join_pads(join);
    cp_measure_join_count(m, joined);
    drop_unknown(m, joined);
    m->answer->value.incomplete = (bool)(m->answer->value.incomplete || before);
    return true;
}

/* ---- The rule --------------------------------------------------------------------------- */

static void say_loose(CpMeasure *m, const CpMeasureJoined *sum)
{
    static const char *const names[] = {"track", "via", "zone area", "copper shape"};
    uint32_t left = 0U;
    for (uint32_t i = 0U; i < (uint32_t)CP_MEASURE_LOOSE_KINDS; ++i) {
        left += sum->loose[i] > 0U ? 1U : 0U;
    }
    for (uint32_t i = 0U; i < (uint32_t)CP_MEASURE_LOOSE_KINDS; ++i) {
        if (sum->loose[i] == 0U) {
            continue;
        }
        left--;
        cp_measure_say_count(m, sum->loose[i], names[i]);
        if (left > 0U) {
            cp_measure_say(m, left == 1U ? " and " : ", ");
        }
    }
    cp_measure_say(m, loose_count(sum) == 1U ? " connects to no pad." : " connect to no pad.");
}

/* This connects the copper of the nets again, but most boards have no loose copper. */
static void place_loose(CpMeasure *m, const LooseNets *loose)
{
    for (uint32_t i = 0U; i < loose->count && !m->answer->value.places_cut; ++i) {
        CpMeasureJoined joined;
        if (cp_measure_join_net(m, loose->nets[i], &joined)) {
            place_nodes(m);
        }
    }
}

void cp_measure_unconnected(CpMeasure *m)
{
    CpMeasureJoined sum = {.name = 0U};
    CpMeasureJoined joined;
    LooseNets loose = {.count = 0U};
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
    for (uint32_t i = 0U; i < m->index->net_count; ++i) {
        if (m->index->nets[i].item_count == m->index->nets[i].pad_count) {
            continue;
        }
        if (!join_known(m, i, &joined)) {
            continue;
        }
        add_joined(&sum, &joined);
        if (loose_count(&joined) > 0U && loose.count <= (uint32_t)CP_MEASURE_PLACES) {
            loose.nets[loose.count] = i;
            loose.count++;
        }
    }
    if (join_without_net(m, &joined)) {
        add_joined(&sum, &joined);
        if (loose_count(&joined) > 0U) {
            place_nodes(m);
        }
    }
    cp_measure_examined(m, sum.examined);
    cp_measure_count(m, loose_count(&sum));
    if (loose_count(&sum) > 0U) {
        place_loose(m, &loose);
        say_loose(m, &sum);
    }
}
