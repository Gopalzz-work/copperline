#include "measure_work.h"
#include <math.h>
#include "geom_math.h"

/* Converters with switched current: CP_OBL_FAMILY_SWITCHING.
 *
 * The subjects of a loop are pads in the order of the current: capacitor, switch, low
 * switch, ground, and back to the capacitor. The loop is one closed line through the middle
 * of each pad: the shortest way along the copper between two parts, and a straight line
 * between two pads of one part. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    LOOP_PINS = 16,
    LOOP_PADS = 128, /* All pads of all pins of one loop. */
    NODE_NETS = 8
};

/* ---- The pins of a loop ---------------------------------------------------------------- */

/* The pins in the order of the loop. A pin can have more than one pad: those of pin i are at
 * first[i] up to first[i + 1]. */
typedef struct {
    uint32_t pads[LOOP_PADS];
    CpBoardPoint middles[LOOP_PADS];
    uint32_t first[LOOP_PINS + 1];
    uint32_t count;
} Ring;

/* One pad for each pin. */
typedef struct {
    uint32_t pads[LOOP_PINS];
    CpBoardPoint middles[LOOP_PINS];
    double sum; /* Of the straight distances from one middle to the next. */
} Choice;

/* A way along the copper from one part to the next. change is the first place where it goes
 * to another layer. */
typedef struct {
    CpBoardPoint change;
    double length;
    int64_t error;
    uint32_t layers;
    bool used;
} Piece;

/* A complete loop. pieces[i] starts at pad i. */
typedef struct {
    bool found;
    Choice choice;
    Piece pieces[LOOP_PINS];
    double length;
    int64_t error;
} Loop;

static uint32_t part_of(const CpMeasure *m, uint32_t pad)
{
    return m->index->pads[pad].footprint;
}

static CpBoardRef pad_ref(uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    return ref;
}

static uint32_t after(const Ring *ring, uint32_t pin)
{
    return pin + 1U < ring->count ? pin + 1U : 0U;
}

static uint32_t first_pad(const Ring *ring, uint32_t pin)
{
    return ring->pads[ring->first[pin]];
}

/* Put a pad at a place in the list. The middle is that of its copper, so it is on the copper
 * also if the hole of the pad is beside its middle. */
static bool set_pad(CpMeasure *m, Ring *ring, uint32_t place, CpBoardRef pad)
{
    CpGeomPort ports[CP_GEOM_MAX_LAYERS];
    uint32_t count = 0U;
    const CpGeomStatus status = cp_geom_board_ports(m->index, pad, &m->others, ports,
                                                    (uint32_t)CP_GEOM_MAX_LAYERS, &count);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status);
        return false;
    }
    ring->pads[place] = pad.index;
    ring->middles[place] = count > 0U ? ports[0].at : m->index->pads[pad.index].position;
    return true;
}

/* Add one pin with its pads. */
static bool add_pin(CpMeasure *m, const CpMeasureObject *object, Ring *ring)
{
    uint32_t used = ring->first[ring->count];
    if (object->object->kind != CP_OBL_OBJECT_PIN) {
        cp_measure_incomplete(m, "The loop needs the name of each pad, in the order of the "
                                 "current.");
        return false;
    }
    for (uint32_t pad = 0U; cp_measure_pad_next(m, object, &pad); ++pad) {
        if (used >= (uint32_t)LOOP_PADS) {
            cp_measure_incomplete(m, "The pins of the loop have too many pads.");
            return false;
        }
        if (!set_pad(m, ring, used, pad_ref(pad))) {
            return false;
        }
        used++;
    }
    ring->count++;
    ring->first[ring->count] = used;
    return true;
}

/* Read the pins. Without one of them there is no loop to measure. */
static bool read_ring(CpMeasure *m, Ring *ring)
{
    cp_measure_zero(ring, sizeof *ring);
    if (m->answer->value.object_missing) {
        return false;
    }
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        if (ring->count >= (uint32_t)LOOP_PINS) {
            cp_measure_incomplete(m, "The loop has too many pins.");
            return false;
        }
        if (!add_pin(m, &m->objects[i], ring)) {
            return false;
        }
    }
    if (ring->count < 2U) {
        cp_measure_incomplete(m, "A loop needs at least two pads.");
        return false;
    }
    return true;
}

