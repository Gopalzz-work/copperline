#include "measure_protection.h"
#include <math.h>
#include "geom_math.h"
#include "measure_work.h"

/* The route from a connector to a protection part. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    SERVES = 1 << CP_OBL_ROLE_SERVES,
    NET_PADS = 256   /* A net with more pads is no short net in a chain. */
};

static const char *const connector_words = "J,P,CN,CON,CONN,USB,JST,";
/* A capacitor and the protection parts. They are beside the circuit if they go from its line to
 * ground. A resistor there is a part of the circuit. */
static const char *const parallel_words = "C,D,RV,VR,TVS,Z,ZD,GDT,";
/* Parts that are never in series, also with a pin on each side of a part that is. */
static const char *const beside_words = "U,IC,Q,D,J,P,CN,CON,CONN,USB,JST,TP,X,Y,K,SW,";
/* A transistor in the line, with a resistor or a diode beside it. */
static const char *const switch_words = "Q,";

static uint32_t net_of(const CpMeasure *m, uint32_t pad)
{
    return m->index->pads[pad].net;
}

static uint32_t part_of(const CpMeasure *m, uint32_t pad)
{
    return m->index->pads[pad].footprint;
}

static void add_pad(CpMeasure *m, CpProtectPads *list, uint32_t pad)
{
    if (list->count >= (uint32_t)CP_PROTECT_PADS) {
        cp_measure_skipped(m, 1U);
        return;
    }
    list->pads[list->count] = pad;
    list->count++;
}

/* A part and one net. */
typedef struct {
    uint32_t part;
    uint32_t net;
} PartNet;

static bool part_has(const CpMeasure *m, PartNet of)
{
    const CpBoardFootprint *record = &m->index->footprints[of.part];
    bool found = false;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        found = (bool)(found || net_of(m, record->first_pad + i) == of.net);
    }
    return found;
}

/* ---- The nets of the protection part ------------------------------------------------- */

/* The obligation names a pin of the connector on this net. */
static bool is_served(const CpMeasure *m, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SERVES, &i); ++i) {
        found = (bool)(found || (m->objects[i].object->kind == CP_OBL_OBJECT_PIN
                                 && m->objects[i].net == net));
    }
    return found;
}

static bool is_named(const CpMeasure *m, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        found = (bool)(found || (m->objects[i].object->kind == CP_OBL_OBJECT_PIN
                                 && m->objects[i].net == net));
    }
    return found;
}

/* A net that the obligation names as the subject is only ground if there is no other one. Ground
 * has filled copper on most boards, and more pads than a line. */
static uint64_t ground_score(const CpMeasure *m, uint32_t net)
{
    enum { NAMED = 40, FILLED = 36 };
    const CpBoardNet *record = &m->index->nets[net];
    return (uint64_t)record->pad_count + (is_named(m, net) ? 0U : 1ULL << NAMED)
        + (record->zone_count > 0U ? 1ULL << FILLED : 0U);
}

/* The net to which the part leads the current away. The number of the pads of a net and its
 * zones can decide. */
static uint32_t find_ground(CpMeasure *m, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    const PartNet reference = {part, cp_measure_ground(m)};
    uint32_t best = CP_BOARD_NONE;
    uint64_t most = 0U;
    if (reference.net != CP_BOARD_NONE && part_has(m, reference)) {
        return reference.net;
    }
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t net = net_of(m, record->first_pad + i);
        cp_measure_reads_pins(m, net);
        cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ZONES);
        if (net != CP_BOARD_NONE && !is_served(m, net) && ground_score(m, net) > most) {
            most = ground_score(m, net);
            best = net;
        }
    }
    return best;
}

bool cp_protect_pad_next(const CpMeasure *m, const CpProtectPins *pins, CpMeasureStep *step,
                         uint32_t *pad)
{
    while (cp_measure_object_next(m, (unsigned)SUBJECT, &step->object)) {
        if (!cp_measure_pad_next(m, &m->objects[step->object], &step->item)) {
            step->item = 0U;
            step->object++;
            continue;
        }
        *pad = step->item;
        step->item++;
        if (net_of(m, *pad) != CP_BOARD_NONE && net_of(m, *pad) != pins->ground) {
            return true;
        }
    }
    return false;
}

static bool is_line(const CpMeasure *m, const CpProtectPins *pins, uint32_t net)
{
    CpMeasureStep step = {0U, 0U};
    uint32_t pad = 0U;
    bool found = false;
    while (cp_protect_pad_next(m, pins, &step, &pad)) {
        found = (bool)(found || net_of(m, pad) == net);
    }
    return found;
}

