#include "measure_return.h"

/* Which copper of a net touches which other copper.
 *
 * Without a zone, the function compares all objects with boxes that touch. With a zone, the
 * mesh of each layer gives the connected pieces, because an outline of a zone can have very
 * many points. A via, or a pad with a plated hole, connects its layers. */

enum {
    /* More objects than this use the meshes also without a zone. */
    PAIRS_MAX = 3000,
    /* A corner can be on the edge of the copper, so look at some of them. */
    CORNERS = 16,
    SUBJECT_PADS = 32
};

/* ---- Groups ------------------------------------------------------------------------- */

static uint32_t root_of(CpMeasureJoin *join, uint32_t node)
{
    while (join->group[node] != node) {
        join->group[node] = join->group[join->group[node]];
        node = join->group[node];
    }
    return node;
}

static void connect(CpMeasureJoin *join, uint32_t one, uint32_t two)
{
    const uint32_t first = root_of(join, one);
    const uint32_t second = root_of(join, two);
    /* The smaller number stays, so that the order has no effect. */
    if (first < second) {
        join->group[second] = first;
    } else {
        join->group[first] = second;
    }
}

/* ---- Nodes ----------------------------------------------------------------------------- */

bool cp_measure_node_add(CpMeasure *m, const CpMeasureNode *node)
{
    CpMeasureJoin *join = &m->join;
    if (join->count >= (uint32_t)CP_MEASURE_NODES) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    join->nodes[join->count] = *node;
    join->group[join->count] = join->count;
    join->area[join->count] = CP_BOARD_NONE;
    join->pad[join->count] = (bool)(node->ref.kind == CP_BOARD_KIND_PAD);
    join->count++;
    return true;
}

/* The copper layers with copper of an object. They are the first rows of the layer table. */
static uint32_t copper_layers(const CpMeasure *m, CpBoardRef ref, CpBoardLayerSet set)
{
    const bool drilled = (bool)(ref.kind == CP_BOARD_KIND_PAD || ref.kind == CP_BOARD_KIND_VIA);
    uint32_t layers = 0U;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const bool copper = (bool)(cp_board_layer_has(set, (CpBoardLayer)i)
            && (!drilled || cp_board_copper_state(m->index, ref, (CpBoardLayer)i)
                                != CP_BOARD_COPPER_NONE));
        layers |= copper ? 1U << i : 0U;
    }
    return layers;
}

/* Each filled polygon of a zone is one node. */
static bool add_zone(CpMeasure *m, CpBoardRef ref)
{
    const CpBoardZone *zone = &m->index->zones[ref.index];
    const uint32_t first = zone->first_polygon + zone->outline_count;
    for (uint32_t i = first; !zone->rule_area && i < first + zone->fill_count; ++i) {
        const CpBoardPolygon *polygon = &m->index->polygons[i];
        const CpMeasureNode node = {
            ref, i, polygon->layer < (CpBoardLayer)m->index->copper_count
                        ? 1U << polygon->layer : 0U, polygon->box};
        if (node.layers != 0U && !cp_measure_node_add(m, &node)) {
            return false;
        }
    }
    return true;
}

bool cp_measure_node_object(CpMeasure *m, CpBoardRef ref)
{
    CpBoardFacts facts;
    if (ref.kind == CP_BOARD_KIND_ZONE) {
        return add_zone(m, ref);
    }
    if (!cp_board_facts(m->index, ref, &facts)) {
        return true;
    }
    const CpMeasureNode node = {ref, CP_BOARD_NONE, copper_layers(m, ref, facts.layers), facts.box};
    return (bool)(node.layers == 0U || cp_measure_node_add(m, &node));
}

bool cp_measure_nodes_read(CpMeasure *m, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    m->join.count = 0U;
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        if (!cp_measure_node_object(m, m->index->net_items[record->first_item + i])) {
            return false;
        }
    }
    m->join.used = m->join.count;
    return true;
}

/* ---- Objects that touch ------------------------------------------------------------------ */

