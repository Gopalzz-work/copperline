#include "measure_protection.h"
#include <math.h>
#include "geom_math.h"
#include "measure_piece.h"

/* Copper in the area of a filter or a choke: it couples the noisy side with the clean side. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    SERVES = 1 << CP_OBL_ROLE_SERVES,
    FIRST = 1,  /* The side of the subjects, as a bit. */
    SECOND = 2, /* The side of CP_OBL_ROLE_SERVES. */
    OPEN = 4,   /* A pin without a side. */
    PINS_MAX = 64,
    CHAIN_MAX = 8, /* Tracks in one trace. */
    TRACES_MAX = PINS_MAX * CHAIN_MAX,
    INSET = 1000 /* Copper that only touches the area is not in it. */
};

/* The part and its area. halves[0] is that of the first side. */
typedef struct {
    uint32_t part;
    CpBoardLayer own; /* The layer of the part. */
    uint32_t first_pad;
    uint32_t pad_count;
    uint8_t sides[PINS_MAX];
    CpMeasureArea area;
    CpBoardPoint corners[3][4];
    CpGeomShape whole;
    CpGeomShape halves[2];
    uint32_t traces[TRACES_MAX]; /* The tracks that a pin without a side can have. */
    uint32_t trace_count;
} Filter;

/* A trace goes to the edge if no track of it turns more than 45 degrees away from the shortest
 * way. This is a little less than the cosine. */
static const double LEAST_DIRECT = 0.707;

/* The nearest edge of the area for a pin without a side. */
typedef struct {
    CpGeomSide edge;
    uint32_t net;
} Exit;

static CpBoardRef pad_ref(uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    return ref;
}

/* ---- The pins ------------------------------------------------------------------------ */

static bool read_pin(const CpMeasure *m, Filter *filter, const CpMeasureObject *object,
                     uint8_t side)
{
    if (object->object->kind != CP_OBL_OBJECT_PIN
        || (filter->part != CP_BOARD_NONE && filter->part != object->part)) {
        return false;
    }
    filter->part = object->part;
    const CpBoardFootprint *part = &m->index->footprints[object->part];
    filter->first_pad = part->first_pad;
    filter->pad_count = part->pad_count;
    for (uint32_t pad = 0U; cp_measure_pad_next(m, object, &pad); ++pad) {
        const uint32_t place = pad - part->first_pad;
        if (place >= (uint32_t)PINS_MAX) {
            return false;
        }
        filter->sides[place] = (uint8_t)(filter->sides[place] | side);
    }
    return true;
}

/* The sides that have the net, as bits. A copy of a pad has the side of its net. */
static unsigned sides_of(const CpMeasure *m, const Filter *filter, uint32_t net)
{
    unsigned sides = 0U;
    for (uint32_t i = 0U; net != CP_BOARD_NONE && i < filter->pad_count; ++i) {
        const unsigned own = filter->sides[i] == 0U ? (unsigned)OPEN : filter->sides[i];
        sides |= m->index->pads[filter->first_pad + i].net == net ? own : 0U;
    }
    return sides;
}

/* The same only for pins with a plated hole. */
static unsigned plated_sides(const CpMeasure *m, const Filter *filter, uint32_t net)
{
    unsigned sides = 0U;
    for (uint32_t i = 0U; net != CP_BOARD_NONE && i < filter->pad_count; ++i) {
        const CpBoardPad *pad = &m->index->pads[filter->first_pad + i];
        sides |= pad->net == net && pad->type == CP_BOARD_PAD_THRU_HOLE ? filter->sides[i] : 0U;
    }
    return sides;
}

static bool read_pins(CpMeasure *m, Filter *filter)
{
    bool good = true;
    for (uint32_t i = 0U; good && cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        good = read_pin(m, filter, &m->objects[i], (uint8_t)FIRST);
    }
    for (uint32_t i = 0U; good && cp_measure_object_next(m, (unsigned)SERVES, &i); ++i) {
        good = read_pin(m, filter, &m->objects[i], (uint8_t)SECOND);
    }
    good = (bool)(good && filter->part != CP_BOARD_NONE && filter->pad_count <= (uint32_t)PINS_MAX);
    if (!good) {
        cp_measure_incomplete(m, "The check needs the pins of both sides of one part.");
        return false;
    }
    for (uint32_t i = 0U; i < filter->pad_count; ++i) {
        const unsigned both = (unsigned)FIRST | (unsigned)SECOND;
        if ((sides_of(m, filter, m->index->pads[filter->first_pad + i].net) & both) == both) {
            cp_measure_incomplete(m, "One net is on both sides of the part. Its pins must have no"
                                     " role.");
            return false;
        }
    }
    cp_measure_compared_part(m, (unsigned)SUBJECT | (unsigned)SERVES,
                             (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, filter->part});
    return true;
}

