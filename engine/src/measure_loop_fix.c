#include "measure_work.h"

/* The fix for the inductance of a loop: a via beside a pad of the capacitor, with a short and
 * wide track.
 *
 * If the pad has its own via at the end of a thin track, the fix moves this via and removes the
 * track, because it would have an open end. But first it looks at each area of a zone that
 * touches this copper: with the edits, the area must still be connected with the pad. Otherwise
 * the fix adds a new via and leaves the other copper as it is. The fix starts at the net with
 * the larger part of the inductance, and changes the other net only if that is not enough. The
 * measurement with the new copper gives the predicted value. */

enum {
    OLD_TRACKS = 2, /* For two nets, a longer line of tracks has more edits than one fix. */
    VIA_WIDTH = 600000 /* cp_measure_fix_via keeps the space for this via. */
};

static const int64_t FAR = 1000000; /* A via that is farther from the pad helps less. */

/* ---- The old via -------------------------------------------------------------------------- */

/* The tracks from the pad to its own via. */
typedef struct {
    uint32_t pad;
    uint32_t via;
    uint32_t tracks[OLD_TRACKS];
    uint32_t count;
} Old;

static bool is_known(const Old *old, CpBoardRef ref)
{
    bool known = (bool)(ref.kind == CP_BOARD_KIND_PAD && ref.index == old->pad);
    for (uint32_t i = 0U; i < old->count; ++i) {
        known = (bool)(known || (ref.kind == CP_BOARD_KIND_TRACK && ref.index == old->tracks[i]));
    }
    return known;
}

/* Count the other objects of the net that touch this one, without the zones. next is the last
 * one of them. */
static uint32_t count_next(CpMeasure *m, const Old *old, CpBoardRef ref, CpBoardRef *next)
{
    const CpBoardNet *net = &m->index->nets[m->index->pads[old->pad].net];
    CpBoardFacts own;
    uint32_t count = 0U;
    if (!cp_board_facts(m->index, ref, &own)) {
        return 0U;
    }
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        const CpBoardRef other = m->index->net_items[net->first_item + i];
        CpBoardFacts facts;
        CpMeasureGap gap = {.found = false};
        const bool same = (bool)(other.kind == ref.kind && other.index == ref.index);
        if (other.kind == CP_BOARD_KIND_ZONE || same || is_known(old, other)
            || !cp_board_facts(m->index, other, &facts)
            || !cp_measure_boxes_near(own.box, facts.box, 0)) {
            continue;
        }
        if (cp_measure_gap(m, ref, other, &gap) && gap.found && gap.distance == 0) {
            *next = other;
            count++;
        }
    }
    return count;
}

/* The via only connects these tracks to the planes, so the fix can move it. */
static bool can_move(CpMeasure *m, const Old *old, uint32_t via)
{
    const CpBoardRef ref = {CP_BOARD_KIND_VIA, via};
    const CpBoardVia *record = &m->index->vias[via];
    CpBoardRef next;
    return (bool)(!record->locked && record->type == CP_BOARD_VIA_THROUGH
                  && record->size <= (int32_t)VIA_WIDTH && count_next(m, old, ref, &next) == 0U);
}

/* Follow the single line of tracks from the pad to a via. */
static bool find_old(CpMeasure *m, uint32_t pad, Old *old)
{
    CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    old->pad = pad;
    old->count = 0U;
    for (uint32_t i = 0U; i <= (uint32_t)OLD_TRACKS; ++i) {
        CpBoardRef next;
        if (count_next(m, old, ref, &next) != 1U) {
            return false;
        }
        if (next.kind == CP_BOARD_KIND_VIA) {
            old->via = next.index;
            return (bool)(old->count > 0U && can_move(m, old, next.index));
        }
        if (next.kind != CP_BOARD_KIND_TRACK || old->count >= (uint32_t)OLD_TRACKS
            || m->index->tracks[next.index].locked) {
            return false;
        }
        old->tracks[old->count] = next.index;
        old->count++;
        ref = next;
    }
    return false;
}

/* ---- Zones that use the old via ------------------------------------------------------------ */

