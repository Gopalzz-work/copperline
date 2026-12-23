#include "measure_work.h"
#include <math.h>
#include <string.h>

/* The own ground via of each pad.
 *
 * The rule wants all pairs of a pad and a via on the board in the order of their distance
 * along the copper. A distance needs a search of the shortest way, so this file measures
 * only those that can have an effect: a pair starts with a lower limit, the straight
 * distance of the two boxes. The smallest pair comes first. If it has only the lower limit,
 * it is measured and goes back with its real distance, and the next via of the pad goes in.
 * So the pairs with a real distance come in the correct order.
 *
 * A pad goes into this order only if it is necessary: the pad that was asked for, and before a
 * pad gets a via, each pad whose box is as near to this via. No other pad can get the via before.
 * The search stops when the pad that was asked for has its via, and goes on from there for the
 * next pad.
 *
 * The answer for a pad depends only on the copper near the pads and vias that it met. area is
 * a box around all of this. */

enum {
    /* A way can be shorter than the straight distance by its error. */
    WAY_ERROR = 4 * CP_GEOM_ROUND_ERROR_NM,
    /* Two ways with the same length can differ by a part of the error. The order uses this
     * unit, so that the UUIDs decide between them. */
    UNIT = 2 * CP_GEOM_ROUND_ERROR_NM,
    TURN_LIMIT = 4 * CP_MEASURE_OWN_TURNS,
    HALF = 2,
    /* More than all errors of a distance together. */
    AREA_MORE = 50000,
    /* Values of owners: a via that is in no pad, and the first pad. */
    NO_OWNER = 1,
    FIRST_OWNER = 2
};

/* A pad on a plane needs no via. */
static const uint32_t on_plane = UINT32_MAX;

/* The net of a search, with its first link in the store of all links. */
typedef struct {
    const CpMeasureGround *ground;
    uint32_t net;
    uint32_t first_link;
} Search;

static CpBoardRef pad_ref(const CpMeasure *m, uint32_t net, uint32_t pad)
{
    return m->index->net_items[m->index->nets[net].first_item + pad];
}

/* ---- The order --------------------------------------------------------------------- */

/* The order of two UUIDs: less than 0 if the first one is smaller. */
static int uuid_order(const CpMeasure *m, CpBoardRef one, CpBoardRef two)
{
    char texts[2][CP_OBL_UUID_CAP] = {"", ""};
    const CpBoardRef refs[2] = {one, two};
    for (uint32_t i = 0U; i < 2U; ++i) {
        CpBoardFacts facts;
        if (cp_board_facts(m->index, refs[i], &facts)) {
            (void)cp_board_text_copy(m->index, facts.source->uuid, texts[i], sizeof texts[i]);
        }
    }
    return strcmp(texts[0], texts[1]);
}

/* A lower limit comes before a real distance that is the same, because it can become one. */
static bool is_before(const CpMeasure *m, uint32_t net, const CpMeasureOwnTurn *one,
                      const CpMeasureOwnTurn *two)
{
    if (one->distance / UNIT != two->distance / UNIT) {
        return (bool)(one->distance / UNIT < two->distance / UNIT);
    }
    if (one->known != two->known) {
        return (bool)!one->known;
    }
    const uint32_t pads[2] = {m->own.starts[one->start].pad, m->own.starts[two->start].pad};
    int order = pads[0] != pads[1]
        ? uuid_order(m, pad_ref(m, net, pads[0]), pad_ref(m, net, pads[1])) : 0;
    if (order == 0 && one->link != two->link) {
        order = uuid_order(m, m->planes.refs[one->link], m->planes.refs[two->link]);
    }
    return (bool)(order < 0);
}

static bool add_turn(CpMeasure *m, uint32_t net, const CpMeasureOwnTurn *turn)
{
    CpMeasureOwn *own = &m->own;
    uint32_t at = own->turn_count;
    if (at >= (uint32_t)CP_MEASURE_OWN_TURNS) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    own->turn_count++;
    own->waiting[own->starts[turn->start].pad]++;
    while (at > 0U && is_before(m, net, turn, &own->turns[(at - 1U) / (uint32_t)HALF])) {
        own->turns[at] = own->turns[(at - 1U) / (uint32_t)HALF];
        at = (at - 1U) / (uint32_t)HALF;
    }
    own->turns[at] = *turn;
    return true;
}