void cp_protect_subject(CpMeasure *m, const CpProtectPins *pins, uint32_t net,
                        CpProtectPads *pads)
{
    CpMeasureStep step = {0U, 0U};
    uint32_t pad = 0U;
    pads->count = 0U;
    while (cp_protect_pad_next(m, pins, &step, &pad)) {
        if (net_of(m, pad) == net) {
            add_pad(m, pads, pad);
        }
    }
}

/* ---- The pins of the connector ------------------------------------------------------- */

/* Two pads with one number are one pin. */
static bool same_pin(const CpMeasure *m, uint32_t one, uint32_t two)
{
    const CpBoardPad *first = &m->index->pads[one];
    const CpBoardPad *second = &m->index->pads[two];
    return (bool)(one == two
                  || (first->footprint == second->footprint && first->net == second->net
                      && first->number.len > 0U
                      && cp_board_text_equal(m->index, first->number, second->number)));
}

static void add_pin(CpMeasure *m, CpProtectPins *pins, uint32_t pad)
{
    for (uint32_t i = 0U; i < pins->count; ++i) {
        if (same_pin(m, pins->pads[i], pad)) {
            return;
        }
    }
    if (pins->count >= (uint32_t)CP_PROTECT_PINS) {
        cp_measure_skipped(m, 1U);
        return;
    }
    pins->pads[pins->count] = pad;
    pins->count++;
}

/* All pads of a connector on the nets of the protection part. */
static void add_connector(CpMeasure *m, CpProtectPins *pins, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t net = net_of(m, record->first_pad + i);
        if (net != CP_BOARD_NONE && is_line(m, pins, net)) {
            add_pin(m, pins, record->first_pad + i);
        }
    }
}

/* The connectors on one net, by the letters of their references. */
static void add_found(CpMeasure *m, CpProtectPins *pins, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    cp_measure_reads_net(m, net);
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[record->first_item + i].index;
        if (cp_measure_reference_is(m, part_of(m, pad), connector_words)
            && !cp_measure_is_subject_part(m, part_of(m, pad))
            && cp_measure_is_fitted(m, part_of(m, pad))) {
            add_pin(m, pins, pad);
        }
    }
}

static void find_connectors(CpMeasure *m, CpProtectPins *pins)
{
    CpMeasureStep step = {0U, 0U};
    uint32_t pad = 0U;
    while (cp_protect_pad_next(m, pins, &step, &pad)) {
        add_found(m, pins, net_of(m, pad));
    }
}

static void add_object(CpMeasure *m, CpProtectPins *pins, const CpMeasureObject *object)
{
    const uint32_t before = pins->count;
    if (object->object->kind == CP_OBL_OBJECT_PART) {
        add_connector(m, pins, object->part);
    } else if (object->object->kind == CP_OBL_OBJECT_PIN && object->net != CP_BOARD_NONE) {
        add_pin(m, pins, object->ref.index);
    } else {
        cp_measure_incomplete(m, "The check needs the pins of the connector with their nets.");
        return;
    }
    if (pins->count == before && object->object->kind == CP_OBL_OBJECT_PART) {
        cp_measure_skipped(m, 1U);
        cp_measure_say_object(m, object->ref);
        cp_measure_say(m, " has no pin on a net of the protection part.");
    } else {
        cp_measure_compared(m, object);
    }
}

/* The part of the first subject. An obligation is for one protection part. */
static uint32_t protection_part(CpMeasure *m)
{
    uint32_t part = CP_BOARD_NONE;
    bool good = true;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const CpMeasureObject *object = &m->objects[i];
        const bool pads = (bool)(object->object->kind == CP_OBL_OBJECT_PIN
                                 || object->object->kind == CP_OBL_OBJECT_PART);
        good = (bool)(good && pads && (part == CP_BOARD_NONE || part == object->part));
        part = pads && part == CP_BOARD_NONE ? object->part : part;
    }
    if (!good) {
        cp_measure_incomplete(m, "The subjects must be the pins of one protection part.");
    }
    return good ? part : CP_BOARD_NONE;
}

/* A route from a pin of the connector ends on this net. */
static bool is_reached(CpMeasure *m, const CpProtectPins *pins, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; i < pins->count; ++i) {
        found = (bool)(found || net_of(m, pins->pads[i]) == net);
    }
    for (uint32_t i = 0U; i < pins->count && !found; ++i) {
        CpProtectRoute route;
        cp_protect_route(m, pins, pins->pads[i], &route);
        found = (bool)(route.found
                       && net_of(m, route.hops[route.hop_count - 1U].to) == net);
    }
    return found;
}

