#include "measure_pair.h"
#include "measure_return.h"

/* Traces with a controlled impedance: CP_OBL_FAMILY_IMPEDANCE. The impedances are in
 * measure_groups.c. */

/* ---- The width ---------------------------------------------------------------------------- */

/* The narrowest and the widest track of the traces, or CP_BOARD_NONE. */
typedef struct {
    size_t count;
    uint32_t narrow;
    uint32_t wide;
} Widths;

/* Step through the tracks of all traces. A track in a wider one has no edge, so it is no part of the width. */
typedef struct {
    uint32_t trace;
    uint32_t place;
} Step;

static uint32_t next_track(const CpMeasure *m, const CpMeasureTraces *traces, Step *step)
{
    while (step->trace < traces->count) {
        const CpBoardNet *net = &m->index->nets[traces->list[step->trace].net];
        if (step->place >= net->track_count) {
            step->trace++;
            step->place = 0U;
            continue;
        }
        const CpBoardRef ref = m->index->net_items[net->first_item + net->pad_count + step->place];
        step->place++;
        if (!cp_measure_is_hidden(m->index, ref)) {
            return ref.index;
        }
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

/* Give the tracks outside the limit the width of the others: up to CP_MEASURE_EDITS of them. The
 * prediction is for the end of the range that was outside, and for the smaller end if both were. */
static void fix_width(CpMeasure *m, const CpOblLimit *limit)
{
    CpMeasureTraces traces;
    Step step = {0U, 0U};
    if (limit->scale != CP_OBL_ABSOLUTE || !cp_measure_traces(m, &traces)) {
        return;
    }
    const Widths before = find_widths(m, &traces);
    const int32_t width = width_to_use(m, &traces, limit);
    CpMeasureWidths widths = {.count = 0U};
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
            const CpBoardRef track = {CP_BOARD_KIND_TRACK, i};
            good = cp_measure_widths_add(m, &widths, track, width);
        }
    }
    if (good && cp_measure_widths_fix(m, &widths)) {
        m->fix.predicted = limit->has_min
                && m->index->tracks[before.narrow].width < limit->min ? low : high;
    }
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