/* Read the copper of a node on one layer into the list. */
static bool node_shapes(CpMeasure *m, const CpMeasureNode *node, CpBoardLayer layer,
                        CpGeomShapes *list)
{
    if (node->polygon == CP_BOARD_NONE) {
        return cp_measure_shapes(m, node->ref, layer, list);
    }
    const CpBoardPolygon *polygon = &m->index->polygons[node->polygon];
    const CpGeomShape shape = {&m->index->points[polygon->first_point], polygon->point_count, 0,
                               true};
    if (list->shape_count >= list->shape_capacity) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    list->shapes[list->shape_count] = shape;
    list->shape_count++;
    return true;
}

static bool touch_on(CpMeasure *m, const CpMeasureNode *one, const CpMeasureNode *two,
                     CpBoardLayer layer)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    bool found = false;
    cp_geom_shapes_clear(&m->shapes);
    cp_geom_shapes_clear(&m->others);
    return (bool)(node_shapes(m, one, layer, &m->shapes)
                  && node_shapes(m, two, layer, &m->others)
                  && cp_measure_list_gap(m, &m->shapes, &m->others, &gap, &found)
                  && found && gap.distance == 0);
}

bool cp_measure_nodes_touch(CpMeasure *m, const CpMeasureNode *one, const CpMeasureNode *two)
{
    const uint32_t common = one->layers & two->layers;
    bool touch = false;
    for (uint32_t i = 0U; !touch && i < m->index->copper_count; ++i) {
        touch = (bool)((common & (1U << i)) != 0U && touch_on(m, one, two, (CpBoardLayer)i));
    }
    return touch;
}

bool cp_measure_node_touches(CpMeasure *m, const CpMeasureNode *node, const CpGeomShape *shape,
                             CpBoardLayer layer)
{
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    bool found = false;
    cp_geom_shapes_clear(&m->shapes);
    cp_geom_shapes_clear(&m->others);
    return (bool)(cp_measure_add_shape(&m->shapes, shape) && node_shapes(m, node, layer, &m->others)
                  && cp_measure_list_gap(m, &m->shapes, &m->others, &gap, &found)
                  && found && gap.distance == 0);
}

uint32_t cp_measure_nodes_layers(CpMeasure *m, const CpMeasureNode *one, const CpMeasureNode *two)
{
    const uint32_t common = cp_measure_boxes_near(one->box, two->box, 0)
        ? one->layers & two->layers : 0U;
    uint32_t layers = 0U;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const bool touch = (bool)((common & (1U << i)) != 0U
                                  && touch_on(m, one, two, (CpBoardLayer)i));
        layers |= touch ? 1U << i : 0U;
    }
    return layers;
}

/* Connect the node with those before it. */
static void join_before(CpMeasure *m, uint32_t node)
{
    CpMeasureJoin *join = &m->join;
    const CpMeasureNode *one = &join->nodes[node];
    for (uint32_t i = 0U; i < node; ++i) {
        const CpMeasureNode *two = &join->nodes[i];
        /* The exact distance is slow, so ask the simple questions first. */
        if ((one->layers & two->layers) != 0U && cp_measure_boxes_near(one->box, two->box, 0)
            && root_of(join, node) != root_of(join, i) && cp_measure_nodes_touch(m, one, two)) {
            connect(join, node, i);
        }
    }
}

void cp_measure_join_pairs(CpMeasure *m)
{
    for (uint32_t i = 1U; i < m->join.count; ++i) {
        join_before(m, i);
    }
}

/* ---- Pieces of a mesh ---------------------------------------------------------------------- */

/* The piece of copper beneath one of the first corners, or 0. */
static uint32_t piece_of(const CpGeomMesh *mesh, const CpGeomShapes *list)
{
    int32_t part = 0;
    for (uint32_t i = 0U; i < list->shape_count && part <= 0; ++i) {
        const CpGeomShape *shape = &list->shapes[i];
        for (uint32_t k = 0U; k < shape->count && k < (uint32_t)CORNERS && part <= 0; ++k) {
            part = cp_geom_part_at(mesh, shape->points[k], &part) == CP_GEOM_OK ? part : 0;
        }
    }
    return part > 0 ? (uint32_t)part : 0U;
}

