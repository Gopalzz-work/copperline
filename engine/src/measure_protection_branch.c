#include "measure_protection.h"
#include <math.h>
#include "geom_math.h"

/* The branch from a signal path to the pad of a protection part. */

enum {
    PATHS_MAX = 128, /* Signal paths of one check. */
    STARTS_MAX = 32, /* Known starts of branches. */
    COARSE = 64,
    SAMPLES = 480,
    SAME = 100
};

static CpBoardRef pad_ref(uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    return ref;
}

/* ---- The side branch ----------------------------------------------------------------- */

/* The branch from the path between two pads to the protection part. at is its start. */
typedef struct {
    bool found;
    int64_t length;
    int64_t error;
    CpGeomStop at;
    uint32_t pin;
    uint32_t circuit;
    uint32_t pad;
} Branch;

/* What is known before the search. No branch is longer than the way from the pin of the connector,
 * because its copper is a part of each path. Many paths have the same start of the branch, and
 * then the search is not necessary again: the list has the starts of the longest ones so far. */
typedef struct {
    Branch pin;
    uint32_t net;
    bool routed; /* Each pad of the net has a path. */
    int64_t longest;
    CpGeomStop starts[STARTS_MAX];
    uint32_t pads[STARTS_MAX];
    int64_t lengths[STARTS_MAX];
    uint32_t count;
} Known;

/* A part of a path, by the distances from its start, and the number of positions on it. */
typedef struct {
    double from;
    double to;
    uint32_t count;
} Part;

static double step_of(Part part)
{
    return part.count > 1U ? (part.to - part.from) / (double)(part.count - 1U) : 0.0;
}

/* Put positions with equal distances into CpMeasure.ports[0]. */
static void sample(CpMeasure *m, const CpProtectPath *path, Part part)
{
    for (uint32_t i = 0U; i < part.count; ++i) {
        const CpGeomStop stop = cp_protect_path_at(path, part.from + step_of(part) * (double)i);
        const CpGeomPort port = {stop.at, stop.layer, 0};
        m->ports[0][i] = port;
    }
}

/* The distance along the path of the position where the last way starts. */
static double start_of(const CpMeasure *m, Part part)
{
    uint32_t found = 0U;
    for (uint32_t i = 0U; i < part.count; ++i) {
        const CpGeomPort *port = &m->ports[0][i];
        found = port->at.x == m->stops[0].at.x && port->at.y == m->stops[0].at.y
            && port->layer == m->stops[0].layer ? i : found;
    }
    return part.from + step_of(part) * (double)found;
}

/* The distance from a point to a box is never more than the way to the pad in it. */
static double box_distance(CpBoardBox box, CpBoardPoint at)
{
    const double x = fmax(fmax((double)box.min.x - (double)at.x, (double)at.x - (double)box.max.x),
                          0.0);
    const double y = fmax(fmax((double)box.min.y - (double)at.y, (double)at.y - (double)box.max.y),
                          0.0);
    return hypot(x, y);
}

/* The position of the path that is nearest to the pad in a straight line. */
static Part nearest_part(const CpMeasure *m, const CpProtectPath *path, Part all, uint32_t pad)
{
    Part part = {all.from, all.from, 1U};
    double least = INFINITY;
    for (uint32_t i = 0U; i < all.count; ++i) {
        const double along = all.from + step_of(all) * (double)i;
        const double distance = box_distance(m->index->pads[pad].box,
                                             cp_protect_path_at(path, along).at);
        if (distance < least) {
            least = distance;
            part.from = along;
            part.to = along;
        }
    }
    return part;
}

/* The part of the path from which a way to the pad can have this length. */
static Part near_part(const CpMeasure *m, const CpProtectPath *path, Part all, const Branch *branch)
{
    const double step = step_of(all);
    Part part = {all.to, all.from, (uint32_t)SAMPLES};
    for (uint32_t i = 0U; i < all.count; ++i) {
        const double along = all.from + step * (double)i;
        const CpBoardPoint at = cp_protect_path_at(path, along).at;
        if (box_distance(m->index->pads[branch->pad].box, at) - step <= (double)branch->length) {
            part.from = fmin(part.from, fmax(along - step, all.from));
            part.to = fmax(part.to, fmin(along + step, all.to));
        }
    }
    return part;
}

