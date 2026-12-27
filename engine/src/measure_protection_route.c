#include "measure_protection.h"
#include <math.h>
#include "geom_math.h"
#include "measure_work.h"

/* The route from a connector to a protection part. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    SERVES = 1 << CP_OBL_ROLE_SERVES,
    CHAIN_MAX = 64,  /* The nets and the routes of one search. */
    ROUTES_MAX = 8,  /* Routes with the same number of parts. */
    NET_PADS = 256   /* A net with more pads is no short net in a chain. */
};

static const char *const connector_words = "J,P,CN,CON,CONN,USB,JST,";
/* A capacitor and the protection parts. They are beside the circuit if they go from its line to
 * ground. A resistor there is a part of the circuit. */
static const char *const parallel_words = "C,D,RV,VR,TVS,Z,ZD,GDT,";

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

/* One net of the search. The way came through part from the net of the step before. */
typedef struct {
    uint32_t net;
    uint32_t part;
    uint32_t before;
    uint32_t depth;
} Step;

typedef struct {
    Step steps[CHAIN_MAX];
    uint32_t count;
    uint32_t ends[ROUTES_MAX]; /* The steps on a net of the protection part. */
    uint32_t end_count;
    uint32_t pin;
    bool full; /* A part in series has no place in the lists. */
} Search;

/* The only other net of a part with two nets, or CP_BOARD_NONE. */
static uint32_t other_net(const CpMeasure *m, PartNet of)
{
    const CpBoardFootprint *record = &m->index->footprints[of.part];
    uint32_t other = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t next = net_of(m, record->first_pad + i);
        if (next == of.net || next == other) {
            continue;
        }
        if (other != CP_BOARD_NONE || next == CP_BOARD_NONE) {
            return CP_BOARD_NONE;
        }
        other = next;
    }
    return other;
}

/* The net of the protection part that this part also has, or CP_BOARD_NONE. */
static uint32_t line_of(const CpMeasure *m, const CpProtectPins *pins, uint32_t part)
{
    const CpBoardFootprint *record = &m->index->footprints[part];
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t net = net_of(m, record->first_pad + i);
        if (net != CP_BOARD_NONE && is_line(m, pins, net)) {
            return net;
        }
    }
    return CP_BOARD_NONE;
}

static bool is_used(const Search *search, uint32_t part)
{
    bool used = false;
    for (uint32_t i = 0U; i < search->count; ++i) {
        used = (bool)(used || search->steps[i].part == part);
    }
    return used;
}

/* Go through one part, from the step at. A net that the connector or the protection part has
 * too, such as ground, is no net of a chain. */
static void go_through(const CpMeasure *m, const CpProtectPins *pins, Search *search, PartNet at)
{
    const uint32_t line = line_of(m, pins, at.part);
    const PartNet from = {at.part, search->steps[at.net].net};
    const uint32_t net = line != CP_BOARD_NONE ? line : other_net(m, from);
    const PartNet other = {part_of(m, search->pin), net};
    if (net == CP_BOARD_NONE
        || (line == CP_BOARD_NONE && (net == pins->ground || part_has(m, other)))) {
        return;
    }
    if (search->count >= (uint32_t)CHAIN_MAX
        || (line != CP_BOARD_NONE && search->end_count >= (uint32_t)ROUTES_MAX)) {
        search->full = true;
        return;
    }
    const Step step = {net, at.part, at.net, search->steps[at.net].depth + 1U};
    search->steps[search->count] = step;
    if (line != CP_BOARD_NONE) {
        search->ends[search->end_count] = search->count;
        search->end_count++;
    }
    search->count++;
}

/* Go through all fitted parts on the net of one step. */
static void go_on(CpMeasure *m, const CpProtectPins *pins, Search *search, uint32_t step)
{
    const CpBoardNet *record = &m->index->nets[search->steps[step].net];
    cp_measure_reads_net(m, search->steps[step].net);
    for (uint32_t i = 0U; i < record->pad_count && record->pad_count <= (uint32_t)NET_PADS; ++i) {
        const PartNet at = {part_of(m, m->index->net_items[record->first_item + i].index), step};
        if (at.part == CP_BOARD_NONE || at.part == part_of(m, search->pin)
            || cp_measure_is_subject_part(m, at.part) || is_used(search, at.part)) {
            continue;
        }
        /* The pins of a net know only what is behind a part with two pads. */
        if (m->index->footprints[at.part].pad_count > 2U) {
            cp_measure_reads_part(m, at.part);
        }
        if (cp_measure_is_fitted(m, at.part)) {
            go_through(m, pins, search, at);
        }
    }
}

/* Find the routes with the smallest number of parts. */
static void find_chains(CpMeasure *m, const CpProtectPins *pins, Search *search)
{
    const Step start = {net_of(m, search->pin), CP_BOARD_NONE, 0U, 0U};
    uint32_t limit = (uint32_t)CP_PROTECT_HOPS - 1U;
    search->steps[0] = start;
    search->count = 1U;
    search->end_count = 0U;
    for (uint32_t at = 0U; at < search->count && search->steps[at].depth < limit; ++at) {
        go_on(m, pins, search, at);
        if (search->end_count > 0U) {
            limit = search->steps[search->ends[0]].depth;
        }
    }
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
        const Step *next = &search->steps[order[i < depth ? i + 1U : i]];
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

void cp_protect_route(CpMeasure *m, const CpProtectPins *pins, uint32_t pin,
                      CpProtectRoute *route)
{
    static const CpProtectRoute none = {.known = false};
    Search search = {.pin = pin};
    *route = none;
    if (is_line(m, pins, net_of(m, pin))) {
        const Step start = {net_of(m, pin), CP_BOARD_NONE, 0U, 0U};
        search.steps[0] = start;
        search.count = 1U;
        search.end_count = 1U;
        search.ends[0] = 0U;
    } else {
        find_chains(m, pins, &search);
    }
    if (search.full && !m->answer->value.incomplete) {
        cp_measure_incomplete(m, "The line has too many parts in series for this check.");
    }
    for (uint32_t i = 0U; i < search.end_count; ++i) {
        CpProtectRoute next = none;
        follow(m, pins, &search, search.ends[i], &next);
        if (i == 0U || (next.found && (!route->found || next.length < route->length))) {
            *route = next;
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
