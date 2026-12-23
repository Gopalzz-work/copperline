#include "measure_protection.h"

/* Protection parts and filters: CP_OBL_FAMILY_PROTECTION.
 *
 * The subjects are the pads of one protection part on one or more lines. The obligation
 * names the pins of the connector with CP_OBL_ROLE_SERVES. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    BEHIND_MAX = 64
};

static CpBoardRef pad_ref(uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    return ref;
}

/* The place is the end of the way. */
static void place_pad(CpMeasure *m, CpProtectHop path)
{
    const CpBoardPad *record = &m->index->pads[path.to];
    CpMeasurePlace place = {record->position, (CpBoardLayer)CP_BOARD_NO_LAYER, pad_ref(path.to),
                            pad_ref(path.from)};
    for (uint32_t i = m->index->copper_count; i > 0U; --i) {
        place.layer = cp_board_layer_has(record->layers, (CpBoardLayer)(i - 1U))
            ? (CpBoardLayer)(i - 1U) : place.layer;
    }
    cp_measure_place(m, &place);
}

/* ---- The distance to the connector --------------------------------------------------- */

/* One pin of the connector and the protection part. */
typedef struct {
    bool found;
    bool routed;
    int64_t length;
    int64_t error;
    uint32_t pin;
    uint32_t pad;
} Reach;

/* The straight distance from a pin to the nearest pad of the protection part on any line. */
static bool straight(CpMeasure *m, const CpProtectPins *pins, Reach *reach)
{
    CpMeasureGap gap = {.found = false};
    CpMeasureStep step = {0U, 0U};
    uint32_t pad = 0U;
    while (cp_protect_pad_next(m, pins, &step, &pad)) {
        (void)cp_measure_gap(m, pad_ref(reach->pin), pad_ref(pad), &gap);
    }
    reach->found = gap.found;
    reach->length = gap.distance;
    reach->error = gap.found ? cp_measure_gap_error(m, &gap) : 0;
    reach->pad = gap.found ? gap.two.index : CP_BOARD_NONE;
    return gap.found;
}

static Reach reach_of(CpMeasure *m, const CpProtectPins *pins, uint32_t pin)
{
    CpProtectRoute route;
    Reach reach = {.pin = pin};
    CpOblMeasurement *value = &m->answer->value;
    const bool before = value->incomplete;
    value->incomplete = false;
    cp_protect_route(m, pins, pin, &route);
    /* Copper that is not known can make the route shorter, but not shorter than the straight
     * distance. */
    const bool complete = (bool)!value->incomplete;
    value->incomplete = (bool)(value->incomplete || before);
    if (route.found && complete) {
        reach.found = true;
        reach.routed = true;
        reach.length = route.length;
        reach.error = route.error;
        reach.pad = route.hops[route.hop_count - 1U].to;
        return reach;
    }
    cp_measure_incomplete(m, "");
    if (straight(m, pins, &reach) && route.found) {
        return reach;
    }
    if (reach.found) {
        cp_measure_say(m, "No complete copper connects ");
        cp_measure_say_object(m, pad_ref(pin));
        cp_measure_say(m, " with ");
        cp_measure_say_object(m, pad_ref(reach.pad));
        cp_measure_say(m, ".");
    } else {
        cp_measure_skipped(m, 1U);
    }
    return reach;
}

/* The largest distance, and the upper limit of all with their errors. */
typedef struct {
    Reach worst;
    int64_t most;
} Reaches;

/* A subject on a net without a pin of the connector was not compared. */
static void check_lines(CpMeasure *m, const CpProtectPins *pins)
{
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const CpMeasureObject *object = &m->objects[i];
        bool found = (bool)(object->object->kind != CP_OBL_OBJECT_PIN
                            || object->net == pins->ground);
        for (uint32_t k = 0U; k < pins->count && !found; ++k) {
            CpProtectRoute route;
            cp_protect_route(m, pins, pins->pads[k], &route);
            found = (bool)(m->index->pads[pins->pads[k]].net == object->net
                || (route.found && m->index->pads[route.hops[route.hop_count - 1U].to].net
                                       == object->net));
        }
        if (!found) {
            cp_measure_skipped(m, 1U);
            cp_measure_say_object(m, object->ref);
            cp_measure_say(m, " has no pin of the connector on its net.");
        }
    }
}

static bool find_reaches(CpMeasure *m, Reaches *reaches)
{
    CpProtectPins pins;
    if (!cp_protect_pins(m, &pins)) {
        return false;
    }
    for (uint32_t i = 0U; i < pins.count; ++i) {
        const Reach reach = reach_of(m, &pins, pins.pads[i]);
        if (!reach.found) {
            continue;
        }
        cp_measure_examined(m, 1U);
        if (!reaches->worst.found || reach.length > reaches->worst.length) {
            reaches->worst = reach;
        }
        if (reach.length + reach.error > reaches->most) {
            reaches->most = reach.length + reach.error;
        }
    }
    check_lines(m, &pins);
    return reaches->worst.found;
}

static void connector_distance(CpMeasure *m)
{
    Reaches reaches = {{.found = false}, 0};
    if (!find_reaches(m, &reaches)) {
        return;
    }
    const Reach *worst = &reaches.worst;
    const CpMeasureRange range = {worst->length, worst->length, reaches.most - worst->length};
    cp_measure_value(m, range);
    const CpProtectHop path = {worst->pin, worst->pad};
    place_pad(m, path);
    cp_measure_say_object(m, pad_ref(worst->pad));
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, worst->length);
    cp_measure_say(m, worst->routed ? " along the copper from " : " in a straight line from ");
    cp_measure_say_object(m, pad_ref(worst->pin));
    cp_measure_say(m, ".");
}