/* Two pins that follow each other are in one part or on one net. */
static bool is_ring(CpMeasure *m, const Ring *ring)
{
    bool ways = false;
    for (uint32_t i = 0U; i < ring->count; ++i) {
        const uint32_t one = first_pad(ring, i);
        const uint32_t two = first_pad(ring, after(ring, i));
        const bool same_part = (bool)(part_of(m, one) == part_of(m, two));
        const uint32_t net = m->index->pads[one].net;
        if (!same_part && (net == CP_BOARD_NONE || net != m->index->pads[two].net)) {
            cp_measure_say_object(m, pad_ref(one));
            cp_measure_say(m, " and ");
            cp_measure_say_object(m, pad_ref(two));
            cp_measure_incomplete(m, " follow each other in the loop, but they have neither "
                                     "the same net nor the same part.");
            return false;
        }
        ways = (bool)(ways || !same_part);
    }
    if (!ways) {
        cp_measure_incomplete(m, "All pads of the loop are in one part.");
    }
    return ways;
}

/* ---- One pad for each pin ---------------------------------------------------------------- */

static double apart(CpBoardPoint one, CpBoardPoint two)
{
    const CpGeomSide side = {one, two};
    return cp_geom_span(side);
}

/* The work of the search below: the smallest sum up to each pad, and the pad before it. */
typedef struct {
    double sums[LOOP_PADS];
    uint16_t before[LOOP_PADS];
} Search;

/* Go from the pads of one pin to pad k of the next one. */
static void step_pad(const Ring *ring, uint32_t pin, Search *search, uint32_t k)
{
    search->sums[k] = INFINITY;
    search->before[k] = 0U;
    for (uint32_t i = ring->first[pin]; i < ring->first[pin + 1U]; ++i) {
        const double sum = search->sums[i] + apart(ring->middles[i], ring->middles[k]);
        if (sum < search->sums[k]) {
            search->sums[k] = sum;
            search->before[k] = (uint16_t)i;
        }
    }
}

/* Keep the pads that end at this pad of the last pin. */
static void keep_choice(const Ring *ring, const Search *search, uint32_t last, Choice *choice)
{
    uint32_t place = last;
    for (uint32_t i = ring->count; i > 0U; --i) {
        choice->pads[i - 1U] = ring->pads[place];
        choice->middles[i - 1U] = ring->middles[place];
        place = i > 1U ? search->before[place] : place;
    }
}

/* The best pads if the first pin uses the pad at the place start. */
static void choose_from(const Ring *ring, uint32_t start, Choice *choice)
{
    Search search;
    for (uint32_t i = 0U; i < ring->first[1]; ++i) {
        search.sums[i] = i == start ? 0.0 : INFINITY;
        search.before[i] = 0U;
    }
    for (uint32_t pin = 0U; pin + 1U < ring->count; ++pin) {
        for (uint32_t k = ring->first[pin + 1U]; k < ring->first[pin + 2U]; ++k) {
            step_pad(ring, pin, &search, k);
        }
    }
    for (uint32_t i = ring->first[ring->count - 1U]; i < ring->first[ring->count]; ++i) {
        const double sum = search.sums[i]
            + apart(ring->middles[i], ring->middles[start]);
        if (sum < choice->sum) {
            choice->sum = sum;
            keep_choice(ring, &search, i, choice);
        }
    }
}

/* Choose the pads with the smallest sum of the straight distances. The current uses all pads
 * of a pin, so the nearest ones show the size of the loop. */
static void choose_pads(const Ring *ring, Choice *choice)
{
    cp_measure_zero(choice, sizeof *choice);
    choice->sum = INFINITY;
    for (uint32_t start = 0U; start < ring->first[1]; ++start) {
        choose_from(ring, start, choice);
    }
}

/* ---- The length of one loop ----------------------------------------------------------- */

/* The way from pad i to the next pad. found is false if no copper connects them. */
static bool read_piece(CpMeasure *m, const Choice *choice, const Ring *ring, uint32_t i,
                       Piece *piece)
{
    CpMeasureWay way;
    if (!cp_measure_middle_way(m, pad_ref(choice->pads[i]),
                               pad_ref(choice->pads[after(ring, i)]), &way)) {
        return false;
    }
    piece->used = way.found;
    if (!way.found) {
        return true;
    }
    piece->length = (double)way.length;
    piece->error = way.error;
    piece->layers = way.layers;
    for (uint32_t k = way.stop_count - 1U; k > 0U; --k) {
        if (m->stops[k - 1U].layer != m->stops[k].layer) {
            piece->change = m->stops[k].at;
        }
    }
    return true;
}