/* Connect the nodes with the pieces of one layer. */
static bool connect_layer(CpMeasure *m, uint32_t net, CpBoardLayer layer)
{
    CpMeasureJoin *join = &m->join;
    const CpGeomMesh *mesh = cp_measure_mesh(m, net, layer);
    if (mesh == NULL) {
        return false;
    }
    const uint32_t first = join->used;
    if (mesh->piece_count > (uint32_t)CP_MEASURE_NODES - first) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    for (uint32_t i = first; i < first + mesh->piece_count; ++i) {
        join->group[i] = i;
        join->pad[i] = false;
        join->area[i] = CP_BOARD_NONE;
    }
    join->used += mesh->piece_count;
    for (uint32_t i = 0U; i < join->count; ++i) {
        const CpMeasureNode *node = &join->nodes[i];
        cp_geom_shapes_clear(&m->shapes);
        if ((node->layers & (1U << layer)) == 0U || !node_shapes(m, node, layer, &m->shapes)) {
            continue;
        }
        const uint32_t piece = piece_of(mesh, &m->shapes);
        const uint32_t own = piece > 0U ? first + piece - 1U : i;
        connect(join, i, own);
        join->area[i] = piece > 0U && node->polygon != CP_BOARD_NONE ? own : CP_BOARD_NONE;
    }
    return true;
}

static bool connect_pieces(CpMeasure *m, uint32_t net)
{
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if (!connect_layer(m, net, (CpBoardLayer)i)) {
            return false;
        }
    }
    return true;
}

/* ---- One net ------------------------------------------------------------------------------ */

/* The nodes with a pad in their group. */
void cp_measure_join_pads(CpMeasureJoin *join)
{
    for (uint32_t i = 0U; i < join->count; ++i) {
        const uint32_t root = root_of(join, i);
        join->pad[root] = (bool)(join->pad[root] || join->pad[i]);
    }
    for (uint32_t i = 0U; i < join->count; ++i) {
        join->pad[i] = join->pad[root_of(join, i)];
    }
}

/* The polygons of one zone that touch are one area. They follow each other. */
static bool is_first_of_area(const CpMeasureJoin *join, uint32_t node)
{
    const uint32_t zone = join->nodes[node].ref.index;
    bool first = true;
    for (uint32_t i = node; first && i > 0U && join->area[node] != CP_BOARD_NONE; --i) {
        const CpMeasureNode *other = &join->nodes[i - 1U];
        if (other->ref.kind != CP_BOARD_KIND_ZONE || other->ref.index != zone) {
            break;
        }
        first = (bool)(join->area[i - 1U] != join->area[node]);
    }
    return first;
}

bool cp_measure_node_counts(const CpMeasure *m, uint32_t node)
{
    const CpMeasureJoin *join = &m->join;
    return (bool)(join->nodes[node].ref.kind != CP_BOARD_KIND_PAD
                  && (join->nodes[node].ref.kind != CP_BOARD_KIND_ZONE
                      || is_first_of_area(join, node)));
}

static CpMeasureLoose kind_of(const CpMeasureNode *node)
{
    if (node->ref.kind == CP_BOARD_KIND_TRACK) {
        return CP_MEASURE_LOOSE_TRACK;
    }
    if (node->ref.kind == CP_BOARD_KIND_VIA) {
        return CP_MEASURE_LOOSE_VIA;
    }
    return node->ref.kind == CP_BOARD_KIND_ZONE ? CP_MEASURE_LOOSE_AREA : CP_MEASURE_LOOSE_SHAPE;
}

void cp_measure_join_count(CpMeasure *m, CpMeasureJoined *joined)
{
    CpMeasureJoin *join = &m->join;
    uint32_t root = CP_BOARD_NONE;
    joined->routed = true;
    for (uint32_t i = 0U; i < join->count; ++i) {
        /* No copper must go to the pad of a part that is not fitted. */
        if (join->nodes[i].ref.kind == CP_BOARD_KIND_PAD && cp_measure_is_pin(m, join->nodes[i].ref.index)) {
            const uint32_t own = root_of(join, i);
            joined->routed = (bool)(joined->routed && (root == CP_BOARD_NONE || root == own));
            root = own;
        }
        if (cp_measure_node_counts(m, i)) {
            joined->examined++;
            joined->loose[kind_of(&join->nodes[i])] += join->pad[i] ? 0U : 1U;
        }
    }
}