/* Take the first pair away. */
static CpMeasureOwnTurn take_turn(CpMeasure *m, uint32_t net)
{
    CpMeasureOwn *own = &m->own;
    const CpMeasureOwnTurn first = own->turns[0];
    uint32_t at = 0U;
    own->turn_count--;
    own->waiting[own->starts[first.start].pad]--;
    const CpMeasureOwnTurn last = own->turns[own->turn_count];
    for (uint32_t next = 1U; next < own->turn_count; next = (uint32_t)HALF * at + 1U) {
        if (next + 1U < own->turn_count
            && is_before(m, net, &own->turns[next + 1U], &own->turns[next])) {
            next++;
        }
        if (!is_before(m, net, &own->turns[next], &last)) {
            break;
        }
        own->turns[at] = own->turns[next];
        at = next;
    }
    own->turns[at] = last;
    return first;
}

/* ---- The pads and vias of a net ---------------------------------------------------- */

static CpBoardBox pad_box(const CpMeasure *m, uint32_t net, uint32_t pad)
{
    return m->index->pads[pad_ref(m, net, pad).index].box;
}

static CpBoardBox link_box(const CpMeasure *m, const Search *search, uint32_t link)
{
    return m->link_boxes[search->first_link + link];
}

/* The place of the via or pad of a link in the list of the net. The pads are first. */
static uint32_t link_item(const CpMeasure *m, const Search *search, uint32_t link)
{
    return m->link_items[search->first_link + link];
}

/* The middle of the via is in the copper of the pad. */
static bool is_in_pad(CpMeasure *m, CpBoardRef pad, const CpGeomLink *link)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->index->copper_count; ++i) {
        found = (bool)((link->layers & (1U << i)) != 0U
                       && cp_measure_depth_in(m, pad, (CpBoardLayer)i, link->at) >= 0);
    }
    return found;
}

/* A via in a pad belongs to the part of this pad, and a hole to its own part. The result is the
 * pad + FIRST_OWNER, or NO_OWNER. */
static uint32_t owner_of(CpMeasure *m, const Search *search, uint32_t link)
{
    CpMeasureOwn *own = &m->own;
    const CpGeomLink *hole = &search->ground->net->links[link];
    if (own->owners[link] != 0U) {
        return own->owners[link];
    }
    own->owners[link] = (uint32_t)NO_OWNER;
    if (link_item(m, search, link) < own->pad_count) {
        own->owners[link] = link_item(m, search, link) + (uint32_t)FIRST_OWNER;
        return own->owners[link];
    }
    for (uint32_t i = 0U; i < own->pad_count; ++i) {
        if (cp_measure_box_has(pad_box(m, search->net, i), hole->at)
            && is_in_pad(m, pad_ref(m, search->net, i), hole)) {
            own->owners[link] = i + (uint32_t)FIRST_OWNER;
            break;
        }
    }
    return own->owners[link];
}

static uint32_t part_of(const CpMeasure *m, uint32_t net, uint32_t pad)
{
    return m->index->pads[pad_ref(m, net, pad).index].footprint;
}

/* The pad can use this via: the via is on the same copper, reaches a plane on another layer,
 * and is in no pad of another part. */
static bool is_useful(CpMeasure *m, const Search *search, const CpMeasureOwnStart *from,
                      uint32_t link)
{
    const CpGeomLink *hole = &search->ground->net->links[link];
    const CpMeasureItem item = {link_item(m, search, link), from->layer, hole->at};
    if ((search->ground->reach[link] & ~(1U << from->layer)) == 0U
        || (hole->layers & (1U << from->layer)) == 0U
        || cp_measure_item_piece(m, search->net, &item) != from->part) {
        return false;
    }
    const uint32_t owner = owner_of(m, search, link);
    return (bool)(owner == (uint32_t)NO_OWNER
                  || part_of(m, search->net, owner - (uint32_t)FIRST_OWNER)
                      == part_of(m, search->net, from->pad));
}