/* Measure the loop through these pads. Return false if the measurement cannot go on. */
static bool measure_loop(CpMeasure *m, const Ring *ring, Loop *loop)
{
    loop->found = true;
    loop->length = 0.0;
    loop->error = 0;
    cp_measure_zero(loop->pieces, sizeof loop->pieces);
    for (uint32_t i = 0U; loop->found && i < ring->count; ++i) {
        const uint32_t next = after(ring, i);
        if (part_of(m, loop->choice.pads[i]) == part_of(m, loop->choice.pads[next])) {
            loop->length += apart(loop->choice.middles[i], loop->choice.middles[next]);
            continue;
        }
        if (!read_piece(m, &loop->choice, ring, i, &loop->pieces[i])) {
            return false;
        }
        loop->found = loop->pieces[i].used;
        loop->length += loop->pieces[i].length;
        loop->error += loop->pieces[i].error;
    }
    return true;
}

/* ---- Capacitors in parallel ------------------------------------------------------------- */

/* The two pads of a capacitor that follow each other in the loop. */
typedef struct {
    uint32_t pin;
    uint32_t part;
    uint32_t net;
    uint32_t other;
} Position;

/* The part is a capacitor with two pads. */
static bool is_capacitor(CpMeasure *m, uint32_t part)
{
    if (part == CP_BOARD_NONE || m->index->footprints[part].pad_count != 2U) {
        return false;
    }
    cp_measure_reads_part(m, part);
    return cp_measure_reference_is(m, part, "C,");
}

static bool is_fitted(const CpMeasure *m, uint32_t part)
{
    return (bool)((m->index->footprints[part].attributes
                   & (uint32_t)CP_BOARD_FOOTPRINT_DNP) == 0U);
}

/* Pin i and the next one are the two pads of a capacitor. */
static bool find_position(CpMeasure *m, const Ring *ring, uint32_t i, Position *at)
{
    const uint32_t next = after(ring, i);
    const uint32_t one = first_pad(ring, i);
    const uint32_t two = first_pad(ring, next);
    const Position found = {i, part_of(m, one), m->index->pads[one].net,
                            m->index->pads[two].net};
    *at = found;
    return (bool)(part_of(m, two) == found.part && one != two
                  && ring->first[i + 1U] - ring->first[i] == 1U
                  && ring->first[next + 1U] - ring->first[next] == 1U
                  && found.net != CP_BOARD_NONE && found.other != CP_BOARD_NONE
                  && found.net != found.other && is_capacitor(m, found.part));
}

/* The part has other pins of the loop, so it cannot be at this position too. */
static bool is_elsewhere(const CpMeasure *m, const Position *at, uint32_t part, const Ring *ring)
{
    bool found = false;
    for (uint32_t i = 0U; i < ring->count; ++i) {
        found = (bool)(found || (i != at->pin && i != after(ring, at->pin)
                                 && part_of(m, first_pad(ring, i)) == part));
    }
    return found;
}

/* Put another capacitor into the loop, if it is in parallel and is fitted. */
static bool exchange(CpMeasure *m, const Position *at, uint32_t part, Ring *ring)
{
    if (!is_capacitor(m, part) || !is_fitted(m, part) || is_elsewhere(m, at, part, ring)) {
        return false;
    }
    const uint32_t first = m->index->footprints[part].first_pad;
    const bool turned = (bool)(m->index->pads[first].net == at->other);
    const uint32_t one = turned ? first + 1U : first;
    const uint32_t two = turned ? first : first + 1U;
    if (m->index->pads[one].net != at->net || m->index->pads[two].net != at->other) {
        return false;
    }
    return (bool)(set_pad(m, ring, ring->first[at->pin], pad_ref(one))
                  && set_pad(m, ring, ring->first[after(ring, at->pin)], pad_ref(two)));
}

/* The part of the pad number i of the net with fewer pads. */
static bool next_part(const CpMeasure *m, const Position *at, uint32_t i, uint32_t *part)
{
    const CpBoardNet *one = &m->index->nets[at->net];
    const CpBoardNet *two = &m->index->nets[at->other];
    const CpBoardNet *record = one->pad_count <= two->pad_count ? one : two;
    if (i >= record->pad_count) {
        return false;
    }
    *part = part_of(m, m->index->net_items[record->first_item + i].index);
    return true;
}