/* The shortest way from the positions on this part of the path to the pad of the branch. Return
 * the distance along the path where it starts, or a number below 0. */
static double search_part(CpMeasure *m, const CpProtectPath *path, Part part, Branch *branch)
{
    CpMeasureWay way = {.found = false};
    sample(m, path, part);
    if (!cp_measure_port_way(m, part.count, pad_ref(branch->pad), &way) || !way.found) {
        return -1.0;
    }
    branch->found = true;
    branch->length = way.length;
    branch->error = way.error;
    branch->at = m->stops[0];
    return start_of(m, part);
}

/* The shortest way from the path to the pad of the branch. The first search has one position, and
 * the positions of the second one are far from each other. If the way from one of them is already
 * not longer than another branch, it is sufficient: a search with more positions needs more time.
 * The last round goes around the best position. A way from another place can be shorter by half
 * of the step of the round before. */
static void branch_way(CpMeasure *m, const CpProtectPath *path, int64_t longest, Branch *branch)
{
    const Part all = {0.0, cp_protect_path_length(path), (uint32_t)COARSE};
    const Part one = nearest_part(m, path, all, branch->pad);
    /* A position beside an arc has no copper. */
    if ((search_part(m, path, one, branch) >= 0.0 && branch->length <= longest)
        || search_part(m, path, all, branch) < 0.0 || branch->length <= longest) {
        return;
    }
    const Part part = near_part(m, path, all, branch);
    const double along = search_part(m, path, part, branch);
    const double step = step_of(part);
    const Part last = {fmax(part.from, along - step), fmin(part.to, along + step),
                       (uint32_t)SAMPLES};
    if (along < 0.0 || search_part(m, path, last, branch) < 0.0) {
        branch->found = false;
        return;
    }
    branch->error += (int64_t)ceil(0.5 * step + step_of(last));
}

static bool goes_through(const CpProtectPath *path, CpGeomStop stop)
{
    const CpGeomShape point = {&stop.at, 1U, 0, false};
    bool found = false;
    for (uint32_t i = 0U; !found && i + 1U < path->count; ++i) {
        const CpBoardPoint points[2] = {path->stops[i].at, path->stops[i + 1U].at};
        const CpGeomShape line = {points, 2U, 0, false};
        CpGeomGap gap = {INT64_MAX, {0, 0}, {0, 0}};
        found = (bool)(path->stops[i].layer == stop.layer && path->stops[i + 1U].layer == stop.layer
                       && cp_geom_distance(&point, &line, &gap) == CP_GEOM_OK
                       && gap.distance <= (int64_t)SAME);
    }
    return found;
}

/* The path goes over the start of a known branch, so its own one is not longer. */
static bool is_known(const Known *known, const CpProtectPath *path, Branch *branch)
{
    for (uint32_t i = 0U; i < known->count; ++i) {
        if (goes_through(path, known->starts[i])) {
            branch->found = true;
            branch->pad = known->pads[i];
            branch->at = known->starts[i];
            branch->length = known->lengths[i];
            return true;
        }
    }
    return false;
}

static void add_known(Known *known, const Branch *branch)
{
    if (branch->length > known->longest && known->count < (uint32_t)STARTS_MAX) {
        known->starts[known->count] = branch->at;
        known->pads[known->count] = branch->pad;
        known->lengths[known->count] = branch->length;
        known->count++;
    }
    known->longest = branch->length > known->longest ? branch->length : known->longest;
}

/* The branch from the pin itself, for the path to this pad of the circuit. */
static void use_pin(const Known *known, Branch *branch)
{
    const uint32_t circuit = branch->circuit;
    *branch = known->pin;
    branch->circuit = circuit;
}

