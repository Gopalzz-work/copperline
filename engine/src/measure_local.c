#include "measure_work.h"

/* The pieces of copper of one net on one layer.
 *
 * A mesh of a complete layer takes a long time, and most checks look only at the copper around one
 * pad. So the objects of a layer go into groups first: two objects whose boxes touch are in the
 * same group. Copper of two groups cannot touch. A small group gets its own mesh. A group with a
 * zone is large, so it uses the mesh of the complete layer, which stays for the next board.
 *
 * The choice depends only on the board, and not on the checks before, so a check has the same
 * result after a change and on a new start. */

enum {
    /* More than all errors of a position. A point beside a pad is also in its group. */
    MORE = 1000,
    BOX_MORE = 10000,
    LARGE = 30000000, /* It is better to need all objects of the net than such an area. */
    HALF = 2,
    HEADS = CP_MEASURE_PIECE_HEADS
};

/* ---- The objects of a layer ------------------------------------------------------------- */

static uint32_t head_of(uint32_t net, CpBoardLayer layer, uint32_t group)
{
    const uint64_t name = cp_measure_mixed(((uint64_t)net << 32U) | (uint32_t)layer, group);
    return (uint32_t)(name % (uint64_t)HEADS);
}

/* The object changes the copper in a way that this file does not know. */
static bool is_special(const CpBoardIndex *index, CpBoardRef ref)
{
    return (bool)(ref.kind == CP_BOARD_KIND_ZONE
                  || (ref.kind == CP_BOARD_KIND_PAD && index->pads[ref.index].drills.machined)
                  || (ref.kind == CP_BOARD_KIND_VIA && index->vias[ref.index].drills.machined));
}

/* Read the objects of the layer. Return false if they do not fit. */
static bool read_items(CpMeasure *m, CpMeasureGroups *groups)
{
    const CpBoardNet *record = &m->index->nets[groups->net];
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        CpBoardFacts facts;
        if (!cp_board_facts(m->index, ref, &facts)
            || !cp_board_layer_has(facts.layers, groups->layer)) {
            continue;
        }
        if (m->piece_item_count >= (uint32_t)CP_MEASURE_PIECE_ITEMS) {
            return false;
        }
        const CpMeasurePieceItem item = {
            cp_measure_larger_box(facts.box, (int64_t)MORE), i, groups->count, CP_BOARD_NONE,
            is_special(m->index, ref)};
        m->piece_items[m->piece_item_count] = item;
        m->piece_item_count++;
        groups->count++;
    }
    return true;
}

/* ---- The groups ------------------------------------------------------------------------- */

/* A heap of objects. The one with the largest left side is first. */
typedef struct {
    const CpMeasurePieceItem *items;
    uint32_t *order;
    uint32_t count;
} Heap;

/* Move the entry at the top down to its place. */
static void sift(const Heap *heap, uint32_t top)
{
    const CpMeasurePieceItem *items = heap->items;
    uint32_t *order = heap->order;
    const uint32_t moved = order[top];
    uint32_t at = top;
    for (uint32_t next = (uint32_t)HALF * at + 1U; next < heap->count;
         next = (uint32_t)HALF * at + 1U) {
        if (next + 1U < heap->count
            && items[order[next + 1U]].box.min.x > items[order[next]].box.min.x) {
            next++;
        }
        if (items[order[next]].box.min.x <= items[moved].box.min.x) {
            break;
        }
        order[at] = order[next];
        at = next;
    }
    order[at] = moved;
}

/* Sort the objects from left to right. */
static void sort_items(CpMeasure *m, const CpMeasureGroups *groups)
{
    Heap heap = {&m->piece_items[groups->first], m->piece_order, groups->count};
    for (uint32_t i = 0U; i < groups->count; ++i) {
        heap.order[i] = i;
    }
    for (uint32_t i = groups->count / (uint32_t)HALF; i > 0U; --i) {
        sift(&heap, i - 1U);
    }
    while (heap.count > 1U) {
        heap.count--;
        const uint32_t last = heap.order[heap.count];
        heap.order[heap.count] = heap.order[0];
        heap.order[0] = last;
        sift(&heap, 0U);
    }
}