/* Each net of the subject but the ground net is a line of the protection part. Without a pin of
 * the connector for it, no rule compares this line. */
static void check_lines(CpMeasure *m, const CpProtectPins *pins, const CpMeasureObject *object)
{
    uint32_t last = CP_BOARD_NONE;
    size_t missing = 0U;
    for (uint32_t pad = 0U; cp_measure_pad_next(m, object, &pad); ++pad) {
        const uint32_t net = net_of(m, pad);
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
        if (net == pins->ground || net == last
            || (net == CP_BOARD_NONE && object->object->kind == CP_OBL_OBJECT_PART)) {
            continue; /* A pin without a net has no line, but the obligation can name one. */
        }
        last = net;
        if (net == CP_BOARD_NONE || !is_reached(m, pins, net)) {
            missing++;
            cp_measure_say_object(m, ref);
            cp_measure_say(m, " has no pin of the connector on its net.");
        }
    }
    cp_measure_skipped(m, missing);
    if (missing == 0U) {
        cp_measure_compared(m, object);
    }
}

bool cp_protect_pins(CpMeasure *m, CpProtectPins *pins)
{
    const uint32_t part = protection_part(m);
    bool named = false;
    pins->count = 0U;
    pins->ground = CP_BOARD_NONE;
    if (part == CP_BOARD_NONE) {
        return false;
    }
    pins->ground = find_ground(m, part);
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SERVES, &i); ++i) {
        add_object(m, pins, &m->objects[i]);
        named = true;
    }
    if (!named) {
        find_connectors(m, pins);
    }
    if (pins->count == 0U) {
        cp_measure_incomplete(m, "The nets of the protection part have no connector.");
        return false;
    }
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        check_lines(m, pins, &m->objects[i]);
    }
    return true;
}

/* ---- Ways ---------------------------------------------------------------------------- */

bool cp_protect_way(CpMeasure *m, const CpProtectPads groups[2], CpProtectHop *hop,
                    CpMeasureWay *way)
{
    CpProtectHop last = {CP_BOARD_NONE, CP_BOARD_NONE};
    way->found = false;
    for (uint32_t i = 0U; i < groups[0].count * groups[1].count; ++i) {
        const CpProtectHop next = {groups[0].pads[i / groups[1].count],
                                   groups[1].pads[i % groups[1].count]};
        const CpBoardRef from = {CP_BOARD_KIND_PAD, next.from};
        const CpBoardRef to = {CP_BOARD_KIND_PAD, next.to};
        CpMeasureWay other;
        if (cp_measure_way(m, from, to, &other) && other.found
            && (!way->found || other.length < way->length)) {
            *way = other;
            *hop = next;
        }
        last = next;
    }
    if (way->found && (last.from != hop->from || last.to != hop->to)) {
        /* CpMeasure.stops has the last way, so find the best one again. */
        const CpBoardRef from = {CP_BOARD_KIND_PAD, hop->from};
        const CpBoardRef to = {CP_BOARD_KIND_PAD, hop->to};
        (void)cp_measure_way(m, from, to, way);
    }
    return way->found;
}

/* ---- Parts in series ----------------------------------------------------------------- */

typedef struct {
    CpMeasureChainStep *steps; /* CpMeasure.chain_steps */
    uint32_t count;
    uint32_t pin;
    CpBoardBox end;      /* Around the pads of the protection part. */
    CpProtectRoute best; /* The shortest route up to now. */
    double lost;         /* The smallest limit of a way that has no place in the list. */
    uint32_t unclear;    /* The first part of is_perhaps_series, or CP_BOARD_NONE. */
} Search;

/* The only other net of a part with two nets, or CP_BOARD_NONE. A pad without a net carries no line. */
static uint32_t other_net(const CpMeasure *m, PartNet of)
{
    const CpBoardFootprint *record = &m->index->footprints[of.part];
    uint32_t other = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t next = net_of(m, record->first_pad + i);
        if (next == of.net || next == other || next == CP_BOARD_NONE) {
            continue;
        }
        if (other != CP_BOARD_NONE) {
            return CP_BOARD_NONE;
        }
        other = next;
    }
    return other;
}

/* A part with more than two nets is possibly in series, such as a choke or a pack of resistors, but nobody knows between
 * which pads. A chip, a transistor or a connector with a pin on each side of a part is only beside the line. */