/* ---- The area ------------------------------------------------------------------------ */

/* The rectangle in its own directions. x and y have the length 1, and half is half its size. */
typedef struct {
    double middle[2];
    double x[2];
    double y[2];
    double half[2];
} Frame;

static Frame make_frame(const CpMeasureArea *area)
{
    const CpBoardPoint *c = area->corners;
    const CpGeomSide sides[2] = {{c[0], c[1]}, {c[0], c[3]}};
    const double length[2] = {fmax(cp_geom_span(sides[0]), 1.0),
                              fmax(cp_geom_span(sides[1]), 1.0)};
    const Frame frame = {
        {0.5 * ((double)c[0].x + (double)c[2].x), 0.5 * ((double)c[0].y + (double)c[2].y)},
        {((double)c[1].x - (double)c[0].x) / length[0],
         ((double)c[1].y - (double)c[0].y) / length[0]},
        {((double)c[3].x - (double)c[0].x) / length[1],
         ((double)c[3].y - (double)c[0].y) / length[1]},
        {0.5 * length[0], 0.5 * length[1]}};
    return frame;
}

static double along(const Frame *frame, bool second, CpBoardPoint at)
{
    const double *axis = second ? frame->y : frame->x;
    const double x = (double)at.x - frame->middle[0];
    const double y = (double)at.y - frame->middle[1];
    return x * axis[0] + y * axis[1];
}

/* The distance between the pins of the two sides in one direction, if the middle line of the
 * area is between them. It is less than 0 if the first side has the smaller coordinates. */
static double apart(const CpMeasure *m, const Filter *filter, const Frame *frame, bool second)
{
    double low[2] = {INFINITY, INFINITY};
    double high[2] = {-INFINITY, -INFINITY};
    for (uint32_t i = 0U; i < filter->pad_count; ++i) {
        const double at = along(frame, second, m->index->pads[filter->first_pad + i].position);
        if (filter->sides[i] == 0U) {
            continue;
        }
        const size_t side = filter->sides[i] == (uint8_t)FIRST ? 0U : 1U;
        low[side] = fmin(low[side], at);
        high[side] = fmax(high[side], at);
    }
    if (high[0] < 0.0 && low[1] > 0.0) {
        return high[0] - low[1];
    }
    return high[1] < 0.0 && low[0] > 0.0 ? low[0] - high[1] : 0.0;
}

/* A rectangle in the frame. */
typedef struct {
    double low[2];
    double high[2];
} Box;

static CpGeomShape rectangle(const Frame *frame, const Box *box, CpBoardPoint corners[4])
{
    for (uint32_t i = 0U; i < 4U; ++i) {
        const double x = i == 0U || i == 3U ? box->low[0] : box->high[0];
        const double y = i < 2U ? box->low[1] : box->high[1];
        corners[i].x = (int32_t)lround(frame->middle[0] + x * frame->x[0] + y * frame->y[0]);
        corners[i].y = (int32_t)lround(frame->middle[1] + x * frame->x[1] + y * frame->y[1]);
    }
    const CpGeomShape shape = {corners, 4U, 0, true};
    return shape;
}

/* The full area and its halves, a little smaller. */
static bool read_area(CpMeasure *m, Filter *filter)
{
    cp_geom_shapes_clear(&m->others);
    if (!cp_measure_area(m, filter->part, &filter->area)) {
        cp_measure_skipped(m, 1U);
        cp_measure_say(m, "The part has neither a courtyard nor shapes.");
        return false;
    }
    const Frame frame = make_frame(&filter->area);
    const double gaps[2] = {apart(m, filter, &frame, false), apart(m, filter, &frame, true)};
    const size_t axis = fabs(gaps[1]) > fabs(gaps[0]) ? 1U : 0U;
    if (!(fabs(gaps[axis]) > 0.0)) {
        cp_measure_incomplete(m, "The pins of the two sides are not in two halves of the part.");
        return false;
    }
    const double inset = (double)INSET;
    const Box all = {{inset - frame.half[0], inset - frame.half[1]},
                     {frame.half[0] - inset, frame.half[1] - inset}};
    Box low = all;
    Box high = all;
    low.high[axis] = -inset;
    high.low[axis] = inset;
    filter->whole = rectangle(&frame, &all, filter->corners[0]);
    filter->halves[0] = rectangle(&frame, gaps[axis] < 0.0 ? &low : &high, filter->corners[1]);
    filter->halves[1] = rectangle(&frame, gaps[axis] < 0.0 ? &high : &low, filter->corners[2]);
    filter->own = filter->area.bottom ? (CpBoardLayer)(m->index->copper_count - 1U) : 0U;
    return true;
}