static uint32_t root_of(const CpMeasurePieceItem *items, uint32_t item)
{
    while (items[item].group != item) {
        item = items[item].group;
    }
    return item;
}

/* The smaller number stays the number of the group. */
static void join(CpMeasurePieceItem *items, uint32_t one, uint32_t two)
{
    const uint32_t first = root_of(items, one);
    const uint32_t second = root_of(items, two);
    if (first < second) {
        items[second].group = first;
    } else {
        items[first].group = second;
    }
}

/* Join the object at this place of the order with each one to the right that touches it. */
static void join_right(CpMeasure *m, const CpMeasureGroups *groups, uint32_t place)
{
    CpMeasurePieceItem *items = &m->piece_items[groups->first];
    const uint32_t *order = m->piece_order;
    const CpBoardBox box = items[order[place]].box;
    for (uint32_t i = place + 1U;
         i < groups->count && items[order[i]].box.min.x <= box.max.x; ++i) {
        const CpBoardBox other = items[order[i]].box;
        if (other.min.y <= box.max.y && other.max.y >= box.min.y) {
            join(items, order[place], order[i]);
        }
    }
}

/* Make a list of the objects of each group, in the order of the net. The number of a group is its
 * first object. */
static void list_groups(CpMeasure *m, const CpMeasureGroups *groups)
{
    CpMeasurePieceItem *items = &m->piece_items[groups->first];
    for (uint32_t i = 0U; i < groups->count; ++i) {
        items[i].group = items[items[i].group].group;
    }
    for (uint32_t i = groups->count; i > 0U; --i) {
        CpMeasurePieceItem *item = &items[i - 1U];
        CpMeasurePieceItem *first = &items[item->group];
        if (first != item) {
            item->next = first->next;
            first->next = i - 1U;
            first->special = (bool)(first->special || item->special);
        }
    }
}

/* The groups of a net on one layer, or NULL if the store is full. */
static const CpMeasureGroups *groups_of(CpMeasure *m, uint32_t net, CpBoardLayer layer)
{
    uint32_t *head = &m->groups_heads[head_of(net, layer, 0U)];
    for (uint32_t i = *head; i != 0U; i = m->groups[i - 1U].next) {
        if (m->groups[i - 1U].net == net && m->groups[i - 1U].layer == layer) {
            return &m->groups[i - 1U];
        }
    }
    const CpMeasureGroups start = {net, layer, m->piece_item_count, 0U, *head};
    CpMeasureGroups *groups = &m->groups[m->groups_count];
    if (m->groups_count >= (uint32_t)CP_MEASURE_PIECE_NETS) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return NULL;
    }
    *groups = start;
    if (!read_items(m, groups)) {
        m->piece_item_count = start.first;
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return NULL;
    }
    sort_items(m, groups);
    for (uint32_t i = 0U; i < groups->count; ++i) {
        join_right(m, groups, i);
    }
    list_groups(m, groups);
    m->groups_count++;
    *head = m->groups_count;
    return groups;
}

/* ---- The mesh of a group ---------------------------------------------------------------- */

static CpGeomStatus add_object(CpMeasure *m, const CpMeasureGroups *groups, uint32_t item,
                               CpGeomMesh *mesh)
{
    const uint32_t first = m->index->nets[groups->net].first_item;
    m->others.shape_count = 0U;
    m->others.point_count = 0U;
    CpGeomStatus status = cp_geom_board_shapes(m->index, m->index->net_items[first + item],
                                               groups->layer, &m->others);
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < m->others.shape_count; ++i) {
        status = cp_geom_mesh_add(mesh, &m->others.shapes[i]);
    }
    return status;
}

static CpGeomStatus draw_group(CpMeasure *m, const CpMeasureGroups *groups, uint32_t group,
                               CpMeasurePiece *piece)
{
    const CpMeasurePieceItem *items = &m->piece_items[groups->first];
    CpGeomStatus status = cp_geom_mesh_begin(&piece->mesh, &m->memory);
    cp_geom_shapes_clear(&m->others);
    for (uint32_t i = group; status == CP_GEOM_OK && i != CP_BOARD_NONE; i = items[i].next) {
        status = add_object(m, groups, items[i].item, &piece->mesh);
    }
    if (status != CP_GEOM_OK) {
        piece->mesh.status = status; /* The mesh then gives its memory back. */
    }
    status = cp_geom_mesh_finish(&piece->mesh);
    piece->mesh.hatched = m->others.hatched;
    piece->mesh.unfilled = m->others.unfilled;
    const CpGeomNet net = {.layers = &piece->mesh, .depth = m->depth, .layer_count = 1U};
    piece->geom = net;
    return status == CP_GEOM_OK ? cp_geom_net_init(&piece->geom) : status;
}