/* An area of a zone is still connected with the pad after the edits. area is a place in it. */
static bool is_connected(CpMeasure *m, uint32_t pad, CpGeomNet *net, const CpGeomPort *area)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    CpGeomPath path = {.stops = m->stops, .stop_capacity = (uint32_t)CP_MEASURE_STOPS};
    uint32_t count = 0U;
    if (cp_geom_board_ports(m->index, ref, &m->others, m->ports[0],
                            (uint32_t)CP_GEOM_MAX_LAYERS, &count) != CP_GEOM_OK) {
        return false;
    }
    const CpGeomEnds ends = {m->ports[0], count, area, 1U};
    return (bool)(cp_geom_path(net, &ends, &path) == CP_GEOM_OK);
}

/* Find a place where the area touches an object that moves or goes away. If this is not known, it
 * is true without a place, so that the object stays. */
static bool touches(CpMeasure *m, const CpBoardPolygon *polygon, CpBoardRef ref, CpGeomPort *place)
{
    const CpGeomShape area = {&m->index->points[polygon->first_point], polygon->point_count, 0,
                              true};
    CpBoardFacts facts;
    bool found = false;
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_board_facts(m->index, ref, &facts)) {
        return true;
    }
    if (!cp_measure_boxes_near(facts.box, polygon->box, 0)) {
        return false;
    }
    if (!cp_measure_shapes(m, ref, polygon->layer, &m->shapes)) {
        return true;
    }
    for (uint32_t i = 0U; !found && i < m->shapes.shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        const CpGeomStatus status = cp_geom_distance(&m->shapes.shapes[i], &area, &gap);
        found = (bool)(status != CP_GEOM_OK || gap.distance == 0);
        place->at = gap.to;
        place->layer = polygon->layer;
    }
    return found;
}

/* The area does not need the old via and its tracks. */
static bool keeps_area(CpMeasure *m, const Old *old, CpGeomNet *net,
                       const CpBoardPolygon *polygon)
{
    bool good = true;
    for (uint32_t i = 0U; good && i <= old->count; ++i) {
        const CpBoardRef track = {CP_BOARD_KIND_TRACK, i < old->count ? old->tracks[i] : 0U};
        const CpBoardRef via = {CP_BOARD_KIND_VIA, old->via};
        CpGeomPort place = {{0, 0}, 0U, 0};
        good = (bool)(!touches(m, polygon, i < old->count ? track : via, &place)
                      || is_connected(m, old->pad, net, &place));
    }
    return good;
}

/* Ask this after cp_measure_trial. No area of a zone loses its connection with the edits. */
static bool keeps_zones(CpMeasure *m, const Old *old, CpLoopSide side)
{
    const CpBoardNet *record = &m->index->nets[m->index->pads[old->pad].net];
    CpGeomNet *net = cp_measure_loop_net(m, side);
    bool good = (bool)(net != NULL);
    for (uint32_t i = 0U; good && i < record->item_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + i];
        if (ref.kind != CP_BOARD_KIND_ZONE || m->index->zones[ref.index].rule_area) {
            continue;
        }
        const CpBoardZone *zone = &m->index->zones[ref.index];
        for (uint32_t k = 0U; good && k < zone->fill_count; ++k) {
            const CpBoardPolygon *polygon =
                &m->index->polygons[zone->first_polygon + zone->outline_count + k];
            good = (bool)(polygon->layer >= (CpBoardLayer)m->index->copper_count
                          || keeps_area(m, old, net, polygon));
        }
    }
    return good;
}

/* ---- The edits ---------------------------------------------------------------------------- */

/* The last two edits add a via and its track. Move the old via there, and remove its tracks. */
static bool use_old(CpMeasure *m, const Old *old)
{
    CpMeasureEdit *via = &m->fix.edits[m->fix.count - 2U];
    if (m->fix.count + old->count > (uint32_t)CP_MEASURE_EDITS) {
        return false;
    }
    via->kind = CP_MEASURE_EDIT_MOVE;
    bool good = cp_board_text_copy(m->index, m->index->vias[old->via].source.uuid, via->uuid,
                                   sizeof via->uuid);
    for (uint32_t i = 0U; i < old->count; ++i) {
        CpMeasureEdit *edit = &m->fix.edits[m->fix.count];
        cp_measure_zero(edit, sizeof *edit);
        edit->kind = CP_MEASURE_EDIT_DELETE;
        good = (bool)(cp_board_text_copy(m->index, m->index->tracks[old->tracks[i]].source.uuid,
                                         edit->uuid, sizeof edit->uuid) && good);
        m->fix.count++;
    }
    return good;
}

