#include "measure_oscillator.h"
#include "measure_piece.h"

/* Other signals beneath an oscillator and near it. */

enum {
    SUBJECT = 1 << CP_OBL_ROLE_SUBJECT,
    SERVES = 1 << CP_OBL_ROLE_SERVES,
    SIGNAL = 1 << CP_MEASURE_NET_SIGNAL,
    /* The fan-out stops at a growth below 2 nm, and the point there is a whole nanometre. */
    FAN_ERROR = 3,
    NAMES_MAX = 4
};

/* ---- Signals beneath ----------------------------------------------------------------- */

/* The first layer of the check on which the object is beneath the shape. */
static bool is_beneath(CpMeasure *m, const CpOscPlace *place, uint32_t shape, CpBoardRef ref,
                       CpMeasurePlace *found)
{
    const CpMeasureCounted *copper = &m->counted[0];
    CpGeomShapes one = copper->list;
    one.shapes = &m->counted[0].shapes[shape];
    one.shape_count = 1U;
    for (uint32_t i = 0U; i < m->index->copper_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        bool any = false;
        cp_geom_shapes_clear(&m->others);
        if ((place->layers & (1U << i)) == 0U
            || !cp_piece_shapes(m, ref, (CpBoardLayer)i, &m->others)
            || !cp_measure_list_gap(m, &one, &m->others, &gap, &any)) {
            continue;
        }
        if (any && gap.distance == 0) {
            const CpMeasurePlace better = {gap.from, (CpBoardLayer)i, copper->refs[shape], ref};
            *found = better;
            return true;
        }
    }
    return false;
}

static void say_beneath(CpMeasure *m, const CpMeasurePlace *place, uint32_t net)
{
    cp_measure_say_net(m, net);
    cp_measure_say(m, " is beneath ");
    cp_measure_say_object(m, place->one);
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, place->layer);
    cp_measure_say(m, ".");
}

/* Mark each signal beneath one shape, and count it if it has no mark. */
static void signals_beneath(CpMeasure *m, const CpOscPlace *place, uint32_t shape, size_t *count)
{
    const CpBoardSearch search = {cp_measure_layer_set(place->layers),
                                  m->counted[0].boxes[shape]};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    while (cp_board_search_next(m->index, &search, &ref)) {
        CpBoardFacts facts;
        CpMeasurePlace found;
        if (!cp_board_facts(m->index, ref, &facts) || facts.net == CP_BOARD_NONE
            || m->net_marks[facts.net] == m->last_mark
            || cp_measure_net_kind(m, facts.net) != CP_MEASURE_NET_SIGNAL
            || !is_beneath(m, place, shape, ref, &found)) {
            continue;
        }
        m->net_marks[facts.net] = m->last_mark;
        cp_measure_place(m, &found);
        if (*count < (size_t)NAMES_MAX) {
            say_beneath(m, &found, facts.net);
        }
        (*count)++;
    }
}

static size_t count_beneath(CpMeasure *m, const CpOscPlace *place)
{
    size_t count = 0U;
    cp_measure_reads_area(m, cp_measure_layer_set(place->layers), cp_osc_box(m));
    m->last_mark++;
    for (uint32_t i = 0U; i < m->counted[0].list.shape_count; ++i) {
        signals_beneath(m, place, i, &count);
    }
    return count;
}

void cp_osc_signals_beneath(CpMeasure *m)
{
    CpOscPlace place;
    if (!cp_osc_find_place(m, &place)) {
        return;
    }
    if (place.plane == (CpBoardLayer)CP_BOARD_NO_LAYER) {
        cp_osc_say_no_plane(m, &place);
    }
    cp_osc_read_areas(m);
    const size_t count = count_beneath(m, &place);
    cp_measure_count(m, count);
    if (count != 1U) {
        cp_measure_say_count(m, count, "signal");
        cp_measure_say(m, " beneath the oscillator.");
    }
}

/* ---- The distance to other signals --------------------------------------------------- */

static bool is_named_net(const CpMeasure *m, uint32_t net)
{
    const unsigned roles = (unsigned)SUBJECT | (unsigned)SERVES;
    bool found = false;
    for (uint32_t i = 0U; cp_measure_object_next(m, roles, &i); ++i) {
        found = (bool)(found || (m->objects[i].object->kind == CP_OBL_OBJECT_NET
                                 && m->objects[i].net == net));
    }
    return found;
}

