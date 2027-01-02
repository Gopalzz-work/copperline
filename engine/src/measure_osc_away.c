#include "measure_oscillator.h"
#include <math.h>

/* The distance from an oscillator to the edge of the board and to the connectors. */

enum {
    AWAY = 1 << CP_OBL_ROLE_AWAY_FROM,
    ALL_ROLES = (1 << CP_OBL_ROLE_COUNT) - 1,
    NAMES_MAX = 6
};

static const CpMeasureGap no_gap = {.found = false};

/* ---- The distance to the board edge ----------------------------------------------------- */

/* The nearest copper to the edge. The pads of the part skip do not count. */
static size_t edge_gap(CpMeasure *m, uint32_t skip, CpMeasureGap *gap)
{
    CpMeasureStep step = {0U, 0U};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    size_t compared = 0U;
    while (cp_measure_copper_next(m, &step, &ref)) {
        if (ref.kind == CP_BOARD_KIND_PAD && m->index->pads[ref.index].footprint == skip) {
            continue;
        }
        const bool good = cp_measure_edge_gap(m, ref, gap);
        compared += good && m->shapes.shape_count > 0U ? 1U : 0U;
        cp_measure_skipped(m, good ? 0U : 1U);
    }
    return compared;
}

void cp_osc_board_edge(CpMeasure *m)
{
    CpMeasureGap gap = no_gap;
    if (!cp_measure_edge_known(m)) {
        return;
    }
    cp_osc_check_nets(m);
    cp_measure_examined(m, edge_gap(m, CP_BOARD_NONE, &gap));
    if (gap.found) {
        cp_osc_give_gap(m, &gap, cp_measure_gap_error(&gap));
        cp_osc_say_gap(m, &gap);
        cp_measure_say(m, "the edge of the board.");
    }
}

/* Move the part that is too near. The traces and the other parts stay. */
static void give_push(CpMeasure *m, const CpMeasurePush *push, const CpMeasureGap *rest)
{
    int64_t moved = 0;
    if ((!rest->found || rest->distance >= push->least) && cp_measure_fix_push(m, push, &moved)) {
        m->fix.predicted = rest->found && rest->distance < moved ? rest->distance : moved;
    }
}

void cp_osc_fix_board_edge(CpMeasure *m, const CpOblLimit *limit)
{
    CpMeasureGap gap = no_gap;
    CpMeasureGap rest = no_gap;
    (void)edge_gap(m, CP_BOARD_NONE, &gap);
    if (gap.found && gap.one.kind == CP_BOARD_KIND_PAD && limit->has_min) {
        const CpMeasurePush push = {limit->min + (int64_t)CP_GEOM_ROUND_ERROR_NM,
                                    m->index->pads[gap.one.index].footprint, true};
        (void)edge_gap(m, push.part, &rest);
        give_push(m, &push, &rest);
    }
}

/* ---- The distance to connectors ---------------------------------------------------------- */

/* An object with one of the roles is this part or one of its pins. */
static bool names_part(const CpMeasure *m, unsigned roles, CpBoardRef part)
{
    bool found = false;
    for (uint32_t i = 0U; cp_measure_object_next(m, roles, &i); ++i) {
        found = (bool)(found || (cp_osc_is_part(&m->objects[i])
                                 && m->objects[i].part == part.index));
    }
    return found;
}

/* See "a connector" in layout_obligation.h. A connector that is not fitted has no body, but the check of
 * the named parts looks at one with a name in the obligation. */
static bool is_connector(const CpMeasure *m, uint32_t part)
{
    const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, part};
    if (names_part(m, (unsigned)ALL_ROLES & ~(unsigned)AWAY, ref)) {
        return false;
    }
    return (bool)(names_part(m, (unsigned)AWAY, ref)
                  || (cp_measure_reference_is(m, part, "J,P,CN,CON,CONN,USB,JST,")
                      && cp_measure_is_fitted(m, part)));
}

/* A part such as X1 can be a connector or a crystal, so the person must look at it. */
static void say_unknown(CpMeasure *m)
{
    size_t count = 0U;
    for (uint32_t i = 0U; i < m->index->counts.footprints; ++i) {
        const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, i};
        if (!cp_measure_reference_is(m, i, "X,") || !cp_measure_is_fitted(m, i)
            || names_part(m, (unsigned)ALL_ROLES, ref)) {
            continue;
        }
        if (count < (size_t)NAMES_MAX) {
            cp_measure_say(m, count == 0U ? "Not in the obligation, and possibly a connector: "
                                          : ", ");
            cp_measure_say_object(m, ref);
        }
        count++;
    }
    if (count > (size_t)NAMES_MAX) {
        cp_measure_say(m, " and ");
        cp_measure_say_count(m, count - (size_t)NAMES_MAX, "more part");
    }
    if (count > 0U) {
        cp_measure_say(m, ".");
    }
}

/* An area of a connector, for the comparison with all copper. */
typedef struct {
    uint32_t part;
    uint32_t skip; /* The pads of this part do not count. */
    CpGeomShapes list;
    CpBoardBox box;
} Connector;

