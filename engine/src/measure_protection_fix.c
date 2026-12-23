#include "measure_protection.h"
#include <math.h>
#include "geom_math.h"

/* A better place for a protection part: on the line itself, before the circuit, with its own
 * ground via.
 *
 * The line has copper there already, so the values after the edits are known. The search is
 * only for a part with one line and ground. Another part needs new traces, and an engine
 * must not guess them. */

enum {
    PLACES = 64,
    PLACE_STEP = 250000,
    CIRCUITS_MAX = 32,
    GROUND_MOST = 1500000  /* From the pad to its new ground via. */
};

static CpBoardRef pad_ref(uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    return ref;
}

/* The line and the parts at it. */
typedef struct {
    uint32_t pin;
    uint32_t pad;    /* Of the protection part, on the line. */
    uint32_t ground; /* Its first pad on ground. */
    CpBoardLayer layer;
    uint32_t circuits[CIRCUITS_MAX];
    uint32_t circuit_count;
} Line;

/* Places for the middle of the pad on the line. */
typedef struct {
    CpBoardPoint at[PLACES];
    double along[PLACES]; /* From the start of the path. */
    bool good[PLACES];
    uint32_t count;
} Places;

/* ---- The line ------------------------------------------------------------------------ */

/* The part has one pad on the line, and all others are on ground. */
static bool read_part(const CpMeasure *m, const CpProtectPins *pins, Line *line)
{
    const uint32_t net = m->index->pads[line->pin].net;
    CpMeasureStep step = {0U, 0U};
    if (!cp_protect_pad_next(m, pins, &step, &line->pad)) {
        return false;
    }
    const CpBoardFootprint *part = &m->index->footprints[m->index->pads[line->pad].footprint];
    uint32_t lines = 0U;
    line->ground = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < part->pad_count; ++i) {
        const uint32_t pad = part->first_pad + i;
        const uint32_t own = m->index->pads[pad].net;
        if (own != net && own != pins->ground) {
            return false;
        }
        lines += own == net ? 1U : 0U;
        line->pad = own == net ? pad : line->pad;
        line->ground = own != net && line->ground == CP_BOARD_NONE ? pad : line->ground;
    }
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        line->layer = cp_board_copper_at(m->index, pad_ref(line->pad), (CpBoardLayer)i) != NULL
            ? (CpBoardLayer)i : line->layer;
    }
    return (bool)(lines == 1U && line->ground != CP_BOARD_NONE
                  && m->index->pads[line->pad].drill.x == 0);
}

static bool read_line(CpMeasure *m, Line *line)
{
    CpProtectPins pins;
    CpProtectRoute route;
    if (!cp_protect_pins(m, &pins) || pins.count != 1U || pins.ground == CP_BOARD_NONE) {
        return false;
    }
    line->pin = pins.pads[0];
    line->circuit_count = 0U;
    cp_protect_route(m, &pins, line->pin, &route);
    if (!read_part(m, &pins, line) || !route.found || route.hop_count != 1U) {
        return false;
    }
    const CpBoardNet *record = &m->index->nets[m->index->pads[line->pin].net];
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const uint32_t pad = m->index->net_items[record->first_item + i].index;
        if (!cp_protect_is_circuit(m, &pins, &route, pad)) {
            continue;
        }
        if (line->circuit_count >= (uint32_t)CIRCUITS_MAX) {
            return false;
        }
        line->circuits[line->circuit_count] = pad;
        line->circuit_count++;
    }
    return (bool)(line->circuit_count > 0U);
}

/* ---- Places on the line -------------------------------------------------------------- */

/* The distance from a point to a path on one layer. */
static double path_distance(const CpProtectPath *path, CpGeomStop from)
{
    double best = INFINITY;
    for (uint32_t i = 0U; i + 1U < path->count; ++i) {
        const CpBoardPoint points[2] = {path->stops[i].at, path->stops[i + 1U].at};
        const CpGeomShape line = {points, 2U, 0, false};
        const CpGeomShape point = {&from.at, 1U, 0, false};
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        if (path->stops[i].layer == from.layer && path->stops[i + 1U].layer == from.layer
            && cp_geom_distance(&line, &point, &gap) == CP_GEOM_OK) {
            best = fmin(best, (double)gap.distance);
        }
    }
    return best;
}

/* The place is on the copper of a pad of the circuit. All places behind it come too late. */
static bool is_circuit(CpMeasure *m, const Line *line, CpGeomStop at)
{
    const CpProtectPath point = {&at, 1U};
    bool found = false;
    for (uint32_t i = 0U; i < line->circuit_count; ++i) {
        found = (bool)(found || cp_protect_goes_over(m, &point, line->circuits[i]));
    }
    return found;
}

static int32_t on_grid(int32_t value)
{
    enum { GRID = 10000 };
    const int64_t half = value < 0 ? -(int64_t)GRID / 2 : (int64_t)GRID / 2;
    return (int32_t)(((int64_t)value + half) / (int64_t)GRID * (int64_t)GRID);
}