static bool is_perhaps_series(const CpMeasure *m, const CpProtectPins *pins, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    bool line = false;
    for (uint32_t i = 0U; !line && i < record->pad_count; ++i) {
        const uint32_t net = net_of(m, record->first_pad + i);
        line = (bool)(net != CP_BOARD_NONE && is_line(m, pins, net));
    }
    return (bool)(line && !cp_measure_reference_is(m, part, beside_words));
}

/* The way up to this step already has the part, or it was on the net. Another way can use the same part. */
static bool is_used(const Search *search, uint32_t step, PartNet of)
{
    bool used = false;
    uint32_t at = step;
    for (uint32_t i = search->steps[step].depth + 1U; !used && i > 0U; --i) {
        used = (bool)(search->steps[at].part == of.part || search->steps[at].net == of.net);
        at = search->steps[at].before;
    }
    return used;
}

/* ---- One route ----------------------------------------------------------------------- */

static void part_pads(CpMeasure *m, PartNet of, CpProtectPads *pads)
{
    const CpBoardFootprint *record = &m->index->footprints[of.part];
    pads->count = 0U;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        if (net_of(m, record->first_pad + i) == of.net) {
            add_pad(m, pads, record->first_pad + i);
        }
    }
}

void cp_protect_same_pads(CpMeasure *m, uint32_t pad, CpProtectPads *pads)
{
    const PartNet of = {part_of(m, pad), net_of(m, pad)};
    part_pads(m, of, pads);
}

static void pin_pads(CpMeasure *m, uint32_t pin, CpProtectPads *pads)
{
    const CpBoardFootprint *record = &m->index->footprints[part_of(m, pin)];
    pads->count = 0U;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        if (same_pin(m, pin, record->first_pad + i)) {
            add_pad(m, pads, record->first_pad + i);
        }
    }
}

CpBoardPoint cp_protect_on_track(const CpMeasure *m, uint32_t net, CpGeomStop at)
{
    const CpBoardNet *record = &m->index->nets[net];
    const CpGeomShape point = {&at.at, 1U, 0, false};
    CpBoardPoint best = at.at;
    int64_t nearest = INT64_MAX;
    for (uint32_t i = 0U; i < record->track_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + record->pad_count + i];
        const CpBoardSegment *track = &m->index->tracks[ref.index];
        const CpBoardPoint ends[2] = {track->start, track->end};
        const CpGeomShape middle = {ends, 2U, 0, false};
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        if (track->layer == (CpBoardLayer)at.layer && !track->arc
            && cp_geom_distance(&point, &middle, &gap) == CP_GEOM_OK
            && gap.distance <= track->width / 2 && gap.distance < nearest) {
            nearest = gap.distance;
            best = gap.to;
        }
    }
    return best;
}

/* The point where a way comes to a pad. inside is the length from there to the end of the way. */
typedef struct {
    CpGeomStop at;
    double inside;
} WayEnd;

static bool is_on_pad(CpMeasure *m, uint32_t pad, CpGeomStop at)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    const CpGeomShape point = {&at.at, 1U, 0, false};
    bool on = false;
    cp_geom_shapes_clear(&m->others);
    if (cp_geom_board_shapes(m->index, ref, (CpBoardLayer)at.layer, &m->others) != CP_GEOM_OK) {
        return false;
    }
    for (uint32_t i = 0U; !on && i < m->others.shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        on = (bool)(cp_geom_distance(&point, &m->others.shapes[i], &gap) == CP_GEOM_OK && gap.distance == 0);
    }
    return on;
}

/* A way starts and ends on the edge of a pad. With a via in the pad, it goes from the via to the edge, and the two sides
 * of the pad can be equally near. So the way across the part starts at the via. */
static WayEnd way_end(CpMeasure *m, const CpMeasureWay *way, uint32_t pad, bool last)
{
    uint32_t left = way->stop_count > 0U ? way->stop_count - 1U : 0U;
    uint32_t at = last ? left : 0U;
    WayEnd end = {m->stops[at], 0.0};
    for (bool on = true; on && left > 0U; --left) {
        const uint32_t next = last ? at - 1U : at + 1U;
        on = is_on_pad(m, pad, m->stops[next]);
        if (on) {
            const CpGeomSide side = {end.at.at, m->stops[next].at};
            end.inside += cp_geom_span(side);
            end.at = m->stops[next];
            at = next;
        }
    }
    return end;
}