/* Add the nearest useful via after this one. */
static bool add_next(CpMeasure *m, const Search *search, const CpMeasureOwnTurn *last)
{
    const CpMeasureOwnStart *from = &m->own.starts[last->start];
    const CpBoardBox box = pad_box(m, search->net, from->pad);
    CpMeasureOwnTurn best = {INT64_MAX, 0, last->start, 0U, false};
    for (uint32_t i = 0U; i < search->ground->net->link_count; ++i) {
        const double gap = cp_measure_box_gap(box, link_box(m, search, i)) - (double)WAY_ERROR;
        const int64_t distance = gap > 0.0 ? (int64_t)gap : 0;
        const bool later = (bool)(distance > last->distance
                                  || (distance == last->distance && i > last->link));
        if (later && distance < best.distance && is_useful(m, search, from, i)) {
            best.distance = distance;
            best.link = i;
        }
    }
    return (bool)(best.distance == INT64_MAX || add_turn(m, search->net, &best));
}

/* The pad is on the main area of the only ground plane, or its own hole reaches a plane. */
static bool is_on_plane(CpMeasure *m, const Search *search, uint32_t pad, const CpGeomPort *port)
{
    bool found = (bool)(search->ground->planes == 1U << port->layer
                        && cp_measure_on_main_area(m, search->net, port->at,
                                                   (CpBoardLayer)port->layer));
    for (uint32_t i = 0U; !found && i < search->ground->net->link_count; ++i) {
        found = (bool)(link_item(m, search, i) == pad && search->ground->reach[i] != 0U);
    }
    return found;
}

/* Add the layers of one pad, each with its nearest via. */
static bool add_pad(CpMeasure *m, const Search *search, uint32_t pad)
{
    CpGeomPort ports[CP_GEOM_MAX_LAYERS];
    CpMeasureOwn *own = &m->own;
    uint32_t count = 0U;
    const CpGeomStatus status = cp_geom_board_ports(m->index, pad_ref(m, search->net, pad),
                                                    &m->others, ports,
                                                    (uint32_t)CP_GEOM_MAX_LAYERS, &count);
    if (status != CP_GEOM_OK || count > (uint32_t)CP_MEASURE_OWN_STARTS - own->start_count) {
        cp_measure_geom_failed(m, status != CP_GEOM_OK ? status : CP_GEOM_FULL);
        return false;
    }
    own->active[pad] = 1U;
    own->areas[pad] = pad_box(m, search->net, pad);
    for (uint32_t i = 0U; i < count; ++i) {
        if (is_on_plane(m, search, pad, &ports[i])) {
            own->links[pad] = on_plane;
            return true;
        }
    }
    for (uint32_t i = 0U; i < count; ++i) {
        CpMeasureOwnStart start = {pad, (CpBoardLayer)ports[i].layer, 0};
        const CpMeasureOwnTurn first = {-1, 0, own->start_count, 0U, false};
        const CpMeasureItem item = {pad, start.layer, ports[i].at};
        start.part = cp_measure_item_piece(m, search->net, &item);
        if (start.part == 0) {
            continue;
        }
        own->starts[own->start_count] = start;
        own->start_count++;
        if (!add_next(m, search, &first)) {
            return false;
        }
    }
    return true;
}

/* ---- The pairs ----------------------------------------------------------------------- */

static void grow(CpBoardBox *area, CpBoardBox box)
{
    area->min.x = box.min.x < area->min.x ? box.min.x : area->min.x;
    area->min.y = box.min.y < area->min.y ? box.min.y : area->min.y;
    area->max.x = box.max.x > area->max.x ? box.max.x : area->max.x;
    area->max.y = box.max.y > area->max.y ? box.max.y : area->max.y;
}

/* Add all pads that can be as near to the via. more is true if there was a new one. */
static bool add_rivals(CpMeasure *m, const Search *search, const CpMeasureOwnTurn *turn,
                       bool *more)
{
    const CpBoardBox via = link_box(m, search, turn->link);
    *more = false;
    for (uint32_t i = 0U; i < m->own.pad_count; ++i) {
        if (m->own.active[i] != 0U
            || !cp_measure_boxes_near(pad_box(m, search->net, i), via,
                                      turn->distance + (int64_t)AREA_MORE)) {
            continue;
        }
        *more = true;
        if (!add_pad(m, search, i)) {
            return false;
        }
    }
    return true;
}