bool cp_measure_join_net(CpMeasure *m, uint32_t net, CpMeasureJoined *joined)
{
    const CpBoardNet *record = &m->index->nets[net];
    const CpMeasureJoined empty = {.name = cp_measure_net_name(m->index, net)};
    *joined = empty;
    if (!cp_measure_nodes_read(m, net)) {
        return false;
    }
    if (record->zone_count > 0U || m->join.count > (uint32_t)PAIRS_MAX) {
        if (!connect_pieces(m, net)) {
            return false;
        }
    } else {
        cp_measure_join_pairs(m);
    }
    cp_measure_join_pads(&m->join);
    cp_measure_join_count(m, joined);
    return true;
}

/* A result with the text 0 is never used. */
void cp_measure_join_forget(CpMeasureJoin *join)
{
    for (size_t i = 0U; i < (size_t)CP_MEASURE_JOIN_SLOTS; ++i) {
        join->slots[i].text = 0U;
    }
}

bool cp_measure_joined(CpMeasure *m, uint32_t net, CpMeasureJoined *joined)
{
    const uint64_t name = cp_measure_net_name(m->index, net);
    const CpMeasureNetSlot *slot = cp_measure_net_slot(&m->history, name);
    CpMeasureJoined *stored = &m->join.slots[name % (uint64_t)CP_MEASURE_JOIN_SLOTS];
    cp_measure_reads_net(m, net);
    if (slot != NULL && slot->text != 0U && stored->name == name && stored->text == slot->text) {
        *joined = *stored;
        return true;
    }
    /* A result that is not complete must say so each time, so do not keep it. A rule that does not look at a hatched
     * drawing does not see that the result is not complete. */
    const bool before = m->answer->value.incomplete;
    m->answer->value.incomplete = false;
    const bool done = cp_measure_join_net(m, net, joined);
    if (done && slot != NULL && !m->answer->value.incomplete && m->unread == 0U) {
        joined->text = slot->text;
        *stored = *joined;
    }
    m->answer->value.incomplete = (bool)(m->answer->value.incomplete || before);
    return done;
}

static void say_not_routed(CpMeasure *m, uint32_t net)
{
    cp_measure_incomplete(m, "");
    cp_measure_say_net(m, net);
    cp_measure_say(m, " is not completely routed.");
}

bool cp_measure_routed(CpMeasure *m, uint32_t net)
{
    CpMeasureJoined joined = {.routed = false};
    const bool read = (bool)(net < m->index->net_count && cp_measure_joined(m, net, &joined));
    cp_measure_step(m, CP_MEASURE_STEP_ROUTED, (bool)(read && joined.routed));
    if (read && !joined.routed) {
        say_not_routed(m, net);
    }
    return (bool)(read && joined.routed);
}

/* The connected copper of the last net at the pads of the subject parts. */
typedef struct {
    uint32_t groups[SUBJECT_PADS];
    uint32_t count;
} Subjects;

static Subjects subject_groups(CpMeasure *m)
{
    Subjects found = {.count = 0U};
    for (uint32_t i = 0U; i < m->join.count; ++i) {
        const CpBoardRef ref = m->join.nodes[i].ref;
        if (ref.kind == CP_BOARD_KIND_PAD && found.count < (uint32_t)SUBJECT_PADS
            && cp_measure_is_subject_part(m, m->index->pads[ref.index].footprint)) {
            found.groups[found.count] = root_of(&m->join, i);
            found.count++;
        }
    }
    return found;
}

static bool has_group(const Subjects *subjects, uint32_t group)
{
    bool found = false;
    for (uint32_t i = 0U; i < subjects->count; ++i) {
        found = (bool)(found || subjects->groups[i] == group);
    }
    return found;
}

bool cp_measure_routed_to_subject(CpMeasure *m, uint32_t net)
{
    CpMeasureJoined joined = {.routed = false};
    if (!cp_measure_joined(m, net, &joined) || joined.routed) {
        return joined.routed;
    }
    /* The nodes can be those of another net, so read them again. */
    bool routed = cp_measure_join_net(m, net, &joined);
    const Subjects subjects = subject_groups(m);
    for (uint32_t i = 0U; routed && i < m->join.count; ++i) {
        const CpBoardRef ref = m->join.nodes[i].ref;
        routed = (bool)(ref.kind != CP_BOARD_KIND_PAD || !cp_measure_is_pin(m, ref.index)
                        || has_group(&subjects, root_of(&m->join, i)));
    }
    if (!routed) {
        say_not_routed(m, net);
    }
    return routed;
}