/* The branch of one signal path. */
static void find_branch(CpMeasure *m, const CpProtectPads *subject, Known *known, Branch *branch)
{
    CpMeasureWay way;
    if (known->routed && known->longest >= known->pin.length) {
        use_pin(known, branch);
        return;
    }
    if (!cp_measure_way(m, pad_ref(branch->pin), pad_ref(branch->circuit), &way) || !way.found) {
        return;
    }
    const uint32_t net = m->index->pads[branch->pin].net;
    const CpProtectPath path = {m->kept, way.stop_count};
    cp_protect_keep_path(m, net, path.count);
    if (is_known(known, &path, branch)) {
        return;
    }
    for (uint32_t i = 0U; i < subject->count
         && (!branch->found || branch->length > known->longest); ++i) {
        Branch next = *branch;
        next.found = false;
        next.pad = subject->pads[i];
        next.length = 0;
        next.error = 0;
        next.at = m->kept[0];
        const CpProtectTouch touch = cp_protect_touches(m, &path, next.pad, false);
        if (touch == CP_PROTECT_TOUCHES) {
            next.found = true;
        } else {
            branch_way(m, &path, known->longest, &next);
            next.error += next.found ? cp_protect_arc_error(m, net, next.at) : 0;
            next.error += touch == CP_PROTECT_MAYBE ? next.length : 0; /* The length can be 0. */
        }
        if (next.found && (!branch->found || next.length < branch->length)) {
            *branch = next;
        }
    }
    if (branch->found && branch->length > known->pin.length) {
        use_pin(known, branch);
    }
    if (branch->found) {
        add_known(known, branch);
    }
}

/* The way from the pin of the connector itself, or from the part in series before this net. */
static bool find_pin(CpMeasure *m, const CpProtectPads *subject, uint32_t pin, Known *known)
{
    static const Known nothing = {.net = CP_BOARD_NONE};
    const Branch none = {.found = false, .pin = pin};
    if (known->net != m->index->pads[pin].net) {
        *known = nothing;
        known->net = m->index->pads[pin].net;
        known->routed = cp_measure_routed(m, known->net);
    }
    known->pin = none;
    for (uint32_t i = 0U; i < subject->count; ++i) {
        CpMeasureWay way;
        if (cp_measure_way(m, pad_ref(pin), pad_ref(subject->pads[i]), &way) && way.found
            && (!known->pin.found || way.length < known->pin.length)) {
            known->pin.found = true;
            known->pin.length = way.length;
            known->pin.error = way.error;
            known->pin.at = m->stops[0];
            known->pin.pad = subject->pads[i];
        }
    }
    return known->pin.found;
}

/* The signal paths on all nets between the connector and the protection part. */
typedef struct {
    Known known;
    Branch worst;
    CpMeasureSpread all;
} Branches;

/* The pads of the circuit on one net. */
typedef struct {
    uint32_t pads[PATHS_MAX];
    double away[PATHS_MAX]; /* Less than 0 after the search. */
    uint32_t count;
} Circuits;

/* The distance between the protection part and a straight line from the pin to the pad. */
static double away_from(const CpMeasure *m, const Known *known, uint32_t pad)
{
    const CpBoardPad *pin = &m->index->pads[known->pin.pin];
    const CpBoardPad *part = &m->index->pads[known->pin.pad];
    const CpBoardPoint points[2] = {pin->position, m->index->pads[pad].position};
    const CpGeomShape line = {points, 2U, 0, false};
    const CpGeomShape point = {&part->position, 1U, 0, false};
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    (void)cp_geom_distance(&line, &point, &gap);
    return (double)gap.distance;
}

/* Start with the pad that probably has the longest branch: the others are then faster. */
static uint32_t next_circuit(Circuits *circuits)
{
    uint32_t best = CP_BOARD_NONE;
    double most = -1.0;
    for (uint32_t i = 0U; i < circuits->count; ++i) {
        if (circuits->away[i] > most) {
            most = circuits->away[i];
            best = i;
        }
    }
    if (best == CP_BOARD_NONE) {
        return CP_BOARD_NONE;
    }
    circuits->away[best] = -1.0;
    return circuits->pads[best];
}