/* The capacitor with the smallest straight distances. Its loop is probably the shortest, and
 * then most of the others need no search for a way. */
static uint32_t nearest_part(CpMeasure *m, const Position *at, Ring *ring)
{
    Choice choice;
    double best = INFINITY;
    uint32_t nearest = at->part;
    uint32_t part = 0U;
    for (uint32_t i = 0U; next_part(m, at, i, &part); ++i) {
        if (exchange(m, at, part, ring)) {
            choose_pads(ring, &choice);
            nearest = choice.sum < best ? part : nearest;
            best = fmin(best, choice.sum);
        }
    }
    return nearest;
}

/* Measure the loop with this capacitor, and keep it if it is the shortest. */
static bool try_part(CpMeasure *m, const Position *at, uint32_t part, Ring *ring, Loop *best)
{
    Loop next;
    if (!exchange(m, at, part, ring)) {
        return true;
    }
    choose_pads(ring, &next.choice);
    if (best->found && next.choice.sum >= best->length) {
        return true;
    }
    if (!measure_loop(m, ring, &next)) {
        return false;
    }
    if (next.found && (!best->found || next.length < best->length)) {
        *best = next;
    }
    return true;
}

/* The loop with the capacitor that makes it the shortest. */
static bool best_capacitor(CpMeasure *m, const Position *at, Ring *ring, Loop *best)
{
    uint32_t part = 0U;
    cp_measure_reads_net(m, at->net);
    cp_measure_reads_net(m, at->other);
    const uint32_t nearest = nearest_part(m, at, ring);
    if (!try_part(m, at, nearest, ring, best)) {
        return false;
    }
    for (uint32_t i = 0U; next_part(m, at, i, &part); ++i) {
        if (part != nearest && !try_part(m, at, part, ring, best)) {
            return false;
        }
    }
    return (bool)(!best->found
                  || exchange(m, at, part_of(m, best->choice.pads[at->pin]), ring));
}

/* Measure the loop, for each capacitor in it with those in parallel. */
static bool measure_best(CpMeasure *m, Ring *ring, Loop *best)
{
    uint32_t capacitors = 0U;
    for (uint32_t i = 0U; i < ring->count; ++i) {
        Position at;
        if (!find_position(m, ring, i, &at)) {
            continue;
        }
        best->found = false;
        capacitors++;
        if (!best_capacitor(m, &at, ring, best)) {
            return false;
        }
    }
    if (capacitors > 0U) {
        return true;
    }
    choose_pads(ring, &best->choice);
    return measure_loop(m, ring, best);
}

/* Find the loop of the current. Return false without one, with the reason in the answer. */
static bool find_loop(CpMeasure *m, Ring *ring, Loop *best)
{
    cp_measure_zero(best, sizeof *best);
    if (!read_ring(m, ring) || !is_ring(m, ring) || !measure_best(m, ring, best)) {
        return false;
    }
    cp_measure_examined(m, 1U);
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        cp_measure_compared(m, &m->objects[i]); /* The ring has a pin of each one. */
    }
    if (!best->found) {
        cp_measure_incomplete(m, "The copper does not connect the pads of the loop, or no "
                                 "capacitor of the loop is fitted.");
    }
    return best->found;
}

/* ---- The rules of the loop --------------------------------------------------------------- */

static void say_loop(CpMeasure *m, const Ring *ring, const Loop *loop)
{
    cp_measure_say(m, "The loop is ");
    for (uint32_t i = 0U; i < ring->count; ++i) {
        cp_measure_say_object(m, pad_ref(loop->choice.pads[i]));
        cp_measure_say(m, i + 1U < ring->count ? ", " : ". ");
    }
}

static CpBoardLayer first_layer(uint32_t layers)
{
    CpBoardLayer layer = 0U;
    while (layer < (CpBoardLayer)CP_GEOM_MAX_LAYERS && (layers & (1U << layer)) == 0U) {
        layer++;
    }
    return layer;
}

/* The longest way that is not in done, or CP_BOARD_NONE. */
static uint32_t longest_way(const Ring *ring, const Loop *loop, uint32_t done)
{
    uint32_t longest = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < ring->count; ++i) {
        if (loop->pieces[i].used && (done & (1U << i)) == 0U
            && (longest == CP_BOARD_NONE
                || loop->pieces[i].length > loop->pieces[longest].length)) {
            longest = i;
        }
    }
    return longest;
}

