#include "route_move_inner.h"

/* Zones and the copper of the router.
 *
 * The check of route_board.h counts the pads, tracks and vias of a net, but not its zones. A zone that only
 * own copper connects to its net would be alone after a move, and KiCad reports that only as a warning. The
 * filled copper is no proof: it can be old, or not there. So a net with own copper at one of its zones
 * stays. The outline counts as a full area: its holes, and the places that KiCad does not fill, are in it.
 *
 * KiCad fills all zones again after the call, and the check cannot say which copper they then have. So the
 * plan names each net with a zone that can lose copper, and no such net is complete:
 *   - New copper of another net cuts a zone at its clearance. New copper can also bring back the unused
 *     copper of a pad or via of its net (remove_unused_layers), which is larger.
 *   - A zone changes when new or removed copper is at it. It also changes when its net has new or removed
 *     copper or another zone that changes: KiCad removes an area without a connection to a pad, and the
 *     connection can be far away. A zone that changes can grow at each place in its outline. It takes the place
 *     of each zone with the same or a lower priority. So the other zone can lose copper, and it changes too.
 *     Here, two zones are at the same place when their boxes touch. That is wide, but safe. */

enum {
    /* As in route_board_contact.c: larger than each error of a shape. */
    TOUCH_NM = 20000,
    /* The largest number of corners of zones that one call compares with copper. After that, all copper
     * counts as copper at the zone. */
    ZONE_STEPS = 67108864
};

typedef struct {
    CpGeomShape shape;
    CpBoardBox box;
} Piece;

/* Does the outline go around the point? KiCad also fills a place that the outline goes around two times.
 * For cp_geom_distance, such a place is outside. */
static bool goes_around(const CpGeomShape *area, CpBoardPoint point)
{
    int64_t turns = 0;
    for (uint32_t i = 0U; i < area->count; ++i) {
        const CpGeomSide side = cp_geom_shape_side(area, i);
        const bool up = (bool)(side.from.y <= point.y && side.to.y > point.y);
        const bool down = (bool)(side.from.y > point.y && side.to.y <= point.y);
        const int64_t left = up || down ? cp_geom_side_of(side, point) : 0;
        turns += up && left > 0 ? 1 : 0;
        turns -= down && left < 0 ? 1 : 0;
    }
    return turns != 0;
}

/* Has this outline or filled copper no point in the piece? If that is not certain, it is not apart. */
static bool is_apart(CpRoutePlan *plan, const CpBoardPolygon *polygon, const Piece *piece)
{
    const CpGeomShape area = {&plan->source.index->points[polygon->first_point], polygon->point_count, 0,
                              true};
    CpGeomGap gap = {0};
    if (!cp_route_boxes_touch(&polygon->box, &piece->box)) {
        return true;
    }
    plan->zone_steps += polygon->point_count;
    return plan->zone_steps <= (uint64_t)ZONE_STEPS
        && cp_geom_distance(&area, &piece->shape, &gap) == CP_GEOM_OK && gap.distance > 0
        && !goes_around(&area, piece->shape.points[0]);
}

/* Is the copper at the zone? shape is the copper, larger by the distance to look for. */
static bool is_at_zone(CpRoutePlan *plan, const CpBoardZone *zone, const CpGeomShape *shape, uint32_t layers)
{
    const CpBoardIndex *index = plan->source.index;
    Piece piece = {*shape, {{0, 0}, {0, 0}}};
    bool apart = (bool)(cp_geom_box(shape, &piece.box) == CP_GEOM_OK);
    for (uint32_t i = 0U; apart && i < zone->outline_count + zone->fill_count; ++i) {
        const CpBoardPolygon *polygon = &index->polygons[zone->first_polygon + i];
        const uint32_t on = i < zone->outline_count ? cp_route_layers(&zone->layers)
            : (polygon->layer < (uint32_t)CP_ROUTE_MAX_LAYERS ? 1U << polygon->layer : 0U);
        apart = (on & layers) == 0U || is_apart(plan, polygon, &piece);
    }
    return !apart;
}

static int32_t half(int32_t size)
{
    return size / 2 + size % 2;
}

