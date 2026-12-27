#include "measure_work.h"
#include "status.h"

/* The build of the board: CP_OBL_FAMILY_STACKUP.
 *
 * Both rules read the stackup in the board file. The numbers there are exact, so the only
 * error comes from a board without a stackup. */

enum {
    /* A stackup has rounded numbers. Two lengths that differ by less are equal. */
    SAME = 1000,
    /* Without a stackup, the thickness of the board gives the distance between two layers.
     * The copper can be 17.5 to 70 um thick, and the solder mask 0 to 25 um. */
    GUESS_ERROR = 100000,
    PERCENT = 100,
    SENTENCES = 4 /* The note has no space for a sentence about each layer. */
};

/* ---- The layers with signals ------------------------------------------------------ */

/* One bit for each copper layer with a trace of a signal, and the first such trace. */
typedef struct {
    uint32_t layers;
    uint32_t track[CP_GEOM_MAX_LAYERS];
} Signals;

static void read_net(const CpMeasure *m, uint32_t net, Signals *signals)
{
    const CpBoardNet *record = &m->index->nets[net];
    for (uint32_t i = 0U; i < record->track_count; ++i) {
        const uint32_t track = m->index->net_items[record->first_item + record->pad_count + i]
                                   .index;
        const CpBoardLayer layer = m->index->tracks[track].layer;
        if (layer < (CpBoardLayer)m->index->copper_count
            && (signals->layers & (1U << layer)) == 0U) {
            signals->layers |= 1U << layer;
            signals->track[layer] = track;
        }
    }
}

static void read_signals(CpMeasure *m, Signals *signals)
{
    signals->layers = 0U;
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
    for (uint32_t i = 0U; i < m->index->net_count; ++i) {
        if (m->index->nets[i].track_count > 0U
            && cp_measure_net_kind(m, i) == CP_MEASURE_NET_SIGNAL) {
            read_net(m, i, signals);
        }
    }
}

static uint32_t count_layers(uint32_t layers)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < (uint32_t)CP_GEOM_MAX_LAYERS; ++i) {
        count += (layers >> i) & 1U;
    }
    return count;
}

/* ---- The distance to a plane ------------------------------------------------------- */

/* The nearest plane layer other than this one, or CP_BOARD_NONE. */
static uint32_t nearest_plane(const CpMeasure *m, uint32_t planes, uint32_t layer)
{
    uint32_t best = CP_BOARD_NONE;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if (i != layer && (planes & (1U << i)) != 0U
            && (best == CP_BOARD_NONE || cp_measure_stack_between(&m->stack, layer, i)
                                             < cp_measure_stack_between(&m->stack, layer, best))) {
            best = i;
        }
    }
    return best;
}

/* The signal layer that is farthest from its plane. plane is CP_BOARD_NONE for a layer
 * without one, which is always the worst. */
typedef struct {
    uint32_t layer;
    uint32_t plane;
    int64_t distance;
} Farthest;

static Farthest find_farthest(const CpMeasure *m, const Signals *signals, uint32_t planes)
{
    Farthest worst = {CP_BOARD_NONE, CP_BOARD_NONE, -1};
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        if ((signals->layers & (1U << i)) == 0U) {
            continue;
        }
        const uint32_t plane = nearest_plane(m, planes, i);
        if (plane == CP_BOARD_NONE) {
            const Farthest none = {i, CP_BOARD_NONE, 0};
            return none;
        }
        const int64_t distance = cp_measure_stack_between(&m->stack, i, plane);
        if (distance > worst.distance) {
            worst.layer = i;
            worst.plane = plane;
            worst.distance = distance;
        }
    }
    return worst;
}

static void say_farthest(CpMeasure *m, const Farthest *worst)
{
    const double part = m->filled[worst->plane] / (double)m->outline.area;
    cp_measure_say_layer(m, (CpBoardLayer)worst->layer);
    cp_measure_say(m, " has traces of signals and is ");
    cp_measure_say_mm(m, worst->distance);
    cp_measure_say(m, " from the nearest plane layer ");
    cp_measure_say_layer(m, (CpBoardLayer)worst->plane);
    cp_measure_say(m, ".");
    cp_measure_say_layer(m, (CpBoardLayer)worst->plane);
    cp_measure_say(m, " has filled copper on ");
    cp_text_uint(&m->note, (unsigned long long)(part * (double)PERCENT));
    cp_measure_say(m, " % of the board.");
}

static void place_trace(CpMeasure *m, const Signals *signals, uint32_t layer)
{
    const CpBoardSegment *track = &m->index->tracks[signals->track[layer]];
    const CpMeasurePlace place = {track->start, (CpBoardLayer)layer,
                                  {CP_BOARD_KIND_TRACK, signals->track[layer]},
                                  {CP_BOARD_KIND_NONE, 0U}};
    cp_measure_place(m, &place);
}

/* Without a stackup, only the distance between two layers is known. */
static int64_t stack_error(CpMeasure *m)
{
    if (m->stack.stated) {
        return 0;
    }
    if (m->stack.copper_count > 2U) {
        m->answer->value.estimate = true;
        cp_measure_say(m, "The board file has no stackup, so the distance is only an estimate.");
        return 0;
    }
    cp_measure_say(m, "The board file has no stackup. The distance comes from the thickness of "
                      "the board.");
    return (int64_t)GUESS_ERROR;
}

