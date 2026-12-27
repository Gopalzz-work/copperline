#include "measure_isolation.h"
#include "measure_piece.h"

/* Copper without a known shape near an isolation. A zone without a fill, a text or a counterbore far away
 * from the result has no effect on it. So this file looks at the place of each such object. */

enum {
    CUT = CP_MEASURE_STRANGE_CUT,
    OPEN = CP_MEASURE_STRANGE_OPEN
};

/* ---- The clearance and the creepage -------------------------------------------------- */

/* A counterbore can remove the copper at one of the ends. Elsewhere it can only remove copper that is
 * farther away, and its hole can only make a way longer that goes across it. */
static bool cuts(const CpMeasureStrange *strange, const CpIsoResult *result)
{
    return (bool)(cp_measure_box_has(strange->box, result->ends[0])
                  || cp_measure_box_has(strange->box, result->ends[1])
                  || (result->surface && cp_measure_boxes_touch(strange->box, result->way)));
}

/* The outline of a zone without a fill, or of a hatched shape, is nearer to copper of the other side than
 * this. Copper without a net has no side. */
static bool can_be_nearer(CpMeasure *m, const CpMeasureStrange *strange, int64_t distance)
{
    const unsigned side = cp_iso_side(m, strange->net);
    const CpBoardSearch search = {cp_measure_layer_set(cp_measure_all_layers(m)),
                                  cp_iso_reach(strange->box, distance)};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    bool nearer = false;
    while (side != 0U && !nearer && cp_board_search_next(m->index, &search, &ref)) {
        CpBoardFacts facts;
        const unsigned other = cp_iso_side_of(m, ref);
        nearer = (bool)(other != 0U && other != side && cp_board_facts(m->index, ref, &facts)
                        && cp_measure_box_gap(facts.box, strange->box) < (double)distance);
    }
    return nearer;
}

void cp_iso_check_known(CpMeasure *m, const CpIsoResult *result)
{
    m->unknown |= m->stranges.full & ((unsigned)CUT | (unsigned)OPEN);
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        const CpMeasureStrange *strange = &m->stranges.list[i];
        /* A text has no net, and thus no side. */
        const bool cut = (bool)(strange->kind == (unsigned)CUT && cuts(strange, result));
        const bool near = (bool)(strange->kind == (unsigned)OPEN && !cp_measure_is_unfilled(strange)
                                 && can_be_nearer(m, strange, result->distance));
        m->unknown |= cut || near ? strange->kind : 0U;
    }
}

/* ---- The pieces between the sides ---------------------------------------------------- */

/* Add the box of the object to the pieces, as copper on each of its layers. */
static bool add_box(CpMeasure *m, const CpMeasureStrange *strange)
{
    CpMeasureCounted *kept = &m->counted[0];
    const CpBoardBox box = strange->box;
    const CpBoardPoint corners[4] = {
        box.min, {box.max.x, box.min.y}, box.max, {box.min.x, box.max.y}};
    const CpGeomShape shape = {corners, 4U, 0, true};
    bool good = true;
    for (uint32_t i = 0U; good && i < m->index->copper_count; ++i) {
        const uint32_t place = kept->list.shape_count;
        if (!cp_board_layer_has(strange->layers, (CpBoardLayer)i)) {
            continue;
        }
        good = cp_measure_add_shape(&kept->list, &shape);
        if (good) {
            kept->boxes[place] = box;
            kept->refs[place] = strange->ref;
            kept->layers[place] = (CpBoardLayer)i;
        }
    }
    return good;
}

/* A counterbore cuts a piece. For the copper of a side, see cp_iso_bridges. */
static bool cuts_piece(const CpMeasure *m, const CpMeasureStrange *strange)
{
    const CpMeasureCounted *kept = &m->counted[0];
    bool found = false;
    for (uint32_t i = 0U; !found && i < kept->list.shape_count; ++i) {
        found = cp_measure_boxes_touch(kept->boxes[i], strange->box);
    }
    return found;
}

unsigned cp_iso_add_strange(CpMeasure *m, bool *full)
{
    unsigned kinds = 0U;
    unsigned cut = 0U;
    *full = false;
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        cut |= m->stranges.list[i].kind == (unsigned)CUT && cuts_piece(m, &m->stranges.list[i])
            ? (unsigned)CUT : 0U;
    }
    for (uint32_t i = 0U; !*full && i < m->stranges.count; ++i) {
        const CpMeasureStrange *strange = &m->stranges.list[i];
        if (strange->kind != (unsigned)CUT && !cp_measure_is_unfilled(strange)
            && cp_iso_side(m, strange->net) == 0U) {
            *full = (bool)!add_box(m, strange);
            kinds |= strange->kind;
        }
    }
    m->unknown |= cut | m->stranges.full;
    return kinds;
}

/* ---- The zones without a fill --------------------------------------------------------- */

/* The check of one zone uses the other copper as it is. So it is not sufficient if two zones can change the result
 * together: zones of the two sides, or a zone without a side and any other one. */
static bool are_together(const CpMeasure *m, bool *loose)
{
    unsigned sides = 0U;
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < m->stranges.count; ++i) {
        const CpMeasureStrange *zone = &m->stranges.list[i];
        const bool open = cp_measure_is_unfilled(zone);
        const unsigned side = open ? cp_iso_side(m, zone->net) : 0U;
        sides |= side;
        count += open && side == 0U ? 1U : 0U;
    }
    *loose = (bool)(count > 0U);
    return (bool)(sides == (unsigned)CP_ISO_BOTH || count > 1U || (count == 1U && sides != 0U));
}

void cp_iso_zones_start(CpMeasure *m)
{
    const CpOblMeasurement *value = &m->answer->value;
    bool loose = false;
    const bool together = are_together(m, &loose);
    m->known_pieces = (bool)(value->has_value && m->item->rule == CP_OBL_ISOLATION_BRIDGES && cp_iso_pieces_start(m)
                             && (!together || (!loose && m->counted[0].list.shape_count == 0U)));
}

/* For a distance, a zone of one side only has an effect if it can be nearer to the other side than the result. */
bool cp_iso_zone_counts(CpMeasure *m, const CpMeasureStrange *zone)
{
    const CpOblMeasurement *value = &m->answer->value;
    const unsigned side = cp_iso_side(m, zone->net);
    if (!value->has_value) {
        return true;
    }
    if (m->item->rule == CP_OBL_ISOLATION_BRIDGES) {
        const bool one = (bool)(side == (unsigned)CP_ISO_FIRST || side == (unsigned)CP_ISO_SECOND);
        return (bool)(!m->known_pieces || (one ? cp_iso_pieces_change(m, zone, side) : cp_iso_pieces_more(m, zone)));
    }
    return can_be_nearer(m, zone, value->high + value->error);
}