/* The pad gets this via. A pad with another via was possibly nearer, so its area counts too. */
static void set_via(CpMeasure *m, const Search *search, const CpMeasureOwnTurn *turn)
{
    CpMeasureOwn *own = &m->own;
    const CpMeasureOwnStart *start = &own->starts[turn->start];
    const CpBoardBox via = link_box(m, search, turn->link);
    const int64_t distance = turn->distance > 0 ? turn->distance : 0;
    const int64_t more = distance + (int64_t)AREA_MORE;
    CpBoardBox *area = &own->areas[start->pad];
    own->takers[turn->link] = start->pad + 1U;
    own->links[start->pad] = turn->link + 1U;
    own->distance[start->pad] = distance;
    own->error[start->pad] = turn->error;
    own->layer[start->pad] = start->layer;
    grow(area, cp_measure_larger_box(pad_box(m, search->net, start->pad), more));
    grow(area, cp_measure_larger_box(via, more));
    for (uint32_t i = 0U; i < own->pad_count; ++i) {
        if (own->links[i] != 0U && own->links[i] != on_plane
            && cp_measure_boxes_near(pad_box(m, search->net, i), via, more)) {
            grow(area, own->areas[i]);
        }
    }
}

/* Give a pair with a lower limit its real distance. */
static bool measure_turn(CpMeasure *m, const Search *search, CpMeasureOwnTurn *turn)
{
    const CpMeasureOwnStart *start = &m->own.starts[turn->start];
    CpMeasureWay way = {.found = false};
    if (!cp_measure_layer_way(m, pad_ref(m, search->net, start->pad),
                              search->ground->refs[turn->link], start->layer, &way)) {
        return false;
    }
    turn->known = true;
    /* A via in this pad comes before one that only touches it. */
    turn->distance = owner_of(m, search, turn->link) == start->pad + (uint32_t)FIRST_OWNER
        ? -(int64_t)UNIT : way.length;
    turn->error = way.error;
    return (bool)(!way.found || add_turn(m, search->net, turn));
}

/* Look at the first pair. */
static bool look(CpMeasure *m, const Search *search)
{
    CpMeasureOwn *own = &m->own;
    CpMeasureOwnTurn turn = take_turn(m, search->net);
    const uint32_t pad = own->starts[turn.start].pad;
    if (own->links[pad] != 0U) {
        return true;
    }
    if (!turn.known && !add_next(m, search, &turn)) {
        return false;
    }
    if (own->takers[turn.link] != 0U) {
        grow(&own->areas[pad], own->areas[own->takers[turn.link] - 1U]);
        return true;
    }
    if (!turn.known) {
        return measure_turn(m, search, &turn);
    }
    bool more = false;
    if (!add_rivals(m, search, &turn, &more)) {
        return false;
    }
    if (more) {
        return add_turn(m, search->net, &turn);
    }
    set_via(m, search, &turn);
    return true;
}

/* ---- One net ------------------------------------------------------------------------- */

/* Start a net that is new or has changed. */
static bool open_net(CpMeasure *m, Search *search, CpMeasureGround *ground)
{
    CpMeasureOwn *own = &m->own;
    if (!cp_measure_ground_planes(m, search->net, ground)) {
        return false;
    }
    search->ground = ground;
    search->first_link = m->coppers[m->copper_of[search->net] - 1U].first_link;
    if (own->text != 0U && own->text == m->planes.text && own->name == m->planes.name
        && own->layers == m->planes.layers) {
        return true;
    }
    own->text = 0U;
    own->pad_count = m->index->nets[search->net].pad_count;
    if (own->pad_count > (uint32_t)CP_MEASURE_OWN_PADS) {
        cp_measure_geom_failed(m, CP_GEOM_FULL);
        return false;
    }
    own->start_count = 0U;
    own->turn_count = 0U;
    cp_measure_zero(own->active, own->pad_count * sizeof own->active[0]);
    cp_measure_zero(own->waiting, own->pad_count * sizeof own->waiting[0]);
    cp_measure_zero(own->links, own->pad_count * sizeof own->links[0]);
    cp_measure_zero(own->owners, ground->net->link_count * sizeof own->owners[0]);
    cp_measure_zero(own->takers, ground->net->link_count * sizeof own->takers[0]);
    own->text = m->planes.text;
    own->name = m->planes.name;
    own->layers = m->planes.layers;
    return true;
}

