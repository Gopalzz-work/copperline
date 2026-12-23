#include "measure_return.h"

/* Traces with a controlled impedance: CP_OBL_FAMILY_IMPEDANCE. The impedances are in
 * measure_groups.c. */

enum {
    ROOM = 1000000 /* More than the clearance of new copper. */
};

/* ---- The width ---------------------------------------------------------------------------- */

/* The narrowest and the widest track of the traces, or CP_BOARD_NONE. */
typedef struct {
    size_t count;
    uint32_t narrow;
    uint32_t wide;
} Widths;

/* Step through the tracks of all traces. */
typedef struct {
    uint32_t trace;
    uint32_t place;
} Step;

static uint32_t next_track(const CpMeasure *m, const CpMeasureTraces *traces, Step *step)
{
    while (step->trace < traces->count) {
        const CpBoardNet *net = &m->index->nets[traces->list[step->trace].net];
        if (step->place < net->track_count) {
            step->place++;
            return m->index->net_items[net->first_item + net->pad_count + step->place - 1U].index;
        }
        step->trace++;
        step->place = 0U;
    }
    return CP_BOARD_NONE;
}

static Widths find_widths(const CpMeasure *m, const CpMeasureTraces *traces)
{
    Widths widths = {0U, CP_BOARD_NONE, CP_BOARD_NONE};
    const CpBoardSegment *tracks = m->index->tracks;
    Step step = {0U, 0U};
    for (uint32_t i = next_track(m, traces, &step); i != CP_BOARD_NONE;
         i = next_track(m, traces, &step)) {
        widths.count++;
        if (widths.narrow == CP_BOARD_NONE || tracks[i].width < tracks[widths.narrow].width) {
            widths.narrow = i;
        }
        if (widths.wide == CP_BOARD_NONE || tracks[i].width > tracks[widths.wide].width) {
            widths.wide = i;
        }
    }
    return widths;
}

static void place_track(CpMeasure *m, uint32_t track)
{
    const CpBoardSegment *record = &m->index->tracks[track];
    const CpMeasurePlace place = {record->start, record->layer, {CP_BOARD_KIND_TRACK, track},
                                  {CP_BOARD_KIND_NONE, 0U}};
    cp_measure_place(m, &place);
}

static void trace_width(CpMeasure *m)
{
    CpMeasureTraces traces;
    if (!cp_measure_traces(m, &traces)) {
        return;
    }
    for (uint32_t i = 0U; i < traces.count; ++i) {
        (void)cp_measure_net_routed(m, traces.list[i].net);
    }
    cp_measure_skip_areas(m, &traces);
    const Widths widths = find_widths(m, &traces);
    if (widths.count == 0U) {
        return;
    }
    const int32_t narrow = m->index->tracks[widths.narrow].width;
    const int32_t wide = m->index->tracks[widths.wide].width;
    const CpMeasureRange range = {narrow, wide, 0};
    cp_measure_examined(m, widths.count);
    cp_measure_value(m, range);
    if (narrow == wide) {
        cp_measure_say(m, "All tracks are ");
        cp_measure_say_mm(m, wide);
        cp_measure_say(m, " wide.");
    } else {
        cp_measure_say(m, "The narrowest track is ");
        cp_measure_say_mm(m, narrow);
        cp_measure_say(m, " wide, and the widest one is ");
        cp_measure_say_mm(m, wide);
        cp_measure_say(m, ".");
        place_track(m, widths.narrow);
    }
    place_track(m, widths.wide);
}

/* ---- A new width -------------------------------------------------------------------------- */

static bool is_inside(const CpOblLimit *limit, int64_t width)
{
    return (bool)((!limit->has_min || width >= limit->min)
                  && (!limit->has_max || width <= limit->max));
}

/* The width of the first track inside the limit. Without one, there is no width to follow, and
 * a new route is better. */
