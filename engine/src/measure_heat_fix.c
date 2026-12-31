#include "measure_heat.h"
#include <math.h>
#include "geom_net.h"
#include "measure_current.h"

/* A fix for a thermal pad with too few vias: move the vias of the net from beside the pad into
 * it, or else add new ones. A via that connects a pad, a track or a zone stays. The value after
 * the edits comes from the same functions as the measurement, with the vias at their new
 * places. */

enum {
    MORE = 1000000,    /* The space around new copper that can matter. */
    NEAR = 2000000,    /* Move a via not farther than about this. */
    SPACE = 200000,    /* The least copper between two vias. */
    SPREAD = 8,        /* The most vias from the center to a side of the pad. */
    PLACES = 128
};

/* The vias of the fix. All of them get the size of this one. */
typedef struct {
    CpMeasurePad pad;
    CpBoardRef near[CP_MEASURE_EDITS]; /* Vias that can move. */
    uint32_t near_count;
    int32_t size;
    int32_t drill;
    CpBoardPoint places[PLACES]; /* Free places in the pad, with the nearest to the center first. */
    uint32_t place_count;
} Plan;

/* ---- The vias that can move ----------------------------------------------------------------- */

/* A track of the net ends at the via or goes through it. */
static bool has_track(CpMeasure *m, const CpBoardVia *via)
{
    const CpBoardNet *net = &m->index->nets[via->net];
    const uint32_t first = net->first_item + net->pad_count;
    for (uint32_t i = first; i < first + net->track_count; ++i) {
        const CpBoardRef ref = m->index->net_items[i];
        const CpBoardSegment *track = &m->index->tracks[ref.index];
        cp_geom_shapes_clear(&m->others);
        if (cp_measure_box_has(cp_measure_larger_box(track->box, via->size), via->position)
            && (!cp_measure_shapes(m, ref, track->layer, &m->others)
                || cp_measure_from_pad(&m->others, via->position) <= via->size / 2)) {
            return true;
        }
    }
    return false;
}

static bool is_in_a_pad(const CpMeasure *m, const CpBoardVia *via)
{
    const CpBoardNet *net = &m->index->nets[via->net];
    for (uint32_t i = 0U; i < net->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[net->first_item + i].index;
        if (cp_measure_box_has(m->index->pads[pad].box, via->position)) {
            return true;
        }
    }
    return false;
}

/* ---- The connection of a via ---------------------------------------------------------------- */

/* A via can move only if the copper at its old place stays connected. The pieces of copper on
 * all layers are nodes with the numbers first + part, and the other vias and plated pads join
 * them. */
typedef struct {
    const CpGeomNet *net;
    uint32_t first[CP_GEOM_MAX_LAYERS];
    CpBoardRef via;
} Pieces;

/* A via that moves joins nothing at its old place. */
static bool is_moved(const Plan *plan, const Pieces *pieces, CpBoardRef ref)
{
    bool moved = (bool)(ref.kind == CP_BOARD_KIND_VIA && ref.index == pieces->via.index);
    for (uint32_t i = 0U; i < plan->near_count && ref.kind == CP_BOARD_KIND_VIA; ++i) {
        moved = (bool)(moved || plan->near[i].index == ref.index);
    }
    return moved;
}

/* Join the pieces that a link touches. */
static void join_link(CpMeasure *m, const Pieces *pieces, uint32_t link)
{
    const CpGeomNet *net = pieces->net;
    uint32_t *root = m->passages.root;
    uint32_t before = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < net->layer_count; ++i) {
        const int32_t triangle = net->state[link * net->layer_count + i].triangle;
        const int32_t part = triangle >= 0 ? net->layers[i].triangles[triangle].part : 0;
        if (part <= 0) {
            continue;
        }
        const uint32_t node = cp_measure_set_of(root, pieces->first[i] + (uint32_t)part);
        if (before != CP_BOARD_NONE) {
            root[node] = cp_measure_set_of(root, before);
        }
        before = node;
    }
}

/* Join all pieces without the vias that move. Return false if the net is too large. The links
 * have the order of the items of the net. */