static void plane_distance(CpMeasure *m)
{
    Signals signals;
    read_signals(m, &signals);
    uint32_t planes = 0U;
    const bool known = cp_measure_plane_layers(m, &planes);
    cp_measure_examined(m, count_layers(signals.layers));
    if (signals.layers == 0U) {
        cp_measure_say(m, "No layer has a trace of a signal.");
        return;
    }
    if (!known) {
        return;
    }
    const Farthest worst = find_farthest(m, &signals, planes);
    place_trace(m, &signals, worst.layer);
    if (worst.plane == CP_BOARD_NONE) {
        cp_measure_absent(m, "There is no plane layer for the traces of signals on ");
        cp_measure_say_layer(m, (CpBoardLayer)worst.layer);
        cp_measure_say(m, ". A plane layer has filled copper on a quarter of the board.");
        return;
    }
    say_farthest(m, &worst);
    const CpMeasureRange range = {worst.distance, worst.distance, stack_error(m)};
    cp_measure_value(m, range);
    m->answer->facts.has_plane_height = true;
    m->answer->facts.plane_height = worst.distance;
}

/* ---- The two halves of the board ---------------------------------------------------- */

static bool same_length(int64_t one, int64_t two)
{
    const int64_t change = one > two ? one - two : two - one;
    return (bool)(change <= (int64_t)SAME);
}

/* The insulation above a layer, or below it. */
static int64_t insulation(const CpMeasureStack *stack, uint32_t layer, bool below)
{
    int64_t sum = 0;
    for (uint32_t i = 0U; i < stack->sheet_count; ++i) {
        sum += (bool)(stack->sheets[i].above >= layer) == below ? stack->sheets[i].thickness : 0;
    }
    return sum;
}

/* The layer on the other side of the middle at the same distance, or CP_BOARD_NONE. The
 * layer in the middle is its own partner. Only the insulation counts for the distance.
 * Otherwise thick copper on one layer moves the middle, and then no layer has a partner. */
static uint32_t opposite_layer(const CpMeasure *m, uint32_t layer)
{
    const CpMeasureStack *stack = &m->stack;
    const int64_t above = insulation(stack, layer, false);
    for (uint32_t i = 0U; stack->copper_count > 1U && i < stack->copper_count; ++i) {
        if (same_length(above, insulation(stack, i, true))) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

typedef enum {
    PAIR_EQUAL = 0,
    PAIR_ALONE = 1,
    PAIR_THICKNESS = 2,
    PAIR_PLANE = 3
} PairState;

/* A layer and the one on the other side of the middle. */
typedef struct {
    uint32_t layer;
    uint32_t other;
    PairState state;
} LayerPair;

static LayerPair compare_layers(const CpMeasure *m, uint32_t planes, uint32_t layer)
{
    LayerPair pair = {layer, opposite_layer(m, layer), PAIR_EQUAL};
    if (pair.other == CP_BOARD_NONE) {
        pair.state = PAIR_ALONE;
    } else if (!same_length(m->stack.copper[layer], m->stack.copper[pair.other])) {
        pair.state = PAIR_THICKNESS;
    } else if (((planes >> layer) & 1U) != ((planes >> pair.other) & 1U)) {
        pair.state = PAIR_PLANE;
    }
    return pair;
}

static void say_pair(CpMeasure *m, const LayerPair *pair)
{
    static const char *const texts[] = {
        "", " has no layer at the same distance from the middle of the board on the other side.",
        ": its copper has another thickness.", ": only one of the two is a plane layer."};
    cp_measure_say_layer(m, (CpBoardLayer)pair->layer);
    if (pair->state != PAIR_ALONE) {
        cp_measure_say(m, " is not equal to ");
        cp_measure_say_layer(m, (CpBoardLayer)pair->other);
    }
    cp_measure_say(m, texts[pair->state]);
}

/* The planes without an outer layer with traces of signals, because it has no complete plane. */
static bool inner_planes(CpMeasure *m, uint32_t *planes)
{
    Signals signals;
    const uint32_t outer = 1U | (1U << (m->index->copper_count - 1U));
    if (!cp_measure_plane_layers(m, planes)) {
        return false;
    }
    read_signals(m, &signals);
    *planes &= ~(outer & signals.layers);
    return true;
}

static void asymmetry(CpMeasure *m)
{
    const uint32_t count = m->stack.copper_count;
    uint32_t planes = 0U;
    uint32_t different = 0U;
    cp_measure_examined(m, count);
    /* With two layers, each one can have another part of the circuit. */
    if (count > 2U && !inner_planes(m, &planes)) {
        return;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        const LayerPair pair = compare_layers(m, planes, i);
        if (pair.state != PAIR_EQUAL) {
            different++;
            cp_measure_layer_place(m, (CpBoardLayer)i);
        }
        if (pair.state != PAIR_EQUAL && different <= (uint32_t)SENTENCES) {
            say_pair(m, &pair);
        }
    }
    cp_measure_count(m, different);
    if (!m->stack.stated) {
        cp_measure_incomplete(m, "The board file has no stackup, so the thickness of the copper "
                                 "is not known.");
    }
}

/* ---- The rules ------------------------------------------------------------------------ */

void cp_measure_stackup(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_STACKUP_PLANE_DISTANCE:
        plane_distance(m);
        break;
    case CP_OBL_STACKUP_ASYMMETRY:
        asymmetry(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

/* An edit of the layout cannot change the stackup. */
void cp_measure_fix_stackup(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    (void)m;
    (void)rule;
    (void)limit;
}