/* The place of a pad in the list of its net. */
static uint32_t place_of(const CpMeasure *m, uint32_t net, uint32_t pad)
{
    for (uint32_t i = 0U; i < m->index->nets[net].pad_count; ++i) {
        if (pad_ref(m, net, i).index == pad) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

/* Look at the pairs until the pad has its via, or has no pair. */
static bool find_via(CpMeasure *m, const Search *search, uint32_t place)
{
    const CpMeasureOwn *own = &m->own;
    if (own->active[place] == 0U && !add_pad(m, search, place)) {
        return false;
    }
    for (uint32_t i = 0U; own->links[place] == 0U && own->waiting[place] > 0U; ++i) {
        if (i >= (uint32_t)TURN_LIMIT) {
            cp_measure_geom_failed(m, CP_GEOM_FULL);
            return false;
        }
        if (!look(m, search)) {
            return false;
        }
    }
    return true;
}

bool cp_measure_own_via(CpMeasure *m, uint32_t pad, CpMeasureOwnVia *result)
{
    const CpMeasureOwnVia none = {
        false, {CP_BOARD_KIND_NONE, 0U}, (CpBoardLayer)CP_BOARD_NO_LAYER, 0, 0};
    CpMeasureOwn *own = &m->own;
    Search search = {NULL, m->index->pads[pad].net, 0U};
    CpMeasureGround ground;
    *result = none;
    if (search.net == CP_BOARD_NONE || !open_net(m, &search, &ground)) {
        return (bool)(search.net == CP_BOARD_NONE);
    }
    const uint32_t place = place_of(m, search.net, pad);
    if (place == CP_BOARD_NONE) {
        return true;
    }
    const bool alone = m->alone;
    m->alone = true;
    const bool good = find_via(m, &search, place);
    m->alone = alone;
    if (!good) {
        own->text = 0U;
        cp_measure_reads_net(m, search.net);
        return false;
    }
    result->found = (bool)(own->links[place] != 0U);
    if (!result->found) {
        cp_measure_reads_net(m, search.net);
        return true;
    }
    cp_measure_reads_area(m, cp_measure_layer_set(cp_measure_all_layers(m)), own->areas[place]);
    if (own->links[place] != on_plane) {
        result->via = search.ground->refs[own->links[place] - 1U];
        result->layer = own->layer[place];
        result->distance = own->distance[place];
        result->error = own->error[place];
    }
    return true;
}

/* ---- The nearest via ------------------------------------------------------------------- */

bool cp_measure_near_start(CpMeasure *m, uint32_t pad, CpMeasureNear *near)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    const CpBoardPad *record = &m->index->pads[pad];
    const CpMeasureNear start = {record->net, near->layer, near->plane, 0, record->box, -1, 0U};
    const CpBoardLayer layer = near->layer;
    CpGeomPort ports[CP_GEOM_MAX_LAYERS];
    uint32_t count = 0U;
    *near = start;
    cp_measure_reads_layer(m, record->net, layer);
    CpMeasureItem item = {place_of(m, record->net, pad), layer, {0, 0}};
    const CpGeomStatus status = cp_geom_board_ports(m->index, ref, &m->others, ports,
                                                    (uint32_t)CP_GEOM_MAX_LAYERS, &count);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
    }
    for (uint32_t i = 0U; status == CP_GEOM_OK && item.place != CP_BOARD_NONE && i < count; ++i) {
        if (ports[i].layer == layer) {
            item.at = ports[i].at;
            near->part = cp_measure_item_piece(m, record->net, &item);
        }
    }
    return (bool)(status == CP_GEOM_OK);
}