/* ---- The trace of a pin without a side ----------------------------------------------- */

/* Copy the track with its start at this end. */
static bool starts_at(const CpBoardSegment *track, CpBoardPoint at, CpGeomSide *line)
{
    const CpGeomSide ahead = {track->start, track->end};
    const CpGeomSide back = {track->end, track->start};
    const bool first = (bool)(track->start.x == at.x && track->start.y == at.y);
    *line = first ? ahead : back;
    return (bool)(first || (track->end.x == at.x && track->end.y == at.y));
}

static bool in_shape(const CpGeomShape *shape, CpBoardPoint at)
{
    int64_t depth = -1;
    return (bool)(cp_geom_depth(shape, at, &depth) == CP_GEOM_OK && depth >= 0);
}

/* One of the four edges of the area. */
static CpGeomSide edge_of(const Filter *filter, uint32_t number)
{
    const CpGeomSide edge = {filter->corners[0][number], filter->corners[0][(number + 1U) % 4U]};
    return edge;
}

/* How direct the line goes to the edge: 1 is the shortest way, and 0 is beside the edge. */
static double direct(CpGeomSide edge, CpGeomSide line)
{
    const double from = (double)cp_geom_side_of(edge, line.from) / cp_geom_span(edge);
    const double to = (double)cp_geom_side_of(edge, line.to) / cp_geom_span(edge);
    const double nearer = from >= 0.0 ? from - to : to - from;
    return nearer / fmax(cp_geom_span(line), 1.0);
}

/* The same for a track that starts at the start of the line. An arc is two lines. */
static double track_direct(const CpBoardSegment *track, CpGeomSide edge, CpGeomSide line)
{
    const CpGeomSide halves[2] = {{line.from, track->mid}, {track->mid, line.to}};
    return track->arc ? fmin(direct(edge, halves[0]), direct(edge, halves[1]))
                      : direct(edge, line);
}

/* The most direct track that goes on from the end of a trace to the edge, or CP_BOARD_NONE. line
 * is the last track, and gets the next one. */
static uint32_t next_track(const CpMeasure *m, const Filter *filter, const Exit *way,
                           CpGeomSide *line)
{
    const CpBoardNet *record = &m->index->nets[way->net];
    const CpBoardPoint at = line->to;
    double best = LEAST_DIRECT;
    uint32_t found = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < record->track_count; ++i) {
        const uint32_t track =
            m->index->net_items[record->first_item + record->pad_count + i].index;
        const CpBoardSegment *next = &m->index->tracks[track];
        CpGeomSide ahead = *line;
        if (next->layer == filter->own && starts_at(next, at, &ahead)
            && track_direct(next, way->edge, ahead) > best) {
            best = track_direct(next, way->edge, ahead);
            *line = ahead;
            found = track;
        }
    }
    return found;
}

/* The line comes to the edge. */
static bool is_out(CpGeomSide edge, CpGeomSide line)
{
    const CpBoardPoint ends[4] = {edge.from, edge.to, line.from, line.to};
    const CpGeomShape one = {&ends[0], 2U, 0, false};
    const CpGeomShape two = {&ends[2], 2U, 0, false};
    CpGeomGap gap = {1, {0, 0}, {0, 0}};
    return (bool)(cp_geom_distance(&one, &two, &gap) == CP_GEOM_OK && gap.distance == 0);
}

/* Follow a trace from its first track to the edge. Return the number of its tracks, or 0. */
static uint32_t follow(const CpMeasure *m, const Filter *filter, const Exit *way, CpGeomSide line,
                       uint32_t tracks[CHAIN_MAX])
{
    for (uint32_t count = 1U; count <= (uint32_t)CHAIN_MAX; ++count) {
        if (is_out(way->edge, line)) {
            return count;
        }
        const uint32_t next = next_track(m, filter, way, &line);
        if (next == CP_BOARD_NONE || count == (uint32_t)CHAIN_MAX) {
            return 0U;
        }
        tracks[count] = next;
    }
    return 0U;
}