/* Is this item of a net own copper at the zone? */
static bool is_own_at(CpRoutePlan *plan, const CpBoardZone *zone, CpBoardRef ref)
{
    const CpBoardIndex *index = plan->source.index;
    const CpRouteOwn *own = plan->source.own;
    if (ref.kind == CP_BOARD_KIND_TRACK && own->tracks[ref.index] != CP_BOARD_NONE) {
        const CpBoardSegment *track = &index->tracks[ref.index];
        const CpBoardPoint points[2] = {track->start, track->end};
        const CpGeomShape shape = {points, 2U, half(track->width) + (int32_t)TOUCH_NM, false};
        return is_at_zone(plan, zone, &shape, 1U << track->layer);
    }
    if (ref.kind == CP_BOARD_KIND_VIA && own->vias[ref.index] != CP_BOARD_NONE) {
        const CpBoardVia *via = &index->vias[ref.index];
        const CpGeomShape shape = {&via->position, 1U, half(via->size) + (int32_t)TOUCH_NM, false};
        return is_at_zone(plan, zone, &shape, cp_route_layers(&via->layers));
    }
    return false;
}

bool cp_route_plan_holds_zone(CpRoutePlan *plan, const CpBoardZone *zone)
{
    const CpBoardIndex *index = plan->source.index;
    bool found = false;
    if (zone->net >= index->net_count || plan->kinds[zone->net] != (uint8_t)CP_ROUTE_OWN_MOVES) {
        return false;
    }
    const CpBoardNet *net = &index->nets[zone->net];
    for (uint32_t i = 0U; !found && i < net->item_count; ++i) {
        found = is_own_at(plan, zone, index->net_items[net->first_item + i]);
    }
    return found;
}

static int32_t larger(int32_t first, int32_t second)
{
    return first > second ? first : second;
}

/* New or removed copper. shape is the copper. It has a hole when it is a via or a pad. */
typedef struct {
    CpGeomShape shape;
    uint32_t net;
    uint32_t layers;
    bool hole;
    bool added;
} Change;

/* A rule area has no copper. KiCad fills a teardrop with the copper of its track, and the check keeps the
 * distance to it. */
static bool is_filled(const CpBoardZone *zone)
{
    return (bool)(!zone->rule_area && !zone->teardrop);
}

/* The distance that KiCad can keep between this copper and the filled copper of the zone. */
static int32_t distance_to(const CpRoutePlan *plan, const CpBoardZone *zone, const Change *change)
{
    const CpRouteBoard *work = &plan->work;
    const int32_t clearance = larger(zone->clearance, larger(cp_route_net_clearance(work, zone->net),
                                                             cp_route_net_clearance(work, change->net)));
    return change->hole ? larger(clearance, work->job.hole_clearance) : clearance;
}

/* Is nothing more to find for this zone? */
static bool is_known(const CpRoutePlan *plan, uint32_t number, bool loses)
{
    const uint32_t net = plan->source.index->zones[number].net;
    return plan->changed[number] && (!loses || net >= plan->source.index->net_count || plan->cut[net]);
}

/* The zone has other copper after the call. When it can lose copper, its net is not complete. */
static void note_zone(CpRoutePlan *plan, uint32_t number, bool loses)
{
    const uint32_t net = plan->source.index->zones[number].net;
    if (!plan->changed[number]) {
        plan->changed[number] = true;
        plan->queue[plan->queue_count] = number;
        plan->queue_count++;
    }
    if (loses && net < plan->source.index->net_count && !plan->cut[net]) {
        plan->cut[net] = true;
        plan->work.nets[net].cut = true;
        plan->cut_count++;
    }
}

/* Compare the copper with each zone. */
static void compare_zones(CpRoutePlan *plan, const Change *change)
{
    const CpBoardIndex *index = plan->source.index;
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        const bool same = (bool)(change->net == zone->net);
        const bool loses = (bool)(change->added && !same);
        CpGeomShape shape = change->shape;
        shape.radius += (int32_t)TOUCH_NM + distance_to(plan, zone, change);
        if (is_filled(zone) && !is_known(plan, i, loses)
            && (same || is_at_zone(plan, zone, &shape, change->layers))) {
            note_zone(plan, i, loses);
        }
    }
}

/* The box of a pad or via whose unused copper KiCad can remove, or NULL. */
static const CpBoardBox *ring_of(const CpBoardIndex *index, CpBoardRef ref)
{
    if (ref.kind == CP_BOARD_KIND_PAD && index->pads[ref.index].unused != CP_BOARD_UNUSED_ALWAYS) {
        return &index->pads[ref.index].box;
    }
    if (ref.kind == CP_BOARD_KIND_VIA && index->vias[ref.index].unused != CP_BOARD_UNUSED_ALWAYS) {
        return &index->vias[ref.index].box;
    }
    return NULL;
}

