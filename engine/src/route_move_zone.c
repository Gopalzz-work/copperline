#include "route_move_inner.h"

#include <string.h>
#include "board_lex.h"
#include "board_number.h"

/* Zones and the copper of the router.
 *
 * The check of route_board.h counts the pads, tracks and vias of a net, but not its zones. A zone that only
 * own copper connects to its net would be alone after a move, and KiCad reports that only as a warning. The
 * filled copper is no proof: it can be old, or not there. So a net with own copper at one of its zones
 * stays. The outline counts as a full area: its holes, and the places that KiCad does not fill, are in it.
 *
 * KiCad fills all zones again after the call, and the check cannot say which copper they then have. So the
 * plan names each net with a zone that can lose copper, and no such net is complete. This is an upper bound,
 * and not the rule of KiCad. It has one distance for the complete board (find_margin), and this copper:
 *   - each new track and via, and each own track and via that goes away,
 *   - at each pad and via of the nets with other copper, the copper that KiCad can remove
 *     (remove_unused_layers), on all its layers,
 *   - each zone that changes. Its complete box counts.
 * A zone changes when such copper is nearer than the distance, or when its net has other copper. KiCad removes
 * an area without a connection to a pad, and that connection can be far away.
 * A zone can lose copper when such copper is nearer than the distance. There are two exceptions:
 *   - A new track of the net of the zone. KiCad keeps no distance between them, but a custom rule
 *     (physical_clearance) can have one. This is also not true for a via: in a zone with a hatch, KiCad makes
 *     a thermal gap around it.
 *   - Another zone with a lower priority. KiCad never cuts a zone for it. */

enum {
    /* As in route_board_contact.c: larger than each error of a shape. */
    TOUCH_NM = 20000,
    /* The largest number of corners of zones that one call compares with copper. After that, all copper
     * counts as copper at the zone. */
    ZONE_STEPS = 67108864,
    /* The thermal gap of a zone without a value in the file. */
    THERMAL_GAP_NM = 500000,
    /* KiCad makes lines from a curve for the copper, for its distance, and for the corners of that. Each
     * time, they can be outside of the curve by max_error. */
    CURVES = 3,
    /* A larger distance counts as all of the board. So the radius of a shape stays in its type. */
    MOST_MARGIN_NM = 1000000000,
    /* The margin is not known, so all copper on the layer of a zone counts. */
    NO_MARGIN = -1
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

/* A rule area has no copper. KiCad fills a teardrop with the copper of its track, and the check keeps the
 * distance to it. */
static bool is_filled(const CpBoardZone *zone)
{
    return (bool)(!zone->rule_area && !zone->teardrop);
}

/* ---- The margin ---------------------------------------------------------------- */

/* The values of the file that the index does not have. known is false when one of them has no length. */
typedef struct {
    int32_t thermal_gap;
    int32_t radius;
    bool known;
} ZoneFacts;

static bool is_word(const char *text, const CpBoardToken *token, const char *word)
{
    const size_t length = strlen(word);
    return token->kind == CP_BOARD_SYMBOL && token->len == length && memcmp(&text[token->start], word, length) == 0;
}

/* Take the lists (thermal_gap X) and (radius X) of a zone or pad. True when it has a thermal gap. */
static bool read_facts(const CpBoardIndex *index, const CpBoardSource *source, ZoneFacts *facts)
{
    const char *text = &index->text[source->start];
    CpBoardToken name = {CP_BOARD_END, 0U, 0U, 0U, 0U};
    CpBoardToken token = name;
    CpBoardLexer lexer;
    bool found = false;
    cp_board_lex_init(&lexer, text, (size_t)source->end - source->start);
    cp_board_lex_next(&lexer, &token);
    /* Each pass reads one token of the text. */
    while (token.kind != CP_BOARD_END && token.kind != CP_BOARD_BAD) {
        const bool gap = is_word(text, &name, "thermal_gap");
        if (gap || is_word(text, &name, "radius")) {
            int32_t *most = gap ? &facts->thermal_gap : &facts->radius;
            int32_t value = 0;
            facts->known = facts->known && token.kind == CP_BOARD_NUMBER
                && cp_board_length_nm(&text[token.start], token.len, &value);
            *most = larger(*most, value);
            found = found || gap;
        }
        name = token;
        cp_board_lex_next(&lexer, &token);
    }
    facts->known = facts->known && token.kind == CP_BOARD_END;
    return found;
}

/* One distance for the complete board: no copper that is farther from a zone can change its filling.
 *
 * KiCad 10 makes the filling from the outline of the zone and the copper around it. Between the two it keeps
 * the largest of these values: the clearance of the board, of a net class, of a zone, and of a pad or its
 * footprint, the clearance of a hole, and the thermal gap of a zone or pad. All of them are in the first sum
 * below, as the largest value of the board. So no pair of objects has a larger one. Then KiCad can go farther by
 * the error of its curves, and by the radius of the corners of the two zones, when the project permits corners
 * outside of the outline. It removes parts that are thinner than the minimum width, but only where the
 * outline or the copper already is at the part. The minimum width is in the sum all the same, as in the test
 * of KiCad for two zones (ZONE_FILLER::zoneKnockoutMayInteract).
 *
 * The distance to the edge of the board is not in the sum: the edge and the slots without plating do not
 * change. Custom rules can have each value, and the engine does not read them here. Then there is no margin. */
static void find_margin(CpRoutePlan *plan)
{
    const CpBoardIndex *index = plan->source.index;
    const CpRouteBoard *work = &plan->work;
    ZoneFacts facts = {0, 0, plan->source.rules->custom == CP_DSN_CUSTOM_NONE};
    int32_t space = work->job.hole_clearance;
    int32_t width = 0;
    for (uint32_t i = 0U; i <= index->net_count; ++i) {
        space = larger(space, work->nets[i].clearance);
    }
    for (uint32_t i = 0U; i < index->counts.pads; ++i) {
        space = larger(space, plan->board.pad_clearances[i]);
        (void)read_facts(index, &index->pads[i].source, &facts);
    }
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        space = larger(space, index->zones[i].clearance);
        width = larger(width, index->zones[i].min_thickness);
        if (!read_facts(index, &index->zones[i].source, &facts)) {
            facts.thermal_gap = larger(facts.thermal_gap, (int32_t)THERMAL_GAP_NM);
        }
    }
    const int64_t margin = (int64_t)larger(space, facts.thermal_gap) + width + 2 * (int64_t)facts.radius
        + (int64_t)CURVES * plan->board.curve_error + (int64_t)TOUCH_NM;
    plan->margin = facts.known && margin <= (int64_t)MOST_MARGIN_NM ? (int32_t)margin : (int32_t)NO_MARGIN;
}