/* A position is on the copper of the pad in CpMeasure.shapes. */
static bool in_pad(const CpMeasure *m, CpBoardPoint at)
{
    bool inside = false;
    for (uint32_t i = 0U; i < m->shapes.shape_count; ++i) {
        inside = (bool)(inside || in_shape(&m->shapes.shapes[i], at));
    }
    return inside;
}

static void add_traces(Filter *filter, const uint32_t tracks[CHAIN_MAX], uint32_t count)
{
    for (uint32_t i = 0U; i < count && filter->trace_count < (uint32_t)TRACES_MAX; ++i) {
        filter->traces[filter->trace_count] = tracks[i];
        filter->trace_count++;
    }
}

/* The first trace from the pad in CpMeasure.shapes to this edge of the area. */
static bool find_trace(const CpMeasure *m, Filter *filter, const Exit *way)
{
    const CpBoardNet *record = &m->index->nets[way->net];
    for (uint32_t i = 0U; i < 2U * record->track_count; ++i) {
        const uint32_t track =
            m->index->net_items[record->first_item + record->pad_count + i / 2U].index;
        const CpBoardSegment *segment = &m->index->tracks[track];
        const CpGeomSide ahead = {segment->start, segment->end};
        const CpGeomSide back = {segment->end, segment->start};
        const CpGeomSide line = i % 2U == 0U ? ahead : back;
        uint32_t tracks[CHAIN_MAX] = {track};
        const uint32_t count = segment->layer == filter->own && in_pad(m, line.from)
                && track_direct(segment, way->edge, line) > LEAST_DIRECT
            ? follow(m, filter, way, line, tracks) : 0U;
        if (count > 0U) {
            add_traces(filter, tracks, count);
            return true;
        }
    }
    return false;
}

/* The distance from the pad in CpMeasure.shapes to an edge of the area. */
static int64_t edge_distance(const CpMeasure *m, CpGeomSide edge)
{
    const CpBoardPoint ends[2] = {edge.from, edge.to};
    const CpGeomShape line = {ends, 2U, 0, false};
    int64_t least = INT64_MAX;
    for (uint32_t i = 0U; i < m->shapes.shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        const bool good = (bool)(cp_geom_distance(&line, &m->shapes.shapes[i], &gap)
                                 == CP_GEOM_OK);
        least = good && gap.distance < least ? gap.distance : least;
    }
    return least;
}

/* One trace from the pad to its nearest edge does not count. All edges with this distance are
 * the nearest one. */
static void find_exit(CpMeasure *m, Filter *filter, uint32_t pad)
{
    int64_t distances[4] = {0, 0, 0, 0};
    int64_t least = INT64_MAX;
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_measure_shapes(m, pad_ref(pad), filter->own, &m->shapes)) {
        return;
    }
    for (uint32_t i = 0U; i < 4U; ++i) {
        distances[i] = edge_distance(m, edge_of(filter, i));
        least = distances[i] < least ? distances[i] : least;
    }
    bool found = false;
    for (uint32_t i = 0U; !found && i < 4U; ++i) {
        const Exit way = {edge_of(filter, i), m->index->pads[pad].net};
        found = (bool)(distances[i] - least <= (int64_t)INSET && find_trace(m, filter, &way));
    }
}

static void find_traces(CpMeasure *m, Filter *filter)
{
    filter->trace_count = 0U;
    for (uint32_t i = 0U; i < filter->pad_count; ++i) {
        const uint32_t pad = filter->first_pad + i;
        if (filter->sides[i] == 0U && m->index->pads[pad].net != CP_BOARD_NONE) {
            find_exit(m, filter, pad);
        }
    }
}

static bool is_own_trace(const Filter *filter, CpBoardRef ref)
{
    bool own = false;
    for (uint32_t i = 0U; ref.kind == CP_BOARD_KIND_TRACK && i < filter->trace_count; ++i) {
        own = (bool)(own || filter->traces[i] == ref.index);
    }
    return own;
}

/* ---- Copper that counts -------------------------------------------------------------- */