/* Add the branch of one path. more is the rest of the route behind this net, with its error. */
static void add_branch(CpMeasure *m, const Branch *found, const int64_t more[2], Branches *branches)
{
    Branch complete = *found;
    const Branch *next = &complete;
    complete.length += more[0];
    complete.error += more[1];
    cp_measure_examined(m, next->found ? 1U : 0U);
    cp_measure_skipped(m, next->found ? 0U : 1U);
    if (next->found && (!branches->worst.found || next->length > branches->worst.length)) {
        branches->worst = *next;
    }
    if (next->found) {
        cp_measure_spread_add(&branches->all, next->length, next->error);
    }
}

/* The pads of the circuit on net number hop of the route. On a net before a part in series, the branch
 * goes to this part, and then along the rest of the route. Return false without a way on the net. */
static bool find_on_net(CpMeasure *m, const CpProtectPins *pins, const CpProtectRoute *route,
                        uint32_t hop, Branches *branches)
{
    const uint32_t from = route->hops[hop].from;
    const CpBoardNet *record = &m->index->nets[m->index->pads[from].net];
    const int64_t more[2] = {route->length - route->ends[hop], route->error - route->end_errors[hop]};
    CpProtectPads subject;
    Circuits circuits;
    circuits.count = 0U;
    if (hop + 1U == route->hop_count) {
        cp_protect_subject(m, pins, m->index->pads[from].net, &subject);
    } else {
        cp_protect_same_pads(m, route->hops[hop].to, &subject);
    }
    if (!find_pin(m, &subject, from, &branches->known)) {
        return false;
    }
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[record->first_item + i].index;
        if (!cp_protect_is_circuit(m, pins, route, pad)) {
            continue; /* A connector, the protection part, or a part beside the circuit. */
        }
        if (circuits.count >= (uint32_t)PATHS_MAX) {
            cp_measure_skipped(m, 1U);
            continue;
        }
        circuits.pads[circuits.count] = pad;
        circuits.away[circuits.count] = away_from(m, &branches->known, pad);
        circuits.count++;
    }
    for (uint32_t pad = next_circuit(&circuits); pad != CP_BOARD_NONE;
         pad = next_circuit(&circuits)) {
        Branch next = {.found = false, .pin = from, .circuit = pad};
        find_branch(m, &subject, &branches->known, &next);
        add_branch(m, &next, more, branches);
    }
    return true;
}

static void find_branches(CpMeasure *m, const CpProtectPins *pins, uint32_t pin,
                          Branches *branches)
{
    CpProtectRoute route;
    cp_protect_route(m, pins, pin, &route);
    cp_protect_one_way(m, pins, &route);
    bool good = route.found;
    for (uint32_t i = 0U; good && i < route.hop_count; ++i) {
        good = find_on_net(m, pins, &route, i, branches);
    }
    if (!good) {
        cp_measure_incomplete(m, "");
        cp_measure_skipped(m, 1U);
        cp_measure_say_object(m, pad_ref(pin));
        cp_measure_say(m, " has no complete way to the protection part.");
    }
}

void cp_protect_side_branch(CpMeasure *m)
{
    CpProtectPins pins;
    Branches branches = {.known = {.net = CP_BOARD_NONE}, .worst = {.found = false}};
    if (!cp_protect_pins(m, &pins)) {
        return;
    }
    for (uint32_t i = 0U; i < pins.count; ++i) {
        find_branches(m, &pins, pins.pads[i], &branches);
    }
    const Branch *worst = &branches.worst;
    if (!worst->found) {
        cp_measure_say(m, "The line has no path to a pin of a circuit.");
        return;
    }
    const CpMeasurePlace place = {worst->at.at, (CpBoardLayer)worst->at.layer,
                                  pad_ref(worst->pad), pad_ref(worst->circuit)};
    cp_measure_value(m, cp_measure_spread_largest(&branches.all));
    cp_measure_place(m, &place);
    cp_measure_say_object(m, pad_ref(worst->pad));
    if (worst->length == 0) {
        cp_measure_say(m, " is on the path from ");
    } else {
        cp_measure_say(m, " is on a branch of ");
        cp_measure_say_mm(m, worst->length);
        cp_measure_say(m, " beside the path from ");
    }
    cp_measure_say_object(m, pad_ref(worst->pin));
    cp_measure_say(m, " to ");
    cp_measure_say_object(m, pad_ref(worst->circuit));
    cp_measure_say(m, ".");
}