static bool join_pieces(CpMeasure *m, const Plan *plan, Pieces *pieces)
{
    const CpBoardNet *record = &m->index->nets[plan->pad.net];
    uint64_t count = 0U;
    uint32_t link = 0U;
    pieces->net = cp_measure_net(m, plan->pad.net);
    if (pieces->net == NULL) {
        return false;
    }
    for (uint32_t i = 0U; i < pieces->net->layer_count; ++i) {
        pieces->first[i] = (uint32_t)count;
        count += (uint64_t)pieces->net->layers[i].piece_count + 1U;
    }
    if (count > (uint64_t)CP_MEASURE_PASS_NODES) {
        return false;
    }
    cp_measure_sets_start(m->passages.root, (uint32_t)count);
    for (uint32_t i = 0U; i < record->item_count && link < pieces->net->link_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        CpGeomLink next;
        if (!cp_geom_board_link(m->index, ref, &next)) {
            continue;
        }
        if (!is_moved(plan, pieces, ref)) {
            join_link(m, pieces, link);
        }
        link++;
    }
    return true;
}

/* The copper of the via on one layer. */
typedef enum {
    ALONE,   /* It touches nothing. */
    COVERED, /* It is completely in filled copper. */
    TOUCHES  /* It can be a part of a connection on this layer. */
} Around;

static Around look_around(const CpGeomMesh *mesh, const CpBoardVia *via, int32_t *part)
{
    const CpGeomShape shape = {&via->position, 1U, via->size / 2, false};
    const double own = atan(1.0) * (double)via->size * (double)via->size;
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    int64_t area = 0;
    if (mesh->triangle_count == 0U) {
        return ALONE;
    }
    if (cp_geom_part_at(mesh, via->position, part) != CP_GEOM_OK) {
        return TOUCHES;
    }
    if (*part <= 0) {
        return ALONE;
    }
    if (cp_geom_edge_distance(mesh, &shape, CP_GEOM_EDGE_ANY, &gap) == CP_GEOM_OK
        && gap.distance > 0) {
        return COVERED;
    }
    return cp_geom_part_area(mesh, *part, &area) == CP_GEOM_OK && (double)area < 1.01 * own
        ? ALONE : TOUCHES;
}

/* All filled copper that the via touches is also connected without it. */
static bool is_free_to_move(CpMeasure *m, const Plan *plan, CpBoardRef ref)
{
    const CpBoardVia *via = &m->index->vias[ref.index];
    Pieces pieces = {.via = ref};
    uint32_t set = CP_BOARD_NONE;
    if (!join_pieces(m, plan, &pieces)) {
        return false;
    }
    for (uint32_t i = 0U; i < pieces.net->layer_count; ++i) {
        int32_t part = 0;
        const Around around = look_around(&pieces.net->layers[i], via, &part);
        if (around == TOUCHES) {
            return false;
        }
        if (around == ALONE) {
            continue;
        }
        const uint32_t next = cp_measure_set_of(m->passages.root,
                                                pieces.first[i] + (uint32_t)part);
        if (set != CP_BOARD_NONE && set != next) {
            return false;
        }
        set = next;
    }
    return true;
}

static void set_size(Plan *plan, const CpBoardVia *via)
{
    if (via->size > plan->size) {
        plan->size = via->size;
        plan->drill = via->drill;
    }
}

/* Without a via beside the pad, a new via has the size of any via of the net. */
static void find_near(CpMeasure *m, Plan *plan)
{
    const CpBoardNet *net = &m->index->nets[plan->pad.net];
    const CpBoardBox box =
        cp_measure_larger_box(m->index->pads[plan->pad.ref.index].box, (int64_t)NEAR);
    const CpBoardVia *any = NULL;
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[net->first_item + i];
        if (ref.kind != CP_BOARD_KIND_VIA
            || m->index->vias[ref.index].type != CP_BOARD_VIA_THROUGH) {
            continue;
        }
        const CpBoardVia *via = &m->index->vias[ref.index];
        any = any == NULL ? via : any;
        if (plan->near_count < (uint32_t)CP_MEASURE_EDITS && !via->locked
            && cp_measure_box_has(box, via->position) && !is_in_a_pad(m, via)
            && !has_track(m, via) && is_free_to_move(m, plan, ref)) {
            plan->near[plan->near_count] = ref;
            plan->near_count++;
            set_size(plan, via);
        }
    }
    if (plan->size == 0 && any != NULL) {
        set_size(plan, any);
    }
}

/* ---- Places in the pad ---------------------------------------------------------------------- */

/* The via is completely in the pad, whose shapes are in CpMeasure.shapes. */
static bool is_free(CpMeasure *m, const Plan *plan, CpBoardPoint at)
{
    const CpGeomShape shape = {&at, 1U, plan->size / 2, false};
    const CpMeasureNew copper = {&shape, {{UINT64_MAX, UINT64_MAX}}, plan->pad.net,
                                 (unsigned)CP_BOARD_KEEPOUT_VIAS};
    for (uint32_t i = 0U; i < m->shapes.shape_count; ++i) {
        int64_t depth = -1;
        if (cp_geom_depth(&m->shapes.shapes[i], at, &depth) == CP_GEOM_OK
            && depth >= plan->size / 2) {
            return cp_measure_room_copper(m, &copper);
        }
    }
    return false;
}

