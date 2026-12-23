#include "measure_isolation.h"

/* Clearance and creepage between two sides: CP_OBL_FAMILY_ISOLATION. This file has the
 * clearance. */

/* The first copper layer that both objects have, or no layer. */
static CpBoardLayer common_layer(const CpMeasure *m, CpBoardRef one, CpBoardRef two)
{
    CpBoardLayer common = (CpBoardLayer)CP_BOARD_NO_LAYER;
    CpBoardFacts first;
    CpBoardFacts second;
    if (!cp_board_facts(m->index, one, &first) || !cp_board_facts(m->index, two, &second)) {
        return common;
    }
    for (uint32_t i = m->index->copper_count; i > 0U; --i) {
        const CpBoardLayer layer = (CpBoardLayer)(i - 1U);
        common = cp_board_layer_has(first.layers, layer) && cp_board_layer_has(second.layers, layer)
            ? layer : common;
    }
    return common;
}

/* Read the copper of each side that is not farther than this from the other side. */
static bool read_both(CpMeasure *m, int64_t distance)
{
    const uint32_t layers = cp_measure_all_layers(m);
    const CpIsoPair pair = {{layers, layers}, distance, false};
    return cp_iso_read_pair(m, &pair);
}

static CpMeasureGap gap_of(const CpMeasure *m, const CpIsoGap *nearest)
{
    const CpBoardRef one = m->counted[0].refs[nearest->one];
    const CpBoardRef two = m->counted[1].refs[nearest->two];
    const CpMeasureGap gap = {true, nearest->gap.distance, nearest->gap.from, nearest->gap.to,
                              common_layer(m, one, two), one, two};
    return gap;
}

static void clearance(CpMeasure *m)
{
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
    if (!cp_iso_read_sides(m)) {
        return;
    }
    const int64_t bound = cp_iso_bound(m, cp_measure_all_layers(m));
    CpIsoGap nearest = {.gap = {.distance = bound < INT64_MAX ? bound + 1 : bound}};
    if (!read_both(m, bound) || !cp_iso_nearest(m, &nearest) || !nearest.found) {
        return;
    }
    const CpMeasureGap gap = gap_of(m, &nearest);
    const CpMeasureRange range = {gap.distance, gap.distance, cp_measure_gap_error(m, &gap)};
    cp_measure_examined(m, (size_t)m->counted[0].list.shape_count
                               + m->counted[1].list.shape_count);
    cp_measure_value(m, range);
    cp_measure_gap_place(m, &gap);
    cp_measure_say_object(m, gap.one);
    cp_measure_say(m, " and ");
    cp_measure_say_object(m, gap.two);
    cp_measure_say(m, " are ");
    cp_measure_say_mm(m, gap.distance);
    cp_measure_say(m, gap.layer == (CpBoardLayer)CP_BOARD_NO_LAYER
                   ? " apart, on different layers." : " apart.");
}

/* ---- A part farther from the other side ---------------------------------------------- */

static uint32_t part_of(const CpMeasure *m, CpBoardRef ref)
{
    return ref.kind == CP_BOARD_KIND_PAD ? m->index->pads[ref.index].footprint : CP_BOARD_NONE;
}

/* Take the pads of a part off the list of a side. */
static void without_part(CpMeasure *m, CpMeasureCounted *list, uint32_t part)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < list->list.shape_count; ++i) {
        if (part_of(m, list->refs[i]) != part) {
            list->shapes[count] = list->shapes[i];
            list->boxes[count] = list->boxes[i];
            list->refs[count] = list->refs[i];
            count++;
        }
    }
    list->list.shape_count = count;
}

/* Move the part of one side so far that only the other copper of this side gives the distance. */
static bool push_part(CpMeasure *m, unsigned side, uint32_t part, int64_t least)
{
    enum { MORE = 10000000 };
    const CpMeasurePush push = {least, part, false};
    CpIsoGap nearest = {.gap = {.distance = least + MORE}};
    int64_t moved = 0;
    if (cp_measure_is_subject_part(m, part) || !read_both(m, least + MORE)) {
        return false;
    }
    without_part(m, &m->counted[side], part);
    if (!cp_iso_nearest(m, &nearest) || nearest.gap.distance < least) {
        return false;
    }
    cp_geom_shapes_clear(&m->shapes);
    for (uint32_t i = 0U; i < m->counted[1U - side].list.shape_count; ++i) {
        if (!cp_measure_add_shape(&m->shapes, &m->counted[1U - side].shapes[i])) {
            return false;
        }
    }
    if (!cp_measure_fix_push(m, &push, &moved) || moved < least) {
        return false;
    }
    m->fix.predicted = nearest.gap.distance < moved ? nearest.gap.distance : moved;
    /* Farther copper is not in the lists. */
    return (bool)(m->fix.predicted < least + MORE);
}

/* The nearest copper is a pad of a part that is on one side only. */
static bool fix_clearance(CpMeasure *m, const CpOblLimit *limit)
{
    if (!limit->has_min || !cp_iso_read_sides(m)) {
        return false;
    }
    const int64_t bound = cp_iso_bound(m, cp_measure_all_layers(m));
    CpIsoGap nearest = {.gap = {.distance = bound < INT64_MAX ? bound + 1 : bound}};
    if (!read_both(m, bound) || !cp_iso_nearest(m, &nearest) || !nearest.found) {
        return false;
    }
    const uint32_t parts[2] = {part_of(m, m->counted[0].refs[nearest.one]),
                               part_of(m, m->counted[1].refs[nearest.two])};
    /* The new distance is a little larger than its error. */
    const int64_t least = limit->min + 2 * (int64_t)CP_GEOM_ROUND_ERROR_NM;
    bool found = false;
    for (unsigned i = 0U; !found && i < 2U; ++i) {
        m->fix.count = 0U;
        found = (bool)(parts[i] != CP_BOARD_NONE && push_part(m, i, parts[i], least));
    }
    return found;
}

/* ---- The family ---------------------------------------------------------------------- */

void cp_measure_isolation(CpMeasure *m, CpOblRuleId rule)
{
    switch (rule) {
    case CP_OBL_ISOLATION_CLEARANCE:
        clearance(m);
        break;
    case CP_OBL_ISOLATION_CREEPAGE:
        cp_iso_creepage(m);
        break;
    case CP_OBL_ISOLATION_BRIDGES:
        cp_iso_bridges(m);
        break;
    default:
        m->answer->value.ran = false;
        break;
    }
}

void cp_measure_fix_isolation(CpMeasure *m, CpOblRuleId rule, const CpOblLimit *limit)
{
    if (rule != CP_OBL_ISOLATION_CLEARANCE || !fix_clearance(m, limit)) {
        m->fix.count = 0U;
    }
}