bool cp_measure_near_next(CpMeasure *m, const CpGeomNet *geom, CpMeasureNear *near)
{
    const uint32_t first = m->coppers[m->copper_of[near->net] - 1U].first_link;
    const uint32_t bit = 1U << near->layer;
    CpMeasureNear best = *near;
    best.distance = INT64_MAX;
    for (uint32_t i = 0U; near->part != 0 && i < geom->link_count; ++i) {
        const CpMeasureItem item = {m->link_items[first + i], near->layer, geom->links[i].at};
        const double gap = cp_measure_box_gap(near->from, m->link_boxes[first + i])
            - (double)WAY_ERROR;
        const int64_t distance = gap > 0.0 ? (int64_t)gap : 0;
        const bool later = (bool)(distance > near->distance
                                  || (distance == near->distance && i > near->link));
        if (later && distance < best.distance && (geom->links[i].layers & bit) != 0U
            && (!near->plane || (m->planes.reach[i] & ~bit) != 0U)
            && cp_measure_item_piece(m, near->net, &item) == near->part) {
            best.distance = distance;
            best.link = i;
        }
    }
    *near = best;
    return (bool)(best.distance < INT64_MAX);
}

/* The answer depends on the copper of the layer as far as the via that was found. */
void cp_measure_near_reads(CpMeasure *m, const CpMeasureNear *near, const CpMeasureOwnVia *found)
{
    if (found->found) {
        cp_measure_reads_area(m, cp_measure_layer_set(1U << near->layer),
                              cp_measure_larger_box(near->from,
                                                    found->distance + (int64_t)AREA_MORE));
    } else {
        cp_measure_reads_layer(m, near->net, near->layer);
    }
}

/* Look at the vias of one layer until each other one is farther in a straight line. */
static bool near_on_layer(CpMeasure *m, uint32_t pad, CpMeasureNear near, CpMeasureOwnVia *result)
{
    const CpBoardRef from = {CP_BOARD_KIND_PAD, pad};
    const CpGeomNet *geom = cp_measure_plane_net(m, m->index->pads[pad].net,
                                                 cp_measure_layer_set(0U));
    if (geom == NULL || !cp_measure_near_start(m, pad, &near)) {
        return false;
    }
    const uint32_t count = geom->link_count;
    for (uint32_t i = 0U; i < count && cp_measure_near_next(m, geom, &near); ++i) {
        const CpBoardRef to = cp_measure_link_ref(m, near.net, near.link);
        CpMeasureWay way;
        if (result->found && near.distance >= result->distance) {
            break;
        }
        if (!cp_measure_layer_way(m, from, to, near.layer, &way)) {
            return false;
        }
        if (way.found && (!result->found || way.length < result->distance)) {
            const CpMeasureOwnVia next = {true, to, near.layer, way.length, way.error};
            *result = next;
        }
    }
    return true;
}

static bool near_on_layers(CpMeasure *m, uint32_t pad, CpMeasureOwnVia *near)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const CpMeasureNear start = {.layer = (CpBoardLayer)i, .plane = false};
        if (cp_board_copper_at(m->index, ref, start.layer) != NULL
            && !near_on_layer(m, pad, start, near)) {
            return false;
        }
    }
    return true;
}

bool cp_measure_near_via(CpMeasure *m, uint32_t pad, CpMeasureOwnVia *near)
{
    const CpMeasureOwnVia none = {
        false, {CP_BOARD_KIND_NONE, 0U}, (CpBoardLayer)CP_BOARD_NO_LAYER, 0, 0};
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    const uint32_t net = m->index->pads[pad].net;
    const bool alone = m->alone;
    CpGeomLink own;
    *near = none;
    if (net == CP_BOARD_NONE) {
        return true;
    }
    if (cp_geom_board_link(m->index, ref, &own)) {
        near->found = true;
        return true;
    }
    m->alone = true;
    const bool good = near_on_layers(m, pad, near);
    m->alone = alone;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        const CpMeasureNear search = {.net = net, .layer = (CpBoardLayer)i,
                                      .from = m->index->pads[pad].box};
        if (cp_board_copper_at(m->index, ref, (CpBoardLayer)i) != NULL) {
            cp_measure_near_reads(m, &search, near);
        }
    }
    return good;
}