/* The mesh of a group without a zone, or NULL. */
static CpMeasurePiece *piece_of(CpMeasure *m, const CpMeasureGroups *groups, uint32_t group)
{
    uint32_t *head = &m->piece_heads[head_of(groups->net, groups->layer, group)];
    for (uint32_t i = *head; i != 0U; i = m->pieces[i - 1U].next) {
        if (m->pieces[i - 1U].groups == groups && m->pieces[i - 1U].group == group) {
            return &m->pieces[i - 1U];
        }
    }
    if (m->piece_count >= (uint32_t)CP_MEASURE_PIECES) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return NULL;
    }
    CpMeasurePiece *piece = &m->pieces[m->piece_count];
    cp_measure_trial_keep(m);
    const CpGeomStatus status = draw_group(m, groups, group, piece);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return NULL;
    }
    piece->groups = groups;
    piece->group = group;
    piece->next = *head;
    m->piece_count++;
    *head = m->piece_count;
    return piece;
}

/* ---- Positions --------------------------------------------------------------------------- */

/* The group of the objects at a point, or CP_BOARD_NONE. All objects there are in one group. */
static uint32_t group_at(const CpMeasure *m, const CpMeasureGroups *groups, CpBoardPoint at)
{
    const CpMeasurePieceItem *items = &m->piece_items[groups->first];
    for (uint32_t i = 0U; i < groups->count; ++i) {
        if (cp_measure_box_has(items[i].box, at)) {
            return items[i].group;
        }
    }
    return CP_BOARD_NONE;
}

/* The group of the object at this place in the list of the net, or CP_BOARD_NONE. */
static uint32_t group_of(const CpMeasure *m, const CpMeasureGroups *groups, uint32_t item)
{
    const CpMeasurePieceItem *items = &m->piece_items[groups->first];
    uint32_t low = 0U;
    uint32_t high = groups->count;
    while (low < high) {
        const uint32_t middle = low + (high - low) / (uint32_t)HALF;
        if (items[middle].item < item) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low < groups->count && items[low].item == item ? items[low].group : CP_BOARD_NONE;
}

static bool is_group_special(const CpMeasure *m, const CpMeasureGroups *groups, uint32_t group)
{
    return m->piece_items[groups->first + group].special;
}

CpGeomNet *cp_measure_piece_net(CpMeasure *m, uint32_t net, CpBoardLayer layer, CpBoardPoint at)
{
    if (net >= m->index->net_count || layer >= (CpBoardLayer)m->index->copper_count) {
        return NULL;
    }
    cp_measure_reads_layer(m, net, layer);
    const CpMeasureGroups *groups = groups_of(m, net, layer);
    if (groups == NULL) {
        return NULL;
    }
    const uint32_t group = group_at(m, groups, at);
    if (group == CP_BOARD_NONE || is_group_special(m, groups, group)) {
        return cp_measure_layer_net(m, net, layer);
    }
    CpMeasurePiece *piece = piece_of(m, groups, group);
    if (piece == NULL) {
        return NULL;
    }
    /* A hatched shape: the mesh of the layer says this in the answer. */
    return piece->mesh.hatched + piece->mesh.unfilled > 0U ? cp_measure_layer_net(m, net, layer)
                                                           : &piece->geom;
}

bool cp_measure_in_piece(CpMeasure *m, uint32_t net, CpBoardLayer layer,
                         const CpMeasurePoints *points)
{
    const CpMeasureGroups *groups = groups_of(m, net, layer);
    bool good = (bool)(groups != NULL && points->count > 0U);
    for (uint32_t i = 1U; good && i < points->count; ++i) {
        good = (bool)(group_at(m, groups, points->ports[i].at)
                      == group_at(m, groups, points->ports[0].at));
    }
    return good;
}

int32_t cp_measure_item_piece(CpMeasure *m, uint32_t net, const CpMeasureItem *item)
{
    const CpMeasureGroups *groups = groups_of(m, net, item->layer);
    const uint32_t group = groups == NULL ? CP_BOARD_NONE : group_of(m, groups, item->place);
    int32_t part = 0;
    if (group == CP_BOARD_NONE) {
        return 0;
    }
    if (!is_group_special(m, groups, group)) {
        return -1 - (int32_t)group;
    }
    const CpGeomMesh *mesh = cp_measure_mesh(m, net, item->layer);
    return mesh != NULL && cp_geom_part_at(mesh, item->at, &part) == CP_GEOM_OK && part > 0
        ? part : 0;
}

/* ---- Needs ------------------------------------------------------------------------------- */

static void grow(CpBoardBox *all, CpBoardBox box)
{
    all->min.x = box.min.x < all->min.x ? box.min.x : all->min.x;
    all->min.y = box.min.y < all->min.y ? box.min.y : all->min.y;
    all->max.x = box.max.x > all->max.x ? box.max.x : all->max.x;
    all->max.y = box.max.y > all->max.y ? box.max.y : all->max.y;
}

/* The box around a piece of copper of a mesh. */
static CpBoardBox part_box(const CpGeomMesh *mesh, int32_t part)
{
    CpBoardBox box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        const CpGeomTriangle *triangle = &mesh->triangles[i];
        for (uint32_t k = 0U; triangle->part == part && k < 3U; ++k) {
            const CpBoardPoint at = mesh->vertices[triangle->vertex[k]].at;
            const CpBoardBox point = {at, at};
            grow(&box, point);
        }
    }
    return box;
}