/* The part of the area in which this object must not be on the layer, or NULL for none. */
static const CpGeomShape *forbidden(const CpMeasure *m, const Filter *filter, CpBoardRef ref,
                                    CpBoardLayer layer)
{
    CpBoardFacts facts;
    const bool pad = (bool)(ref.kind == CP_BOARD_KIND_PAD);
    if (!cp_board_facts(m->index, ref, &facts) || is_own_trace(filter, ref)
        || (pad && (layer != filter->own || facts.footprint == filter->part))) {
        return NULL;
    }
    unsigned sides = sides_of(m, filter, facts.net);
    if (layer != filter->own) {
        /* A trace or a zone of a pin comes to its plated hole on each layer. */
        sides = ref.kind == CP_BOARD_KIND_VIA ? 0U : plated_sides(m, filter, facts.net);
    }
    if (sides == (unsigned)FIRST || sides == (unsigned)SECOND) {
        return &filter->halves[sides == (unsigned)FIRST ? 1 : 0];
    }
    return &filter->whole;
}

static bool look_at(CpMeasure *m, const Filter *filter, CpBoardRef ref)
{
    bool good = true;
    for (uint32_t i = 0U; good && i < m->index->copper_count; ++i) {
        const CpBoardLayer layer = (CpBoardLayer)i;
        const CpGeomShape *area = forbidden(m, filter, ref, layer);
        good = (bool)(area == NULL || cp_piece_add(m, ref, layer, area));
    }
    return good;
}

static bool find_copper(CpMeasure *m, const Filter *filter)
{
    CpBoardSearch search = {.layers = cp_measure_layer_set(cp_measure_all_layers(m))};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    cp_piece_clear(m);
    if (cp_geom_box(&filter->whole, &search.area) != CP_GEOM_OK) {
        cp_measure_geom_failed(m, CP_GEOM_OUT_OF_RANGE);
        return false;
    }
    while (cp_board_search_next(m->index, &search, &ref)) {
        if (!look_at(m, filter, ref)) {
            return false;
        }
    }
    if (cp_measure_text_near(m, search.layers, search.area)) {
        cp_measure_unknown(m, CP_MEASURE_STRANGE_TEXT,
                           "A text or another drawing on copper is possibly in the area.");
    }
    return true;
}

/* ---- The rule ------------------------------------------------------------------------ */

/* Where the piece is: the point of the shape that is nearest to the middle of the part. */
static void place_piece(CpMeasure *m, const Filter *filter, uint32_t shape)
{
    const CpMeasureCounted *kept = &m->counted[0];
    const CpBoardPoint *c = filter->corners[0];
    const CpGeomSide across = {c[0], c[2]};
    const CpBoardPoint middle = cp_geom_at(across, 0.5);
    const CpGeomShape point = {&middle, 1U, 0, false};
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    (void)cp_geom_distance(&point, &kept->shapes[shape], &gap);
    const CpMeasurePlace place = {gap.distance == 0 ? middle : gap.to, kept->layers[shape],
                                  kept->refs[shape], {CP_BOARD_KIND_FOOTPRINT, filter->part}};
    cp_measure_place(m, &place);
}

static void say_first(CpMeasure *m, const Filter *filter, uint32_t shape)
{
    const CpBoardRef part = {CP_BOARD_KIND_FOOTPRINT, filter->part};
    cp_measure_say_object(m, m->counted[0].refs[shape]);
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, m->counted[0].layers[shape]);
    cp_measure_say(m, " is in the area of ");
    cp_measure_say_object(m, part);
    cp_measure_say(m, ".");
}

static size_t count_pieces(CpMeasure *m, const Filter *filter)
{
    size_t pieces = 0U;
    if (!cp_piece_join(m)) {
        cp_measure_give_up(m, "The area has too many pieces of copper to count them.");
        return 0U;
    }
    for (uint32_t i = 0U; cp_piece_next(m, &i); ++i) {
        if (pieces == 0U) {
            say_first(m, filter, i);
        }
        pieces++;
        place_piece(m, filter, i);
    }
    return pieces;
}

void cp_protect_filter(CpMeasure *m)
{
    Filter filter = {.part = CP_BOARD_NONE};
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
    if (!read_pins(m, &filter) || !read_area(m, &filter)) {
        return;
    }
    find_traces(m, &filter);
    if (!find_copper(m, &filter)) {
        cp_measure_give_up(m, "The copper in the area is not all known.");
        return;
    }
    /* Each layer of the board was examined. */
    cp_measure_examined(m, m->index->copper_count);
    const size_t pieces = count_pieces(m, &filter);
    cp_measure_count(m, pieces);
    if (pieces == 0U && !m->answer->value.incomplete) {
        cp_measure_say(m, "No copper couples the two sides in the area of the part.");
    }
}