static int32_t width_to_use(const CpMeasure *m, const CpMeasureTraces *traces,
                            const CpOblLimit *limit)
{
    int32_t width = 0;
    Step step = {0U, 0U};
    for (uint32_t i = next_track(m, traces, &step); width == 0 && i != CP_BOARD_NONE;
         i = next_track(m, traces, &step)) {
        width = is_inside(limit, m->index->tracks[i].width) ? m->index->tracks[i].width : 0;
    }
    return width;
}

/* A track can always be narrower. A wider one needs free space. */
static bool has_room(CpMeasure *m, uint32_t track, const CpMeasureEdit *edit)
{
    const CpBoardSegment *record = &m->index->tracks[track];
    const CpBoardRef ref = {CP_BOARD_KIND_TRACK, track};
    if (edit->width <= record->width) {
        return true;
    }
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_measure_shapes(m, ref, record->layer, &m->shapes) || m->shapes.shape_count != 1U
        || !cp_measure_room_read(m, cp_measure_larger_box(record->box, (int64_t)edit->width + ROOM),
                                 CP_BOARD_NONE)) {
        return false;
    }
    CpGeomShape wider = m->shapes.shapes[0];
    wider.radius = (edit->width + 1) / 2;
    CpMeasureNew copper = {.shape = &wider, .net = record->net,
                           .keepout = (unsigned)CP_BOARD_KEEPOUT_TRACKS};
    copper.layers.bits[0] = 1ULL << record->layer;
    return cp_measure_room_copper(m, &copper);
}

static bool add_edit(CpMeasure *m, uint32_t track, const CpMeasureEdit *start)
{
    if (m->fix.count >= (uint32_t)CP_MEASURE_EDITS || m->index->tracks[track].locked
        || !has_room(m, track, start)) {
        return false;
    }
    CpMeasureEdit *edit = &m->fix.edits[m->fix.count];
    *edit = *start;
    m->fix.count++;
    return cp_board_text_copy(m->index, m->index->tracks[track].source.uuid, edit->uuid,
                              sizeof edit->uuid);
}

/* Give one or two tracks outside the limit the width of the others. The prediction is for the
 * end of the range that was outside, and for the smaller end if both were. */
static void fix_width(CpMeasure *m, const CpOblLimit *limit)
{
    CpMeasureTraces traces;
    Step step = {0U, 0U};
    if (limit->scale != CP_OBL_ABSOLUTE || !cp_measure_traces(m, &traces)) {
        return;
    }
    const Widths before = find_widths(m, &traces);
    const int32_t width = width_to_use(m, &traces, limit);
    const CpMeasureEdit edit = {.kind = CP_MEASURE_EDIT_WIDTH, .width = width};
    int32_t low = width;
    int32_t high = width;
    bool good = (bool)(width > 0);
    for (uint32_t i = next_track(m, &traces, &step); good && i != CP_BOARD_NONE;
         i = next_track(m, &traces, &step)) {
        const int32_t own = m->index->tracks[i].width;
        if (is_inside(limit, own)) {
            low = own < low ? own : low;
            high = own > high ? own : high;
        } else {
            good = add_edit(m, i, &edit);
        }
    }
    m->fix.count = good ? m->fix.count : 0U;
    m->fix.predicted = good && limit->has_min
            && m->index->tracks[before.narrow].width < limit->min ? low : high;
}

/* ---- The rules ---------------------------------------------------------------------------- */

void cp_measure_impedance(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_IMPEDANCE_SINGLE:
        cp_measure_impedances(m, false);
        break;
    case CP_OBL_IMPEDANCE_DIFFERENTIAL:
        cp_measure_impedances(m, true);
        break;
    case CP_OBL_IMPEDANCE_TRACE_WIDTH:
        trace_width(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

void cp_measure_fix_impedance(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    if (rule == CP_OBL_IMPEDANCE_TRACE_WIDTH) {
        fix_width(m, limit);
    }
}