/* How far a place of the grid is from its middle. */
static int64_t far_of(CpBoardPoint by)
{
    return (int64_t)by.x * by.x + (int64_t)by.y * by.y;
}

/* Keep the places in the order of their distance. */
static void add_place(Plan *plan, CpBoardPoint at)
{
    uint32_t place = plan->place_count;
    if (place >= (uint32_t)PLACES) {
        return;
    }
    const int64_t far = far_of(cp_measure_apart(plan->pad.center, at));
    while (place > 0U
           && far_of(cp_measure_apart(plan->pad.center, plan->places[place - 1U])) > far) {
        plan->places[place] = plan->places[place - 1U];
        place--;
    }
    plan->places[place] = at;
    plan->place_count++;
}

/* A grid that turns with the pad. With even, the center of the pad is between four places. */
static void find_places(CpMeasure *m, Plan *plan, int32_t pitch, bool even)
{
    enum { LINE = 2 * SPREAD + 1 };
    const double angle = m->index->pads[plan->pad.ref.index].angle;
    const int32_t shift = even ? pitch / 2 : 0;
    plan->place_count = 0U;
    for (int32_t i = 0; i < (int32_t)LINE * (int32_t)LINE; ++i) {
        const CpBoardPoint by = {(i % (int32_t)LINE - (int32_t)SPREAD) * pitch + shift,
                                 (i / (int32_t)LINE - (int32_t)SPREAD) * pitch + shift};
        const CpBoardPoint at = cp_measure_moved(plan->pad.center, cp_board_rotate(by, angle));
        if (is_free(m, plan, at)) {
            add_place(plan, at);
        }
    }
}

/* ---- The value after the edits -------------------------------------------------------------- */

static void add_new(const CpMeasure *m, CpMeasureHeatVias *vias, CpBoardPoint at)
{
    const uint32_t layers = m->index->copper_count >= (uint32_t)CP_GEOM_MAX_LAYERS
        ? UINT32_MAX : (1U << m->index->copper_count) - 1U;
    if (vias->count < (uint32_t)CP_MEASURE_HEAT_VIAS) {
        const CpMeasureHeatVia via = {{CP_BOARD_KIND_NONE, 0U}, at, layers};
        vias->list[vias->count] = via;
        vias->count++;
    }
}

/* The complete via is in the copper of the area, so it does not make the area larger. */
static bool is_in_area(CpMeasure *m, const Plan *plan, const CpMeasureAreas *areas,
                       uint32_t area, CpBoardPoint at)
{
    const CpGeomShape shape = {&at, 1U, plan->size / 2, false};
    const CpGeomMesh *mesh = cp_measure_mesh(m, areas->net, areas->layer);
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    return (bool)(mesh != NULL && cp_measure_area_at(m, areas, at) == area
                  && cp_geom_edge_distance(mesh, &shape, CP_GEOM_EDGE_ANY, &gap) == CP_GEOM_OK
                  && gap.distance > 0);
}

/* Keep only the places at the largest area that a via at one of them can reach. */
static bool aim(CpMeasure *m, Plan *plan, const CpMeasureHeatVias *old)
{
    CpMeasureHeatVias *all = &m->heat_vias[1];
    CpMeasureContact target;
    *all = *old;
    uint32_t kept = 0U;
    for (uint32_t i = 0U; i < plan->place_count; ++i) {
        add_new(m, all, plan->places[i]);
    }
    if (!cp_measure_contact(m, &plan->pad, all, &target) || !target.found) {
        return false;
    }
    CpMeasureAreas areas = {.net = plan->pad.net, .layer = target.layer,
                            .pin = plan->pad.ref.index, .width = plan->pad.width, .part = target.part};
    if (!cp_measure_areas(m, &areas)) {
        return false;
    }
    for (uint32_t i = 0U; i < plan->place_count; ++i) {
        if (is_in_area(m, plan, &areas, target.area, plan->places[i])) {
            plan->places[kept] = plan->places[i];
            kept++;
        }
    }
    plan->place_count = kept;
    return true;
}

/* ---- The edits ------------------------------------------------------------------------------- */