/* ---- The zones that can lose copper --------------------------------------------- */

/* Copper that is not the same after the call. */
typedef struct {
    CpGeomShape shape;
    uint32_t net;
    uint32_t layers;
    /* A new track, which cuts no zone of its net without custom rules. */
    bool joins;
} Change;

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

/* Is nothing more to find for this zone? */
static bool is_known(const CpRoutePlan *plan, uint32_t number, bool loses)
{
    const uint32_t net = plan->source.index->zones[number].net;
    return plan->changed[number] && (!loses || net >= plan->source.index->net_count || plan->cut[net]);
}

/* Is the copper nearer to the zone than the margin? */
static bool is_near(CpRoutePlan *plan, const CpBoardZone *zone, const Change *change)
{
    CpGeomShape shape = change->shape;
    if ((cp_route_layers(&zone->layers) & change->layers) == 0U) {
        return false;
    }
    if (plan->margin == (int32_t)NO_MARGIN) {
        return true;
    }
    shape.radius += plan->margin;
    return is_at_zone(plan, zone, &shape, change->layers);
}

/* Compare the copper with each zone. */
static void compare_zones(CpRoutePlan *plan, const Change *change)
{
    const CpBoardIndex *index = plan->source.index;
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        const CpBoardZone *zone = &index->zones[i];
        const bool loses = (bool)(!change->joins || change->net != zone->net || plan->margin == (int32_t)NO_MARGIN);
        if (is_filled(zone) && !is_known(plan, i, loses) && is_near(plan, zone, change)) {
            note_zone(plan, i, loses);
        }
    }
}