/* Add the edits for one pad. old is the via that moves, or NULL for a new one. */
static bool add_edits(CpMeasure *m, uint32_t pad, const Old *old)
{
    const CpMeasureVia want = {FAR, {0, 0}, pad, false, true, 0};
    int64_t space = 0;
    return (bool)(cp_measure_fix_via(m, &want, &space) && (old == NULL || use_old(m, old)));
}

/* An edit changes the copper of this net. A new track or via has its name, and an old one has
 * the net on the board. */
static bool has_edit(const CpMeasure *m, uint32_t net)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < m->fix.count; ++i) {
        const CpMeasureEdit *edit = &m->fix.edits[i];
        found = (bool)(edit->net[0] != '\0' && cp_board_net_find(m->index, edit->net) == net);
    }
    return found;
}

/* Get the copper with the edits. A net without an edit stays as it is, because it needs time to
 * connect many vias again. */
static bool try_copper(CpMeasure *m, const CpMeasureLoopPads *pads)
{
    const uint32_t nets[2] = {m->index->pads[pads->capacitor[0]].net,
                              m->index->pads[pads->capacitor[1]].net};
    const bool first = has_edit(m, nets[0]);
    const bool second = has_edit(m, nets[1]);
    m->loop.trials[0] = first ? nets[0] : nets[1];
    m->loop.trials[1] = first && second ? nets[1] : CP_BOARD_NONE;
    return (bool)((m->loop.trials[1] == CP_BOARD_NONE
                   || cp_measure_net(m, m->loop.trials[1]) != NULL)
                  && cp_measure_trial(m, m->loop.trials[0]) != NULL
                  && (m->loop.trials[1] == CP_BOARD_NONE
                      || cp_measure_trial_more(m, m->loop.trials[1]) != NULL));
}

/* Measure all loops with the edits. */
static bool measure_again(CpMeasure *m, CpMeasureRange *range)
{
    CpMeasureLoopPads worst;
    double shares[3];
    return (bool)(cp_measure_loop_worst(m, &worst, shares, range)
                  && !m->answer->value.incomplete);
}

/* Add the edits for the pad of the capacitor on one side, and measure with them. The old via only
 * moves if no zone needs it. */
static bool try_side(CpMeasure *m, const CpMeasureLoopPads *pads, CpLoopSide side,
                     CpMeasureRange *range)
{
    const uint32_t before = m->fix.count;
    const uint32_t pad = pads->capacitor[side];
    Old old;
    const bool is_own = find_old(m, pad, &old);
    bool possible = false;
    bool good = false;
    for (int i = is_own ? 0 : 1; !possible && i < 2; ++i) {
        const Old *moved = i == 0 ? &old : NULL;
        m->fix.count = before;
        possible = (bool)(add_edits(m, pad, moved)
                          && (moved == NULL
                              || (try_copper(m, pads) && keeps_zones(m, moved, side))));
        cp_measure_trial_end(m);
        good = (bool)(possible && measure_again(m, range));
    }
    return good;
}

static bool meets(const CpMeasureRange *range, const CpOblLimit *limit)
{
    return (bool)(range->high + range->error <= limit->max);
}

/* The upper bound is less than this part of the old one, in percent. */
static bool is_better(const CpMeasureRange *next, const CpMeasureRange *range, int64_t percent)
{
    return (bool)((next->high + next->error) * 100 < (range->high + range->error) * percent);
}

void cp_measure_fix_loop(CpMeasure *m, const CpOblLimit *limit)
{
    enum { SOME = 97, CLEARLY = 90 };
    CpMeasureLoopPads pads;
    CpMeasureRange first;
    double shares[3];
    if (!limit->has_max || !cp_measure_loop_worst(m, &pads, shares, &first)
        || m->answer->value.incomplete) {
        return;
    }
    CpMeasureRange range = first;
    for (uint32_t i = 0U; i < 2U && !meets(&range, limit); ++i) {
        const uint32_t before = m->fix.count;
        const CpLoopSide side = (shares[1] > shares[0]) == (i == 0U) ? CP_LOOP_GROUND
                                                                    : CP_LOOP_SUPPLY;
        CpMeasureRange next = range;
        if (try_side(m, &pads, side, &next) && is_better(&next, &range, (int64_t)SOME)) {
            range = next;
        } else {
            m->fix.count = before;
            m->answer->value.incomplete = false;
        }
    }
    if (!meets(&range, limit) && !is_better(&range, &first, (int64_t)CLEARLY)) {
        m->fix.count = 0U;
    }
    m->fix.predicted = range.low;
}