/* The box around the piece at the point. Return false if there is none. */
static bool find_box(CpMeasure *m, const CpMeasureGroups *groups, CpBoardPoint at, CpBoardBox *box)
{
    const CpMeasurePieceItem *items = &m->piece_items[groups->first];
    const uint32_t group = group_at(m, groups, at);
    int32_t part = 0;
    if (group == CP_BOARD_NONE) {
        return false;
    }
    if (!is_group_special(m, groups, group)) {
        *box = items[group].box;
        for (uint32_t i = group; i != CP_BOARD_NONE; i = items[i].next) {
            grow(box, items[i].box);
        }
        return true;
    }
    const CpGeomMesh *mesh = cp_measure_mesh(m, groups->net, groups->layer);
    if (mesh == NULL || cp_geom_part_at(mesh, at, &part) != CP_GEOM_OK || part <= 0) {
        return false;
    }
    *box = part_box(mesh, part);
    return true;
}

/* New copper of the net belongs to the piece only if it touches the piece. */
void cp_measure_reads_piece(CpMeasure *m, uint32_t net, CpBoardLayer layer, CpBoardPoint at)
{
    const bool alone = m->alone;
    const bool unchecked = m->unchecked;
    CpBoardBox box = {{0, 0}, {0, 0}};
    m->alone = true;
    m->unchecked = true;
    const CpMeasureGroups *groups = groups_of(m, net, layer);
    const bool found = (bool)(groups != NULL && find_box(m, groups, at, &box));
    m->alone = alone;
    m->unchecked = unchecked;
    const bool small = (bool)(found && (int64_t)box.max.x - box.min.x < (int64_t)LARGE
                              && (int64_t)box.max.y - box.min.y < (int64_t)LARGE);
    box = small ? cp_measure_larger_box(box, (int64_t)BOX_MORE) : box;
    cp_measure_reads_copper(m, net, cp_measure_layer_set(1U << layer), small ? &box : NULL);
}

void cp_measure_pieces_reset(CpMeasure *m)
{
    m->groups_count = 0U;
    m->piece_count = 0U;
    m->piece_item_count = 0U;
    cp_measure_clear(m->groups_heads, sizeof m->groups_heads / sizeof m->groups_heads[0]);
    cp_measure_clear(m->piece_heads, sizeof m->piece_heads / sizeof m->piece_heads[0]);
}