/* The same for a round pad. A way starts in the middle of it, and its length does not have the radius. */
static WayEnd round_end(const CpMeasure *m, const CpMeasureWay *way, uint32_t pad, bool last)
{
    const CpBoardPad *record = &m->index->pads[pad];
    const uint32_t stop = last ? way->stop_count - 1U : 0U;
    const CpGeomSide side = {m->stops[stop].at, m->stops[last ? stop - 1U : 1U].at};
    const double length = cp_geom_span(side);
    const double radius = 0.5 * (double)m->index->copper[record->first_copper].size.x;
    WayEnd end = {m->stops[stop], 0.0};
    end.at.at = length > radius ? cp_geom_at(side, radius / length) : side.to;
    return end;
}

static WayEnd end_of_way(CpMeasure *m, const CpMeasureWay *way, uint32_t pad, bool last)
{
    const CpBoardPad *record = &m->index->pads[pad];
    const bool is_round = (bool)(record->copper_count == 1U
                                 && m->index->copper[record->first_copper].outline == CP_BOARD_OUTLINE_CIRCLE);
    return way->stop_count > 1U && is_round ? round_end(m, way, pad, last) : way_end(m, way, pad, last);
}

/* Add the straight way across a part in series, between the middle lines of its two tracks.
 * The error has the difference to the line between the ends of the two ways. */
static void add_across(const CpMeasure *m, const CpProtectHop *hop, const WayEnd ends[2], CpProtectRoute *route)
{
    const uint32_t before = net_of(m, route->hops[route->hop_count - 1U].to);
    const CpGeomSide ways = {ends[0].at.at, ends[1].at.at};
    const CpGeomSide tracks = {cp_protect_on_track(m, before, ends[0].at),
                               cp_protect_on_track(m, net_of(m, hop->from), ends[1].at)};
    const double length = cp_geom_span(tracks);
    route->length += cp_geom_round(length - ends[0].inside - ends[1].inside);
    route->error += (int64_t)ceil(fabs(length - cp_geom_span(ways))) + 1;
}

/* Add the way on one net, and the straight way across the part before it. */
static bool add_hop(CpMeasure *m, const CpProtectPads groups[2], CpProtectRoute *route, WayEnd *end)
{
    CpProtectHop *hop = &route->hops[route->hop_count];
    CpMeasureWay way;
    if (!cp_protect_way(m, groups, hop, &way)) {
        return false;
    }
    if (route->hop_count > 0U) {
        const WayEnd ends[2] = {*end, end_of_way(m, &way, hop->from, false)};
        add_across(m, hop, ends, route);
    }
    *end = end_of_way(m, &way, hop->to, true);
    route->length += way.length;
    route->error += way.error;
    route->ends[route->hop_count] = route->length;
    route->end_errors[route->hop_count] = route->error;
    route->hop_count++;
    return true;
}

/* Measure the route to one end of the search. */
static void follow(CpMeasure *m, const CpProtectPins *pins, const Search *search, uint32_t end,
                   CpProtectRoute *route)
{
    uint32_t order[CP_PROTECT_HOPS] = {0U};
    CpProtectPads groups[2];
    WayEnd at = {{{0, 0}, 0U}, 0.0};
    const uint32_t depth = search->steps[end].depth;
    uint32_t step = end;
    for (uint32_t i = depth; i > 0U; --i) {
        order[i] = step;
        step = search->steps[step].before;
    }
    pin_pads(m, search->pin, &groups[0]);
    route->known = true;
    route->found = true;
    for (uint32_t i = 0U; route->found && i <= depth; ++i) {
        const uint32_t net = search->steps[order[i]].net;
        const CpMeasureChainStep *next = &search->steps[order[i < depth ? i + 1U : i]];
        const PartNet near = {next->part, net};
        const PartNet far = {next->part, next->net};
        if (i < depth) {
            part_pads(m, near, &groups[1]);
        } else {
            cp_protect_subject(m, pins, net, &groups[1]);
        }
        route->found = add_hop(m, groups, route, &at);
        if (i < depth) {
            part_pads(m, far, &groups[0]);
        }
    }
}

/* ---- The shortest route ----------------------------------------------------------------- */

static CpBoardBox pads_box(const CpMeasure *m, const CpProtectPads *pads)
{
    CpBoardBox box = {{0, 0}, {0, 0}};
    for (uint32_t i = 0U; i < pads->count; ++i) {
        const CpBoardBox pad = m->index->pads[pads->pads[i]].box;
        box = i == 0U ? pad : cp_measure_both_boxes(box, pad);
    }
    return box;
}