/* The copper can bring back the unused copper of a pad or via of its net, or take it away. */
static void compare_rings(CpRoutePlan *plan, const Change *change)
{
    const CpBoardIndex *index = plan->source.index;
    const CpBoardNet *net = &index->nets[change->net];
    CpBoardBox box = {{0, 0}, {0, 0}};
    const bool measured = (bool)(cp_geom_box(&change->shape, &box) == CP_GEOM_OK);
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        const CpBoardBox *ring = ring_of(index, index->net_items[net->first_item + i]);
        if (ring != NULL && (!measured || cp_route_boxes_touch(ring, &box))) {
            const CpBoardPoint corners[4] = {ring->min, {ring->max.x, ring->min.y}, ring->max,
                                             {ring->min.x, ring->max.y}};
            const Change back = {{corners, 4U, 0, true}, change->net, change->layers, true, true};
            compare_zones(plan, &back);
        }
    }
}

static void compare_track(CpRoutePlan *plan, const CpBoardSegment *track)
{
    const CpBoardPoint points[2] = {track->start, track->end};
    const Change change = {{points, 2U, half(track->width), false}, track->net, 1U << track->layer, false, false};
    compare_zones(plan, &change);
    compare_rings(plan, &change);
}

static void compare_via(CpRoutePlan *plan, const CpBoardVia *via)
{
    const Change change = {{&via->position, 1U, half(via->size), false}, via->net, cp_route_layers(&via->layers),
                           true, false};
    compare_zones(plan, &change);
    compare_rings(plan, &change);
}

static void compare_new(CpRoutePlan *plan, const CpRouteNew *copper)
{
    const bool via = (bool)(copper->drill > 0);
    const Change change = {{copper->points, via ? 1U : 2U, half(copper->size), false}, copper->net,
                           via ? cp_route_all_layers(&plan->work) : 1U << copper->layer, via, true};
    compare_zones(plan, &change);
    compare_rings(plan, &change);
}

/* Can the first zone take the place of copper of the second one? */
static bool can_take(const CpRoutePlan *plan, const CpBoardZone *first, const CpBoardZone *second)
{
    const CpRouteBoard *work = &plan->work;
    const int32_t zones = larger(first->clearance, second->clearance);
    const int32_t nets = larger(cp_route_net_clearance(work, first->net), cp_route_net_clearance(work, second->net));
    const int64_t margin = (int64_t)larger(zones, nets) + (int64_t)TOUCH_NM;
    return (bool)(first->priority >= second->priority
                  && (cp_route_layers(&first->layers) & cp_route_layers(&second->layers)) != 0U
                  && (int64_t)first->box.min.x - margin <= second->box.max.x
                  && (int64_t)second->box.min.x - margin <= first->box.max.x
                  && (int64_t)first->box.min.y - margin <= second->box.max.y
                  && (int64_t)second->box.min.y - margin <= first->box.max.y);
}

/* This zone changes. Find the others that then change too. */
static void follow_zone(CpRoutePlan *plan, uint32_t first)
{
    const CpBoardIndex *index = plan->source.index;
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        const bool loses = can_take(plan, &index->zones[first], &index->zones[i]);
        const bool same = (bool)(index->zones[i].net == index->zones[first].net);
        if (i != first && is_filled(&index->zones[i]) && (loses || same)) {
            note_zone(plan, i, loses);
        }
    }
}

void cp_route_plan_name_cuts(CpRoutePlan *plan)
{
    const CpBoardIndex *index = plan->source.index;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        plan->cut[i] = false;
        plan->work.nets[i].cut = false;
    }
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        plan->changed[i] = false;
    }
    plan->cut_count = 0U;
    plan->queue_count = 0U;
    for (uint32_t i = 0U; i < plan->now.count; ++i) {
        compare_new(plan, &plan->now.copper[i].copper);
    }
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        if (plan->now.no_tracks[i]) {
            compare_track(plan, &index->tracks[i]);
        }
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        if (plan->now.no_vias[i]) {
            compare_via(plan, &index->vias[i]);
        }
    }
    /* Each zone is in the queue at most one time. */
    for (uint32_t i = 0U; i < plan->queue_count; ++i) {
        follow_zone(plan, plan->queue[i]);
    }
}