static bool write_edits(CpMeasure *m, const Plan *plan, uint32_t count)
{
    for (uint32_t i = 0U; i < count; ++i) {
        CpMeasureEdit *edit = &m->fix.edits[i];
        const bool move = (bool)(i < plan->near_count);
        cp_measure_zero(edit, sizeof *edit);
        edit->kind = move ? CP_MEASURE_EDIT_MOVE : CP_MEASURE_EDIT_VIA;
        edit->at = plan->places[i];
        edit->width = plan->size;
        edit->drill = plan->drill;
        const CpBoardText text = move ? m->index->vias[plan->near[i].index].source.uuid
                                      : m->index->nets[plan->pad.net].name;
        char *copy = move ? edit->uuid : edit->net;
        const size_t size = move ? sizeof edit->uuid : sizeof edit->net;
        if (!cp_board_text_copy(m->index, text, copy, size) || copy[0] == '\0') {
            return false;
        }
    }
    m->fix.count = count;
    return true;
}

/* Read the shapes of the pad and everything near it. A measurement uses the same lists. */
static bool read_space(CpMeasure *m, const Plan *plan)
{
    const CpBoardBox box = m->index->pads[plan->pad.ref.index].box;
    cp_geom_shapes_clear(&m->shapes);
    return (bool)(cp_measure_shapes(m, plan->pad.ref, plan->pad.layer, &m->shapes)
                  && cp_measure_room_read(m, cp_measure_larger_box(box, (int64_t)MORE),
                                          CP_BOARD_NONE));
}

/* Find a grid for this number of new vias. */
static bool try_grid(CpMeasure *m, Plan *plan, const CpMeasureHeatVias *old, uint32_t count)
{
    static const int32_t pitches[2] = {1200000, 1000000};
    const int32_t least = plan->size + (int32_t)SPACE;
    for (uint32_t i = 0U; i <= 2U; ++i) {
        const int32_t pitch = i < 2U ? pitches[i] : least;
        /* Four vias are a square, and one or nine have a via in the center. */
        const bool even = ((uint32_t)ceil(sqrt((double)count)) & 1U) == 0U;
        if (pitch < least || !read_space(m, plan)) {
            continue;
        }
        find_places(m, plan, pitch, even);
        if (plan->place_count >= count && aim(m, plan, old) && plan->place_count >= count) {
            return true;
        }
    }
    return false;
}

/* Find places for more vias in the only subject, and the value after this. */
static bool plan_vias(CpMeasure *m, uint32_t wanted, CpMeasureThermal *after)
{
    Plan plan = {.near_count = 0U};
    uint32_t subject = 0U;
    CpMeasureThermal *now = after;
    if (!cp_measure_object_next(m, 1U << CP_OBL_ROLE_SUBJECT, &subject)) {
        return false;
    }
    uint32_t other = subject + 1U;
    if (cp_measure_object_next(m, 1U << CP_OBL_ROLE_SUBJECT, &other)
        || !cp_measure_find_contact(m, true, now) || now->contact.vias >= wanted
        || now->pad.net >= m->index->net_count) {
        return false;
    }
    const uint32_t count = wanted - now->contact.vias;
    plan.pad = now->pad;
    find_near(m, &plan);
    if (count > (uint32_t)CP_MEASURE_EDITS || plan.size == 0
        || !try_grid(m, &plan, &now->vias, count) || !write_edits(m, &plan, count)) {
        return false;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        add_new(m, &after->vias, plan.places[i]);
    }
    return cp_measure_contact(m, &after->pad, &after->vias, &after->contact);
}

void cp_measure_fix_heat(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    CpMeasureThermal after = {.found = false};
    bool found = false;
    if (!limit->has_min || limit->min <= 0) {
        return;
    }
    if (rule == CP_OBL_HEAT_PAD_VIAS
        && limit->min <= (int64_t)CP_MEASURE_HEAT_VIAS * CP_OBL_SCALE) {
        const uint32_t wanted = (uint32_t)((limit->min + CP_OBL_SCALE - 1) / CP_OBL_SCALE);
        found = (bool)(plan_vias(m, wanted, &after) && after.contact.least >= wanted);
        m->fix.predicted = found ? (int64_t)after.contact.vias * CP_OBL_SCALE : 0;
    } else if (rule == CP_OBL_HEAT_PLANE_CONTACT) {
        /* One via is enough to reach a plane. */
        found = plan_vias(m, 1U, &after);
        const CpMeasureRange range = cp_measure_area_value(after.contact.range);
        found = (bool)(found && range.low - range.error >= limit->min);
        m->fix.predicted = range.low;
    } else {
        found = false;
    }
    if (!found) {
        m->fix.count = 0U;
    }
}