/* Measure the way with this last step, and keep it if it is the shortest one. */
static void end_route(CpMeasure *m, const CpProtectPins *pins, Search *search, uint32_t step)
{
    CpProtectRoute next = {.known = false};
    follow(m, pins, search, step, &next);
    if (!search->best.known
        || (next.found && (!search->best.found || next.length < search->best.length))) {
        search->best = next;
    }
}

/* A way with this limit can be the shortest one. */
static bool can_be_best(const Search *search, double least)
{
    return (bool)(!search->best.found || least <= (double)search->best.length + (double)search->best.error);
}

/* Go through one part with two nets, from the step at. A net that the connector or the protection
 * part has too, such as ground, is no net of a chain. */
static void go_through(CpMeasure *m, const CpProtectPins *pins, Search *search, PartNet at)
{
    const CpMeasureChainStep *before = &search->steps[at.net];
    const PartNet near = {at.part, before->net};
    const PartNet far = {at.part, other_net(m, near)};
    const PartNet other = {part_of(m, search->pin), far.net};
    const bool line = (bool)(far.net != CP_BOARD_NONE && is_line(m, pins, far.net));
    if (far.net == CP_BOARD_NONE && search->unclear == CP_BOARD_NONE && is_perhaps_series(m, pins, at.part)) {
        search->unclear = at.part;
    }
    if (far.net == CP_BOARD_NONE || is_used(search, at.net, far)
        || (!line && (far.net == pins->ground || part_has(m, other)))) {
        return;
    }
    CpProtectPads groups[2];
    part_pads(m, near, &groups[0]);
    part_pads(m, far, &groups[1]);
    CpMeasureChainStep step = {far.net, at.part, at.net, before->depth + 1U, pads_box(m, &groups[1]), 0.0, 0.0, false};
    const CpBoardBox box = pads_box(m, &groups[0]);
    step.length = before->length + cp_measure_box_gap(before->box, box) + cp_measure_box_gap(box, step.box);
    step.least = step.length + cp_measure_box_gap(step.box, search->end);
    if (!can_be_best(search, step.least)) {
        return;
    }
    if (search->count >= (uint32_t)CP_MEASURE_CHAIN_STEPS) {
        search->lost = fmin(search->lost, step.least);
        return;
    }
    search->steps[search->count] = step;
    if (line) {
        end_route(m, pins, search, search->count);
    } else {
        search->count++;
    }
}

/* Go through all fitted parts on the net of one step. */
static void go_on(CpMeasure *m, const CpProtectPins *pins, Search *search, uint32_t step)
{
    const CpBoardNet *record = &m->index->nets[search->steps[step].net];
    cp_measure_reads_net(m, search->steps[step].net);
    for (uint32_t i = 0U; i < record->pad_count && record->pad_count <= (uint32_t)NET_PADS; ++i) {
        const PartNet at = {part_of(m, m->index->net_items[record->first_item + i].index), step};
        if (at.part == CP_BOARD_NONE || at.part == part_of(m, search->pin)
            || cp_measure_is_subject_part(m, at.part)) {
            continue;
        }
        cp_measure_reads_part(m, at.part);
        if (cp_measure_is_fitted(m, at.part)) {
            go_through(m, pins, search, at);
        }
    }
}

/* The open step with the smallest limit that can still give the shortest route, or CP_BOARD_NONE. */
static uint32_t next_step(const Search *search)
{
    uint32_t best = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < search->count; ++i) {
        const CpMeasureChainStep *step = &search->steps[i];
        if (!step->done && step->depth + 1U < (uint32_t)CP_PROTECT_HOPS && can_be_best(search, step->least)
            && (best == CP_BOARD_NONE || step->least < search->steps[best].least)) {
            best = i;
        }
    }
    return best;
}