/* ---- The order of the path ----------------------------------------------------------- */

/* The pads of the circuit that a way comes to before the protection part. */
typedef struct {
    CpProtectHop paths[BEHIND_MAX];
    uint32_t count;
} Early;

static void add_early(Early *early, CpProtectHop path)
{
    for (uint32_t i = 0U; i < early->count; ++i) {
        if (early->paths[i].to == path.to) {
            return;
        }
    }
    if (early->count < (uint32_t)BEHIND_MAX) {
        early->paths[early->count] = path;
        early->count++;
    }
}

/* The pads of the circuit on one net. The way to the protection part is in CpMeasure.stops. If
 * there is no such way, each pad that the pin connects to comes first. */
static size_t check_net(CpMeasure *m, const CpProtectPins *pins, const CpProtectRoute *route,
                        const CpProtectHop *hop, const CpMeasureWay *way, Early *early)
{
    const CpBoardNet *record = &m->index->nets[m->index->pads[hop->from].net];
    size_t examined = 0U;
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[record->first_item + i].index;
        const CpProtectHop early_path = {hop->from, pad};
        const CpProtectPath path = {m->stops, way->stop_count};
        CpMeasureWay direct;
        if (!cp_protect_is_circuit(m, pins, route, pad)) {
            continue;
        }
        examined++;
        const bool first = way->found
            ? cp_protect_goes_over(m, &path, pad)
            : (bool)(cp_measure_way(m, pad_ref(hop->from), pad_ref(pad), &direct)
                     && direct.found);
        if (first) {
            add_early(early, early_path);
        }
    }
    return examined;
}

/* The nets of one route. Return the number of pads of the circuit. */
static size_t check_route(CpMeasure *m, const CpProtectPins *pins, uint32_t pin, Early *early)
{
    CpProtectRoute route;
    CpMeasureWay way = {.found = false};
    size_t examined = 0U;
    cp_protect_route(m, pins, pin, &route);
    for (uint32_t i = 0U; i < route.hop_count; ++i) {
        const CpProtectHop hop = route.hops[i];
        (void)cp_measure_routed(m, m->index->pads[hop.from].net);
        if (cp_measure_way(m, pad_ref(hop.from), pad_ref(hop.to), &way)) {
            examined += check_net(m, pins, &route, &hop, &way, early);
        }
    }
    if (!route.found) {
        const CpProtectHop hop = {pin, pin};
        cp_measure_incomplete(m, "");
        cp_measure_say_object(m, pad_ref(pin));
        cp_measure_say(m, " has no complete way to the protection part.");
        way.found = false;
        examined += m->index->pads[pin].net != CP_BOARD_NONE
            ? check_net(m, pins, &route, &hop, &way, early) : 0U;
    }
    return examined;
}

static void path_order(CpMeasure *m)
{
    CpProtectPins pins;
    Early early = {.count = 0U};
    size_t examined = 0U;
    if (!cp_protect_pins(m, &pins)) {
        return;
    }
    for (uint32_t i = 0U; i < pins.count; ++i) {
        const size_t found = check_route(m, &pins, pins.pads[i], &early);
        examined = found > examined ? found : examined;
    }
    cp_measure_examined(m, examined);
    if (examined == 0U) {
        cp_measure_say(m, "The line has no pin of a circuit, so there is no path to compare.");
        return;
    }
    cp_measure_count(m, early.count);
    for (uint32_t i = 0U; i < early.count; ++i) {
        place_pad(m, early.paths[i]);
    }
    if (early.count == 0U) {
        cp_measure_say(m, "Each path comes to the protection part or its branch first.");
        return;
    }
    cp_measure_say(m, "The path from ");
    cp_measure_say_object(m, pad_ref(early.paths[0].from));
    cp_measure_say(m, " comes to ");
    cp_measure_say_object(m, pad_ref(early.paths[0].to));
    cp_measure_say(m, " before the protection part.");
}

/* ---- The rules ----------------------------------------------------------------------- */

void cp_measure_protection(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_PROTECTION_CONNECTOR_DISTANCE:
        connector_distance(m);
        break;
    case CP_OBL_PROTECTION_PATH_ORDER:
        path_order(m);
        break;
    case CP_OBL_PROTECTION_SIDE_BRANCH:
        cp_protect_side_branch(m);
        break;
    case CP_OBL_PROTECTION_TRACE_WIDTH:
        cp_protect_trace_width(m);
        break;
    case CP_OBL_PROTECTION_GROUND_VIA_DISTANCE:
        cp_protect_ground_via(m);
        break;
    case CP_OBL_PROTECTION_FILTER_COUPLING:
        cp_protect_filter(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

void cp_measure_fix_protection(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    CpMeasureWay way = {.found = false};
    switch (rule) {
    case CP_OBL_PROTECTION_CONNECTOR_DISTANCE:
        m->fix.count = cp_protect_fix_place(m, &way) && limit->has_max
            && way.length + way.error <= limit->max ? m->fix.count : 0U;
        m->fix.predicted = way.length;
        break;
    case CP_OBL_PROTECTION_PATH_ORDER:
    case CP_OBL_PROTECTION_SIDE_BRANCH:
        /* Each path then goes across the pad. */
        (void)cp_protect_fix_place(m, &way);
        m->fix.predicted = 0;
        break;
    case CP_OBL_PROTECTION_GROUND_VIA_DISTANCE:
        cp_protect_fix_ground_via(m, limit);
        break;
    default:
        break;
    }
}
