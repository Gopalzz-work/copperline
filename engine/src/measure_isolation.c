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
    const CpIsoPair pair = {{layers, layers}, distance, false, false};
    return cp_iso_read_pair(m, &pair);
}

/* The error of a pair of shapes, or 0 if it is farther apart than most. */
static int64_t error_of_pair(const CpMeasure *m, const CpIsoGap *pair, double most)
{
    const CpMeasureCounted *one = &m->counted[0];
    const CpMeasureCounted *two = &m->counted[1];
    CpGeomGap gap = {0, {0, 0}, {0, 0}};
    if (cp_measure_box_gap(one->boxes[pair->one], two->boxes[pair->two]) > most
        || cp_geom_distance(&one->shapes[pair->one], &two->shapes[pair->two], &gap) != CP_GEOM_OK
        || (double)gap.distance > most) {
        return 0;
    }
    const bool exact = cp_geom_exact(&one->shapes[pair->one], &two->shapes[pair->two], pair->gap.distance);
    return cp_measure_pair_error(m, one->refs[pair->one], two->refs[pair->two], exact);
}

/* The error of the distance. A curve that is not much farther away can be the nearest copper too, so the distance is only
 * exact if no such pair is there. */
static int64_t error_of(const CpMeasure *m, const CpIsoGap *nearest)
{
    const double most = (double)nearest->gap.distance + 2.0 * (double)CP_GEOM_ROUND_ERROR_NM;
    CpIsoGap pair = *nearest;
    int64_t error = 0;
    for (pair.one = 0U; pair.one < m->counted[0].list.shape_count; ++pair.one) {
        for (pair.two = 0U; pair.two < m->counted[1].list.shape_count; ++pair.two) {
            const int64_t own = error_of_pair(m, &pair, most);
            error = own > error ? own : error;
        }
    }
    return error;
}

static CpMeasureGap gap_of(const CpMeasure *m, const CpIsoGap *nearest)
{
    const CpBoardRef one = m->counted[0].refs[nearest->one];
    const CpBoardRef two = m->counted[1].refs[nearest->two];
    const CpMeasureGap gap = {true, nearest->gap.distance, nearest->gap.from, nearest->gap.to,
                              common_layer(m, one, two), one, two, false,
                              nearest->gap.distance - error_of(m, nearest)};
    return gap;
}

static void clearance(CpMeasure *m)
{
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_ALL);
    m->quiet = true; /* See cp_iso_check_known. */
    if (!cp_iso_read_sides(m)) {
        return;
    }
    const int64_t bound = cp_iso_bound(m, cp_measure_all_layers(m));
    CpIsoGap nearest = {.gap = {.distance = bound < INT64_MAX ? bound + 1 : bound}};
    if (!read_both(m, bound) || !cp_iso_nearest(m, &nearest) || !nearest.found) {
        return;
    }
    const CpMeasureGap gap = gap_of(m, &nearest);
    const CpMeasureRange range = {gap.distance, gap.distance, cp_measure_gap_error(&gap)};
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
    const CpIsoResult result = {{gap.from, gap.to}, {{0, 0}, {0, 0}}, gap.distance, false};
    cp_iso_check_known(m, &result);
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

/* The copper of the other side that can be near the part at its new place goes to CpMeasure.shapes.
 * The new place is not farther away than the distance and the size of the part. */
static bool read_other(CpMeasure *m, unsigned other, CpBoardRef part, int64_t least)
{
    CpBoardFacts facts;
    if (!cp_board_facts(m->index, part, &facts)) {
        return false;
    }
    const int64_t size = (int64_t)facts.box.max.x - facts.box.min.x + facts.box.max.y
        - facts.box.min.y;
    cp_geom_shapes_clear(&m->shapes);
    return cp_iso_add_near(m, other, cp_iso_reach(facts.box, 2 * least + size), &m->shapes);
}

/* Compare a pad at its new place with the other side. Its holes count too, and also an area of the
 * other side around it. */
static bool compare_moved(CpMeasure *m, unsigned other, CpBoardRef pad, CpBoardPoint by,
                          CpIsoGap *nearest)
{
    const CpIsoRange all = {other, 0U, m->counted[other].list.shape_count};
    cp_geom_shapes_clear(&m->shapes);
    cp_geom_shapes_clear(&m->others);
    bool good = cp_iso_shapes(m, pad, cp_measure_all_layers(m), &m->shapes, NULL);
    for (uint32_t i = 0U; good && i < m->shapes.shape_count; ++i) {
        CpBoardBox box = {{0, 0}, {0, 0}};
        const uint32_t first = m->others.point_count;
        good = cp_measure_add_shape(&m->others, &m->shapes.shapes[i]);
        for (uint32_t k = first; k < m->others.point_count; ++k) {
            m->others.points[k] = cp_measure_moved(m->others.points[k], by);
        }
        if (good && cp_geom_box(&m->others.shapes[i], &box) == CP_GEOM_OK) {
            const CpIsoOutline one = cp_iso_outline(m, &m->others.shapes[i], box);
            good = cp_iso_nearest_in(m, &one, all, nearest);
        }
    }
    return good;
}

/* Move the part of one side so far that only the other copper of this side gives the distance. */
static bool push_part(CpMeasure *m, unsigned side, uint32_t part, int64_t least)
{
    enum { MORE = 10000000 };
    const CpMeasurePush push = {least, part, false};
    const CpBoardFootprint *record = &m->index->footprints[part];
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
    CpIsoGap nearest = {.gap = {.distance = least + MORE}};
    int64_t moved = 0;
    if (cp_measure_is_subject_part(m, part) || !read_both(m, least + MORE)) {
        return false;
    }
    without_part(m, &m->counted[side], part);
    if (!cp_iso_nearest(m, &nearest) || nearest.gap.distance < least
        || !read_other(m, 1U - side, ref, least) || !cp_measure_fix_push(m, &push, &moved)) {
        return false;
    }
    const CpBoardPoint by = cp_measure_apart(record->position, m->fix.edits[0].at);
    for (uint32_t i = 0U; i < record->pad_count; ++i) {
        const CpBoardRef pad = {CP_BOARD_KIND_PAD, record->first_pad + i};
        if (!compare_moved(m, 1U - side, pad, by, &nearest)) {
            return false;
        }
    }
    m->fix.predicted = nearest.gap.distance;
    /* Farther copper is not in the lists. */
    return (bool)(nearest.gap.distance >= least && nearest.gap.distance < least + MORE);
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