static void compare_area(CpMeasure *m, const Connector *connector, CpMeasureGap *gap)
{
    CpMeasureStep step = {0U, 0U};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    while (cp_measure_copper_next(m, &step, &ref)) {
        CpBoardFacts facts;
        CpGeomGap next = {0, {0, 0}, {0, 0}};
        bool found = false;
        if (!cp_board_facts(m->index, ref, &facts)
            || (ref.kind == CP_BOARD_KIND_PAD && facts.footprint == connector->skip)
            || (gap->found
                && cp_measure_box_gap(facts.box, connector->box) >= (double)gap->distance)) {
            continue;
        }
        cp_geom_shapes_clear(&m->shapes);
        if (cp_measure_all_shapes(m, ref, &m->shapes)
            && cp_measure_list_gap(m, &m->shapes, &connector->list, &next, &found) && found
            && (!gap->found || next.distance < gap->distance)) {
            const CpMeasureGap better = {true, next.distance, next.from, next.to,
                                         (CpBoardLayer)CP_BOARD_NO_LAYER, ref,
                                         {CP_BOARD_KIND_FOOTPRINT, connector->part}, false,
                                         next.distance - (int64_t)CP_GEOM_ROUND_ERROR_NM};
            *gap = better;
        }
    }
}

/* Compare the area of each connector. Return the number of them. */
static size_t connector_gap(CpMeasure *m, uint32_t skip, CpMeasureGap *gap)
{
    size_t count = 0U;
    cp_measure_reads(m, (unsigned)CP_MEASURE_READ_PARTS);
    for (uint32_t i = 0U; i < m->index->counts.footprints; ++i) {
        CpMeasureArea area;
        if (!is_connector(m, i)) {
            continue;
        }
        count++;
        cp_geom_shapes_clear(&m->others);
        if (!cp_measure_area(m, i, &area)) {
            const CpBoardRef ref = {CP_BOARD_KIND_FOOTPRINT, i};
            cp_measure_skipped(m, 1U);
            cp_measure_say_object(m, ref);
            cp_measure_say(m, " has no courtyard and no drawing.");
            continue;
        }
        Connector connector = {.part = i, .skip = skip,
                               .list = {.shapes = &area.shape, .shape_count = 1U}};
        if (cp_geom_box(&area.shape, &connector.box) == CP_GEOM_OK) {
            compare_area(m, &connector, gap);
            cp_measure_compared_part(m, (unsigned)AWAY, (CpBoardRef){CP_BOARD_KIND_FOOTPRINT, i});
        }
    }
    return count;
}

/* The objects of the oscillator that have copper. */
static size_t copper_count(CpMeasure *m)
{
    CpMeasureStep step = {0U, 0U};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    size_t count = 0U;
    while (cp_measure_copper_next(m, &step, &ref)) {
        cp_geom_shapes_clear(&m->shapes);
        const bool good = cp_measure_all_shapes(m, ref, &m->shapes);
        cp_measure_skipped(m, good ? 0U : 1U);
        count += good && m->shapes.shape_count > 0U ? 1U : 0U;
    }
    return count;
}

void cp_osc_connector(CpMeasure *m)
{
    CpMeasureGap gap = no_gap;
    cp_osc_check_nets(m);
    cp_measure_examined(m, copper_count(m));
    const size_t connectors = connector_gap(m, CP_BOARD_NONE, &gap);
    if (gap.found) {
        /* A curve in the courtyard has this error. */
        cp_osc_give_gap(m, &gap, (int64_t)CP_GEOM_ROUND_ERROR_NM + cp_measure_gap_error(&gap));
        cp_osc_say_gap(m, &gap);
        cp_measure_say(m, "the area of ");
        cp_measure_say_object(m, gap.two);
        cp_measure_say(m, ".");
    } else if (connectors == 0U) {
        cp_measure_none_found(m, "The board has no connector.");
    }
    say_unknown(m);
}

/* Copy the areas of all connectors to CpMeasure.shapes. */
static bool read_areas(CpMeasure *m)
{
    cp_geom_shapes_clear(&m->shapes);
    for (uint32_t i = 0U; i < m->index->counts.footprints; ++i) {
        CpMeasureArea area;
        if (!is_connector(m, i)) {
            continue;
        }
        cp_geom_shapes_clear(&m->others);
        if (!cp_measure_area(m, i, &area) || !cp_measure_add_shape(&m->shapes, &area.shape)) {
            return false;
        }
    }
    return true;
}

void cp_osc_fix_connector(CpMeasure *m, const CpOblLimit *limit)
{
    CpMeasureGap gap = no_gap;
    CpMeasureGap rest = no_gap;
    (void)connector_gap(m, CP_BOARD_NONE, &gap);
    if (gap.found && gap.one.kind == CP_BOARD_KIND_PAD && limit->has_min) {
        const CpMeasurePush push = {limit->min + 2 * (int64_t)CP_GEOM_ROUND_ERROR_NM,
                                    m->index->pads[gap.one.index].footprint, false};
        (void)connector_gap(m, push.part, &rest);
        if (read_areas(m)) {
            give_push(m, &push, &rest);
        }
    }
}