/* The copper of a pad or via that KiCad can bring back or remove: its box, on all its layers. */
static void compare_ring(CpRoutePlan *plan, CpBoardRef ref)
{
    const CpBoardIndex *index = plan->source.index;
    const bool pad = (bool)(ref.kind == CP_BOARD_KIND_PAD);
    if (!pad && ref.kind != CP_BOARD_KIND_VIA) {
        return;
    }
    const CpBoardUnused unused = pad ? index->pads[ref.index].unused : index->vias[ref.index].unused;
    const CpBoardBox *box = pad ? &index->pads[ref.index].box : &index->vias[ref.index].box;
    const CpBoardLayerSet *layers = pad ? &index->pads[ref.index].layers : &index->vias[ref.index].layers;
    if (unused != CP_BOARD_UNUSED_ALWAYS) {
        const CpBoardPoint corners[4] = {box->min, {box->max.x, box->min.y}, box->max, {box->min.x, box->max.y}};
        const Change change = {{corners, 4U, 0, true}, pad ? index->pads[ref.index].net : index->vias[ref.index].net,
                               cp_route_layers(layers) & cp_route_all_layers(&plan->work), false};
        compare_zones(plan, &change);
    }
}

/* The net has other copper. So each of its zones can change, and the copper of its pads and vias too. */
static void touch_net(CpRoutePlan *plan, uint32_t net)
{
    const CpBoardIndex *index = plan->source.index;
    if (net >= index->net_count || plan->touched[net]) {
        return;
    }
    plan->touched[net] = true;
    for (uint32_t i = 0U; i < index->nets[net].item_count; ++i) {
        const CpBoardRef ref = index->net_items[index->nets[net].first_item + i];
        if (ref.kind == CP_BOARD_KIND_ZONE && is_filled(&index->zones[ref.index])) {
            note_zone(plan, ref.index, false);
        }
        compare_ring(plan, ref);
    }
}

static void compare(CpRoutePlan *plan, const Change *change)
{
    touch_net(plan, change->net);
    compare_zones(plan, change);
}

static void compare_track(CpRoutePlan *plan, const CpBoardSegment *track)
{
    const CpBoardPoint points[2] = {track->start, track->end};
    const Change change = {{points, 2U, half(track->width), false}, track->net, 1U << track->layer, false};
    compare(plan, &change);
}

static void compare_via(CpRoutePlan *plan, const CpBoardVia *via)
{
    const Change change = {{&via->position, 1U, half(via->size), false}, via->net, cp_route_layers(&via->layers), false};
    compare(plan, &change);
}

static void compare_new(CpRoutePlan *plan, const CpRouteNew *copper)
{
    const bool via = (bool)(copper->drill > 0);
    const Change change = {{copper->points, via ? 1U : 2U, half(copper->size), false}, copper->net,
                           via ? cp_route_all_layers(&plan->work) : 1U << copper->layer, !via};
    compare(plan, &change);
}

/* Can the first zone take the place of copper of the second one? */
static bool can_take(const CpRoutePlan *plan, const CpBoardZone *first, const CpBoardZone *second)
{
    const int64_t margin = plan->margin;
    if (first->priority < second->priority
        || (cp_route_layers(&first->layers) & cp_route_layers(&second->layers)) == 0U) {
        return false;
    }
    return (bool)(margin == (int64_t)NO_MARGIN
                  || ((int64_t)first->box.min.x - margin <= second->box.max.x
                      && (int64_t)second->box.min.x - margin <= first->box.max.x
                      && (int64_t)first->box.min.y - margin <= second->box.max.y
                      && (int64_t)second->box.min.y - margin <= first->box.max.y));
}

/* This zone changes. Find the others that then change too. */
static void follow_zone(CpRoutePlan *plan, uint32_t first)
{
    const CpBoardIndex *index = plan->source.index;
    touch_net(plan, index->zones[first].net);
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        if (i != first && is_filled(&index->zones[i]) && can_take(plan, &index->zones[first], &index->zones[i])) {
            note_zone(plan, i, true);
        }
    }
}

void cp_route_plan_name_cuts(CpRoutePlan *plan)
{
    const CpBoardIndex *index = plan->source.index;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        plan->cut[i] = false;
        plan->touched[i] = false;
        plan->work.nets[i].cut = false;
    }
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        plan->changed[i] = false;
    }
    plan->cut_count = 0U;
    plan->queue_count = 0U;
    if (index->counts.zones == 0U) {
        return;
    }
    find_margin(plan);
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