void cp_protect_route(CpMeasure *m, const CpProtectPins *pins, uint32_t pin,
                      CpProtectRoute *route)
{
    Search search = {.steps = m->chain_steps, .count = 1U, .pin = pin, .lost = HUGE_VAL, .unclear = CP_BOARD_NONE};
    CpProtectPads pads;
    CpMeasureStep at = {0U, 0U};
    uint32_t pad = 0U;
    pin_pads(m, pin, &pads);
    const CpMeasureChainStep start = {net_of(m, pin), CP_BOARD_NONE, 0U, 0U, pads_box(m, &pads), 0.0, 0.0, false};
    search.steps[0] = start;
    for (bool first = true; cp_protect_pad_next(m, pins, &at, &pad); first = false) {
        const CpBoardBox box = m->index->pads[pad].box;
        search.end = first ? box : cp_measure_both_boxes(search.end, box);
    }
    if (is_line(m, pins, start.net)) {
        end_route(m, pins, &search, 0U);
    } else {
        for (uint32_t step = 0U; step != CP_BOARD_NONE; step = next_step(&search)) {
            search.steps[step].done = true;
            go_on(m, pins, &search, step);
        }
    }
    if (search.unclear != CP_BOARD_NONE && !m->answer->value.incomplete) {
        cp_measure_say_object(m, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, search.unclear});
        cp_measure_give_up(m, " has more than two nets, so the way of the line through it is not known. Name its pins behind the line.");
    }
    if (isfinite(search.lost) && can_be_best(&search, search.lost) && !m->answer->value.incomplete) {
        cp_measure_incomplete(m, "The line has too many parts in series for this check.");
    }
    *route = search.best;
}

/* ---- Parts in parallel ----------------------------------------------------------------- */

/* The number of parts in series that the route has. A route that is not complete ends at such a part. */
static uint32_t series_count(const CpProtectRoute *route)
{
    return route->found && route->hop_count > 0U ? route->hop_count - 1U : route->hop_count;
}

/* The route goes along this net, or a part of it leads there. */
static bool is_on_route(const CpMeasure *m, const CpProtectRoute *route, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; net != CP_BOARD_NONE && i < route->hop_count; ++i) {
        const PartNet end = {part_of(m, route->hops[i].to), net_of(m, route->hops[i].to)};
        found = (bool)(found || net_of(m, route->hops[i].from) == net
                       || (i < series_count(route) && other_net(m, end) == net));
    }
    return found;
}

static bool is_series_part(const CpMeasure *m, const CpProtectRoute *route, uint32_t part)
{
    bool found = false;
    for (uint32_t i = 0U; i < route->hop_count; ++i) {
        found = (bool)(found || part_of(m, route->hops[i].from) == part || part_of(m, route->hops[i].to) == part);
    }
    return found;
}

/* The net behind another part that can carry a part of the current, or CP_BOARD_NONE. */
static uint32_t net_behind(CpMeasure *m, const CpProtectRoute *route, PartNet at)
{
    if (at.part == CP_BOARD_NONE || is_series_part(m, route, at.part) || cp_measure_is_subject_part(m, at.part)
        || !cp_measure_is_fitted(m, at.part) || cp_measure_reference_is(m, at.part, beside_words)) {
        return CP_BOARD_NONE;
    }
    return other_net(m, at);
}

/* The part has more than two nets, and two of them are on the route: a choke with a capacitor from each side of it to one net,
 * or a transistor with a resistor beside it. The line goes through this part too. */
static bool is_second_way(CpMeasure *m, const CpProtectRoute *route, PartNet at)
{
    if (at.part == CP_BOARD_NONE || is_series_part(m, route, at.part) || cp_measure_is_subject_part(m, at.part)
        || !cp_measure_is_fitted(m, at.part)
        || (cp_measure_reference_is(m, at.part, beside_words) && !cp_measure_reference_is(m, at.part, switch_words))) {
        return false;
    }
    const CpBoardFootprint *record = &m->index->footprints[at.part];
    bool found = false;
    for (uint32_t i = 0U; !found && i < record->pad_count; ++i) {
        const uint32_t net = net_of(m, record->first_pad + i);
        found = (bool)(net != at.net && is_on_route(m, route, net));
    }
    return found;
}

/* The search for another way: the nets behind a part beside the route, in CpMeasure.chain_steps. */
typedef struct {
    uint32_t start; /* The net of the route where it starts. */
    uint32_t next;
    uint32_t count;
} Beside;

static bool is_found(const CpMeasure *m, const Beside *beside, uint32_t net)
{
    bool found = (bool)(net == beside->start);
    for (uint32_t i = 0U; !found && i < beside->count; ++i) {
        found = (bool)(m->chain_steps[i].net == net);
    }
    return found;
}