/* Places on the way to the first circuit, up to the first pad of the circuit. */
static bool find_places(CpMeasure *m, const Line *line, Places *places)
{
    CpMeasureWay way;
    places->count = 0U;
    if (!cp_measure_way(m, pad_ref(line->pin), pad_ref(line->circuits[0]), &way) || !way.found) {
        return false;
    }
    const CpProtectPath path = {m->stops, way.stop_count};
    const double length = cp_protect_path_length(&path);
    for (uint32_t i = 0U; i < (uint32_t)PLACES; ++i) {
        const double along = (double)i * (double)PLACE_STEP;
        const CpGeomStop at = cp_protect_path_at(&path, along);
        if (along > length || is_circuit(m, line, at)) {
            break;
        }
        const CpBoardPoint middle = cp_protect_on_track(m, m->index->pads[line->pin].net, at);
        const CpBoardPoint rounded = {on_grid(middle.x), on_grid(middle.y)};
        places->at[i] = rounded;
        places->along[i] = along;
        places->good[i] = (bool)(at.layer == (uint32_t)line->layer);
        places->count++;
    }
    return true;
}

/* Each path must go across a pad with its middle at a place. The first path can also go beside
 * the middle line of its track. */
static bool compare_paths(CpMeasure *m, const Line *line, Places *places)
{
    const CpBoardCopper *copper = cp_board_copper_at(m->index, pad_ref(line->pad), line->layer);
    const int32_t side = copper == NULL || copper->size.x < copper->size.y
        ? (copper == NULL ? 0 : copper->size.x) : copper->size.y;
    for (uint32_t i = 0U; i < line->circuit_count; ++i) {
        CpMeasureWay way;
        if (!cp_measure_way(m, pad_ref(line->pin), pad_ref(line->circuits[i]), &way)
            || !way.found) {
            return false;
        }
        const CpProtectPath path = {m->stops, way.stop_count};
        for (uint32_t k = 0U; k < places->count; ++k) {
            const CpGeomStop at = {places->at[k], (uint32_t)line->layer};
            places->good[k] = (bool)(places->good[k]
                                     && path_distance(&path, at) < 0.5 * (double)side);
        }
    }
    return true;
}

/* ---- The new place ------------------------------------------------------------------- */

/* The length of the path from the connector to the edge of the pad at its new place: the
 * shapes of the pad are in CpMeasure.moved. along is the distance to its middle. */
static double new_distance(CpMeasure *m, const Line *line, double along)
{
    CpMeasureWay way;
    double low = 0.0;
    double high = along;
    if (!cp_measure_way(m, pad_ref(line->pin), pad_ref(line->circuits[0]), &way) || !way.found) {
        return along;
    }
    const CpProtectPath path = {m->stops, way.stop_count};
    while (high - low > 1.0) {
        const double middle = 0.5 * (low + high);
        const CpGeomStop at = cp_protect_path_at(&path, middle);
        bool inside = false;
        for (uint32_t i = 0U; i < m->moved.list.shape_count; ++i) {
            int64_t depth = -1;
            inside = (bool)(inside || (m->moved.pads[i] == line->pad
                                       && cp_geom_depth(&m->moved.shapes[i], at.at, &depth)
                                              == CP_GEOM_OK && depth >= 0));
        }
        high = inside ? middle : high;
        low = inside ? low : middle;
    }
    /* A way starts in the middle of a round pad, and its length does not have the radius. */
    const int64_t outside = way.length - way.vertical;
    const double start = cp_protect_path_length(&path) - (double)outside;
    return fmax(0.0, high - fmax(0.0, start));
}

/* Move the part to the first free place, and give it a ground via. distance is the new value
 * of CP_OBL_PROTECTION_CONNECTOR_DISTANCE. */
static bool put(CpMeasure *m, const Line *line, const Places *places, double *distance)
{
    CpBoardPoint list[PLACES];
    double along[PLACES];
    const uint32_t part = m->index->pads[line->pad].footprint;
    const CpBoardPoint own = m->index->footprints[part].position;
    const CpBoardPoint offset = cp_measure_apart(m->index->pads[line->pad].position, own);
    CpMeasurePut want = {list, 0U, part};
    uint32_t used = 0U;
    int64_t space = 0;
    for (uint32_t i = 0U; i < places->count; ++i) {
        if (places->good[i]) {
            list[want.count] = cp_measure_moved(places->at[i], offset);
            along[want.count] = places->along[i];
            want.count++;
        }
    }
    if (!cp_measure_fix_put(m, &want, &used)) {
        return false;
    }
    const CpMeasureVia via = {(int64_t)GROUND_MOST, cp_measure_apart(own, list[used]),
                              line->ground, true, true, 0};
    if (!cp_measure_fix_via(m, &via, &space)) {
        return false;
    }
    *distance = new_distance(m, line, along[used]);
    return true;
}

bool cp_protect_fix_place(CpMeasure *m, int64_t *distance)
{
    Line line = {.layer = (CpBoardLayer)CP_BOARD_NO_LAYER};
    Places places;
    double found = 0.0;
    const bool good = (bool)(read_line(m, &line) && find_places(m, &line, &places)
                             && compare_paths(m, &line, &places)
                             && put(m, &line, &places, &found));
    m->fix.count = good ? m->fix.count : 0U;
    *distance = cp_geom_round(found);
    return good;
}