/* The place of the way that starts at a pin. */
static CpMeasurePlace place_of(const Ring *ring, const Loop *loop, uint32_t pin)
{
    const CpMeasurePlace place = {loop->choice.middles[pin], first_layer(loop->pieces[pin].layers),
                                  pad_ref(loop->choice.pads[pin]),
                                  pad_ref(loop->choice.pads[after(ring, pin)])};
    return place;
}

/* The longest way first, and then each shorter one. */
static void place_ways(CpMeasure *m, const Ring *ring, const Loop *loop)
{
    uint32_t done = 0U;
    uint32_t next = longest_way(ring, loop, done);
    if (next == CP_BOARD_NONE) {
        return;
    }
    const CpMeasurePlace first = place_of(ring, loop, next);
    cp_measure_say(m, "Its longest way is ");
    cp_measure_say_mm(m, (int64_t)(loop->pieces[next].length + 0.5));
    cp_measure_say(m, " from ");
    cp_measure_say_object(m, first.one);
    cp_measure_say(m, " to ");
    cp_measure_say_object(m, first.two);
    cp_measure_say(m, ".");
    while (next != CP_BOARD_NONE) {
        const CpMeasurePlace place = place_of(ring, loop, next);
        cp_measure_place(m, &place);
        done |= 1U << next;
        next = longest_way(ring, loop, done);
    }
}

static void loop_length(CpMeasure *m)
{
    Ring ring;
    Loop loop;
    if (!find_loop(m, &ring, &loop)) {
        return;
    }
    const int64_t length = (int64_t)(loop.length + 0.5);
    /* The errors of the ways, and the rounding of each middle to a nanometre. */
    const CpMeasureRange range = {length, length, loop.error + 2 * (int64_t)ring.count};
    cp_measure_value(m, range);
    say_loop(m, &ring, &loop);
    place_ways(m, &ring, &loop);
}

static void loop_layers(CpMeasure *m)
{
    Ring ring;
    Loop loop;
    uint32_t layers = 0U;
    size_t count = 0U;
    if (!find_loop(m, &ring, &loop)) {
        return;
    }
    for (uint32_t i = 0U; i < ring.count; ++i) {
        const Piece *piece = &loop.pieces[i];
        const uint32_t own = piece->layers; /* 0 if both pads are in one part. */
        layers |= own;
        if ((own & (own - 1U)) != 0U) {
            CpMeasurePlace place = place_of(&ring, &loop, i);
            place.at = piece->change;
            cp_measure_place(m, &place);
        }
    }
    say_loop(m, &ring, &loop);
    cp_measure_say(m, "It uses ");
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if ((layers & (1U << i)) != 0U) {
            cp_measure_say(m, count > 0U ? " and " : "");
            cp_measure_say_layer(m, (CpBoardLayer)i);
            count++;
        }
    }
    cp_measure_say(m, ".");
    cp_measure_count(m, count);
}

/* ---- The area of the switch node ------------------------------------------------------ */

/* The outline of some shapes: all of it, and the part that is round. */
typedef struct {
    double all;
    double round;
} Outline;

static const double PI = 3.14159265358979323846;

static void add_outline(const CpGeomShape *shape, Outline *outline)
{
    double length = 0.0;
    for (uint32_t i = 0U; i + 1U < shape->count; ++i) {
        length += apart(shape->points[i], shape->points[i + 1U]);
    }
    const double ends = 2.0 * PI * (double)shape->radius;
    /* An arc is a line with more than two points. Both of its sides are round. */
    outline->round += ends + (shape->count > 2U && !shape->filled ? 2.0 * length : 0.0);
    outline->all += ends + 2.0 * length;
}

/* The outlines of all objects of the net on the layer of the place. The place gets the first
 * object that has copper there. */
static bool read_outline(CpMeasure *m, uint32_t net, CpMeasurePlace *place, Outline *outline)
{
    const CpBoardNet *record = &m->index->nets[net];
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        cp_geom_shapes_clear(&m->shapes);
        if (!cp_measure_shapes(m, ref, place->layer, &m->shapes)) {
            return false;
        }
        if (m->shapes.shape_count > 0U && place->one.kind == CP_BOARD_KIND_NONE) {
            place->at = m->shapes.shapes[0].points[0];
            place->one = ref;
        }
        for (uint32_t k = 0U; k < m->shapes.shape_count; ++k) {
            add_outline(&m->shapes.shapes[k], outline);
        }
    }
    return true;
}