/* The nets behind the parts on one net of another way. Return true if one of them is on the route. */
static bool leads_back(CpMeasure *m, const CpProtectPins *pins, const CpProtectRoute *route, Beside *beside)
{
    const CpMeasureChainStep *step = &m->chain_steps[beside->next];
    const CpBoardNet *record = &m->index->nets[step->net];
    bool found = false;
    cp_measure_reads_net(m, step->net);
    for (uint32_t i = 0U; !found && i < record->pad_count && record->pad_count <= (uint32_t)NET_PADS; ++i) {
        const PartNet at = {part_of(m, m->index->net_items[record->first_item + i].index), step->net};
        const uint32_t behind = at.part == step->part ? CP_BOARD_NONE : net_behind(m, route, at);
        const uint32_t depth = step->depth + 1U;
        if (behind == CP_BOARD_NONE || behind == pins->ground || is_found(m, beside, behind)) {
            continue;
        }
        found = is_on_route(m, route, behind);
        if (depth >= (uint32_t)CP_PROTECT_HOPS - 1U || found) {
            continue; /* No further part belongs to a line. */
        }
        if (beside->count >= (uint32_t)CP_MEASURE_CHAIN_STEPS) {
            found = true; /* Not all ways fit, so it is not known if the line has only one. */
            continue;
        }
        const CpMeasureChainStep next = {.net = behind, .part = at.part, .before = beside->next, .depth = depth};
        m->chain_steps[beside->count] = next;
        beside->count++;
    }
    return found;
}

/* The part goes from this net to another net of the route, alone or with more parts behind it, as many as a line can have. */
static bool is_beside_route(CpMeasure *m, const CpProtectPins *pins, const CpProtectRoute *route, PartNet at)
{
    const uint32_t behind = net_behind(m, route, at);
    Beside beside = {.start = at.net, .next = 0U, .count = 1U};
    bool found = is_on_route(m, route, behind);
    if (found || behind == CP_BOARD_NONE || behind == pins->ground) {
        return found;
    }
    const CpMeasureChainStep first = {.net = behind, .part = at.part, .before = 0U, .depth = 1U};
    m->chain_steps[0] = first;
    for (; !found && beside.next < beside.count; ++beside.next) {
        found = leads_back(m, pins, route, &beside);
    }
    return found;
}

/* Give up if a part on this net is beside the route. */
static void look_beside(CpMeasure *m, const CpProtectPins *pins, const CpProtectRoute *route, uint32_t net)
{
    const CpBoardNet *record = &m->index->nets[net];
    for (uint32_t i = 0U; i < record->pad_count && !m->no_value; ++i) {
        const PartNet at = {part_of(m, m->index->net_items[record->first_item + i].index), net};
        if (is_second_way(m, route, at) || is_beside_route(m, pins, route, at)) {
            cp_measure_say_object(m, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, at.part});
            cp_measure_give_up(m, " is in parallel with a part in the line, so the line has more than one way.");
        }
    }
}

void cp_protect_one_way(CpMeasure *m, const CpProtectPins *pins, const CpProtectRoute *route)
{
    for (uint32_t i = 0U; i < series_count(route); ++i) {
        const uint32_t net = net_of(m, route->hops[i].from);
        if (net != pins->ground) {
            look_beside(m, pins, route, net);
        }
    }
}

/* ---- The circuit --------------------------------------------------------------------- */

/* A capacitor or a second protection part goes from the line to ground. A different part there,
 * such as a microphone, is a circuit. */
static bool is_parallel(const CpMeasure *m, const CpProtectPins *pins, PartNet of)
{
    const CpBoardFootprint *record = &m->index->footprints[of.part];
    bool only = (bool)(pins->ground != CP_BOARD_NONE
                       && cp_measure_reference_is(m, of.part, parallel_words));
    bool ground = false;
    for (uint32_t i = 0U; only && i < record->pad_count; ++i) {
        const uint32_t own = net_of(m, record->first_pad + i);
        only = (bool)(own == of.net || own == pins->ground);
        ground = (bool)(ground || own == pins->ground);
    }
    return (bool)(only && ground);
}

bool cp_protect_is_circuit(const CpMeasure *m, const CpProtectPins *pins,
                           const CpProtectRoute *route, uint32_t pad)
{
    const uint32_t part = part_of(m, pad);
    const PartNet of = {part, net_of(m, pad)};
    if (part == CP_BOARD_NONE || m->index->footprints[part].pad_count < 2U
        || cp_measure_is_subject_part(m, part)
        || cp_measure_reference_is(m, part, connector_words)
        || !cp_measure_is_fitted(m, part) || is_parallel(m, pins, of)) {
        return false;
    }
    for (uint32_t i = 0U; i < pins->count; ++i) {
        if (part_of(m, pins->pads[i]) == part) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < route->hop_count; ++i) {
        if (part_of(m, route->hops[i].from) == part || part_of(m, route->hops[i].to) == part) {
            return false;
        }
    }
    return true;
}