static void add_chip(CpMeasure *m, uint32_t part)
{
    CpMeasureFan *fan = &m->fan;
    bool known = (bool)(part == CP_BOARD_NONE || cp_measure_is_subject_part(m, part));
    for (uint32_t i = 0U; i < fan->count; ++i) {
        known = (bool)(known || fan->parts[i] == part);
    }
    if (!known && fan->count < (uint32_t)CP_MEASURE_FAN_PARTS) {
        fan->parts[fan->count] = part;
        fan->count++;
    } else if (!known) {
        cp_measure_skipped(m, 1U);
        cp_measure_incomplete(m, "The nets of the oscillator have too many parts for this check.");
    }
}

/* The obligation does not always name the chip. So it is each other part on a net of the
 * oscillator, or on a net that the obligation names as its output. */
static void find_chips(CpMeasure *m)
{
    const unsigned roles = (unsigned)SUBJECT | (unsigned)SERVES;
    m->fan.count = 0U;
    for (uint32_t i = 0U; cp_measure_object_next(m, roles, &i); ++i) {
        const CpMeasureObject *object = &m->objects[i];
        if (object->object->role == CP_OBL_ROLE_SERVES) {
            add_chip(m, object->part);
        }
        if (object->net == CP_BOARD_NONE || !is_named_net(m, object->net)) {
            continue;
        }
        const CpBoardNet *record = &m->index->nets[object->net];
        for (uint32_t k = 0U; k < record->pad_count; ++k) {
            add_chip(m, m->index->pads[m->index->net_items[record->first_item + k].index]
                            .footprint);
        }
    }
}

/* A signal between the pads of a part is directly beneath the oscillator. */
static bool find_between(CpMeasure *m, const CpOscPlace *place)
{
    cp_osc_start_shapes(m);
    cp_osc_read_areas(m);
    if (m->counted[0].list.shape_count == 0U || count_beneath(m, place) == 0U) {
        return false;
    }
    const CpMeasureRange range = {0, 0, 0};
    cp_measure_value(m, range);
    return true;
}

static CpBoardLayer layer_of(const CpMeasure *m, CpBoardRef ref, uint32_t layers)
{
    CpBoardFacts facts;
    const bool good = cp_board_facts(m->index, ref, &facts);
    for (uint32_t i = 0U; good && i < m->index->copper_count; ++i) {
        if ((layers & (1U << i)) != 0U && cp_board_layer_has(facts.layers, (CpBoardLayer)i)) {
            return (CpBoardLayer)i;
        }
    }
    return (CpBoardLayer)CP_BOARD_NO_LAYER;
}

void cp_osc_signal_distance(CpMeasure *m)
{
    CpOscPlace place;
    CpMeasureGap gap = {.found = false};
    if (!cp_osc_find_place(m, &place) || find_between(m, &place)) {
        return;
    }
    if (place.plane == (CpBoardLayer)CP_BOARD_NO_LAYER) {
        cp_osc_say_no_plane(m, &place);
    }
    const CpMeasureNetSearch search = {
        CP_BOARD_NONE, cp_measure_layer_set(cp_measure_all_layers(m)),
        cp_measure_layer_set(place.layers), false, (unsigned)SIGNAL};
    find_chips(m);
    (void)cp_measure_subject_gap(m, &search, &gap);
    if (!gap.found) {
        cp_measure_none_found(m, "No other signal is on the layers from the oscillator to its "
                              "ground plane.");
        return;
    }
    const CpMeasureRange range = {gap.distance, gap.distance,
                                  cp_measure_gap_error(m, &gap) + (int64_t)FAN_ERROR};
    gap.layer = layer_of(m, gap.two, place.layers);
    cp_measure_value(m, range);
    cp_measure_gap_place(m, &gap);
    cp_measure_say_object(m, gap.one);
    cp_measure_say(m, " is ");
    cp_measure_say_mm(m, gap.distance);
    cp_measure_say(m, " from ");
    cp_measure_say_object(m, gap.two);
    cp_measure_say(m, " on ");
    cp_measure_say_layer(m, gap.layer);
    cp_measure_say(m, ".");
}