/* The nets of the subjects, each one time. */
typedef struct {
    uint32_t nets[NODE_NETS];
    uint32_t count;
} Nets;

static bool read_nets(CpMeasure *m, Nets *nets)
{
    nets->count = 0U;
    for (uint32_t i = 0U; cp_measure_object_next(m, (unsigned)SUBJECT, &i); ++i) {
        const uint32_t net = m->objects[i].net;
        bool known = false;
        for (uint32_t k = 0U; k < nets->count; ++k) {
            known = (bool)(known || nets->nets[k] == net);
        }
        if (net == CP_BOARD_NONE || (!known && nets->count >= (uint32_t)NODE_NETS)) {
            cp_measure_incomplete(m, "A subject has no net, or there are too many nets.");
            return false;
        }
        if (!known) {
            nets->nets[nets->count] = net;
            nets->count++;
        }
    }
    return (bool)(nets->count > 0U);
}

/* The sums over all layers, in square nanometres. */
typedef struct {
    double area;
    double error;
} Area;

/* Add the area of one net on one layer. */
static bool add_area(CpMeasure *m, uint32_t net, CpBoardLayer layer, Area *sum)
{
    CpMeasurePlace place = {{0, 0}, layer, {CP_BOARD_KIND_NONE, 0U}, {CP_BOARD_KIND_NONE, 0U}};
    Outline outline = {0.0, 0.0};
    const CpGeomMesh *mesh = cp_measure_mesh(m, net, layer);
    if (mesh == NULL || !read_outline(m, net, &place, &outline)) {
        return false;
    }
    if (mesh->area == 0) {
        return true;
    }
    cp_measure_examined(m, 1U);
    cp_measure_compared_net(m, net);
    cp_measure_place(m, &place);
    /* Lines take the place of round edges, and each corner is on a grid: see geom.h. */
    sum->error += outline.round * (double)CP_GEOM_ROUND_ERROR_NM
        + outline.all * (double)CP_GEOM_GRID_ERROR_NM;
    sum->area += (double)mesh->area;
    cp_measure_say_net(m, net);
    cp_measure_say(m, " has ");
    cp_measure_say_value(m, (int64_t)((double)mesh->area / 1e6 + 0.5), " mm2");
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, layer);
    cp_measure_say(m, ".");
    return true;
}

/* Add the area of one net on all layers. */
static bool add_net(CpMeasure *m, uint32_t net, Area *sum)
{
    bool good = true;
    for (uint32_t i = 0U; good && i < m->index->copper_count; ++i) {
        good = add_area(m, net, (CpBoardLayer)i, sum);
    }
    /* The missing traces of a net add copper. */
    return (bool)(good && cp_measure_routed(m, net));
}

static void node_area(CpMeasure *m)
{
    Nets nets = {.count = 0U};
    Area sum = {0.0, 0.0};
    bool good = true;
    if (!read_nets(m, &nets)) {
        return;
    }
    for (uint32_t i = 0U; i < nets.count; ++i) {
        good = (bool)(add_net(m, nets.nets[i], &sum) && good);
    }
    if (m->answer->value.examined == 0U) {
        cp_measure_incomplete(m, "The net has no copper.");
        return;
    }
    if (!good && !m->answer->value.incomplete) {
        cp_measure_incomplete(m, "Not all copper of the net is known.");
    }
    const int64_t value = (int64_t)(sum.area / 1e6 + 0.5);
    const CpMeasureRange range = {value, value, (int64_t)ceil(sum.error / 1e6) + 1};
    cp_measure_value(m, range);
}

/* ---- The family --------------------------------------------------------------------------- */

void cp_measure_switching(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_SWITCHING_LOOP_LENGTH:
        loop_length(m);
        break;
    case CP_OBL_SWITCHING_LOOP_LAYERS:
        loop_layers(m);
        break;
    case CP_OBL_SWITCHING_NODE_AREA:
        node_area(m);
        break;
    case CP_OBL_SWITCHING_FEEDBACK_DISTANCE:
        cp_measure_feedback(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

/* A shorter loop or a smaller node needs new traces, and this is work for a person or an
 * agent. So there is no fix. */
void cp_measure_fix_switching(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    (void)m;
    (void)rule;
    (void)limit;
}
