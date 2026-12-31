#include "route_move_inner.h"

/* Zones and the copper of the router.
 *
 * The check of route_board.h counts the pads, tracks and vias of a net, but not its zones. A zone that only
 * own copper connects to its net would be alone after a move, and KiCad reports that only as a warning. The
 * filled copper is no proof: it can be old, or not there. So a net with own copper at one of its zones
 * stays. The outline counts as a full area: its holes, and the places that KiCad does not fill, are in it.
 *
 * New copper of another net cuts a zone at its clearance. KiCad does that when it fills the zone again,
 * and the check cannot say which copper is left. So the plan names the net of the zone. */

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
        && cp_geom_distance(&area, &piece->shape, &gap) == CP_GEOM_OK && gap.distance > 0;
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

/* The distance that KiCad can keep between this copper and the filled copper of the zone. */
static int32_t distance_to(const CpRoutePlan *plan, const CpBoardZone *zone, const CpRouteNew *copper)
{
    const CpRouteBoard *work = &plan->work;
    const int32_t clearance = larger(zone->clearance, larger(cp_route_net_clearance(work, zone->net),
                                                             cp_route_net_clearance(work, copper->net)));
    return copper->drill > 0 ? larger(clearance, work->job.hole_clearance) : clearance;
}

/* Can new copper of the plan cut the zone? */
static bool is_cut(CpRoutePlan *plan, const CpBoardZone *zone)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < plan->now.count; ++i) {
        const CpRouteNew *copper = &plan->now.copper[i].copper;
        const bool via = (bool)(copper->drill > 0);
        const CpGeomShape shape = {copper->points, via ? 1U : 2U, half(copper->size) + (int32_t)TOUCH_NM
                                       + distance_to(plan, zone, copper), false};
        found = (bool)(copper->net != zone->net
                       && is_at_zone(plan, zone, &shape, via ? cp_route_all_layers(&plan->work)
                                                             : 1U << copper->layer));
    }
    return found;
}

void cp_route_plan_name_cuts(CpRoutePlan *plan)
{
    const CpBoardIndex *index = plan->source.index;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        plan->cut[i] = false;
    }
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        /* KiCad fills a teardrop with the copper of its track, and the check keeps the distance to it. */
        if (zone->net < index->net_count && !zone->teardrop && !plan->cut[zone->net] && is_cut(plan, zone)) {
            plan->cut[zone->net] = true;
            plan->cut_count++;
        }
    }
}
