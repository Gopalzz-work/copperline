#include "measure_work.h"

/* The fix for the inductance of a loop: a via beside a pad of the capacitor, with a short and
 * wide track.
 *
 * If the pad has its own via at the end of a thin track, the fix moves this via and removes the
 * track, because it would have an open end. Otherwise it adds a new via and leaves the
 * other copper as it is. The fix starts at the net with the larger part of the inductance,
 * and changes the other net only if that is not enough. The measurement with the new copper
 * gives the predicted value. */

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

/* Add the edits for one pad. */
static bool add_edits(CpMeasure *m, uint32_t pad)
{
    const CpMeasureVia want = {FAR, {0, 0}, pad, false, true, 0};
    Old old;
    int64_t space = 0;
    const bool is_own = find_old(m, pad, &old);
    return (bool)(cp_measure_fix_via(m, &want, &space) && (!is_own || use_old(m, &old)));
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
    return (bool)(cp_measure_trial(m, m->loop.trials[0]) != NULL
                  && (m->loop.trials[1] == CP_BOARD_NONE
                      || cp_measure_trial_more(m, m->loop.trials[1]) != NULL));
}

/* Measure all loops with the edits. */
static bool measure_again(CpMeasure *m, const CpMeasureLoopPads *pads, CpMeasureRange *range)
{
    CpMeasureLoopPads worst;
    double shares[3];
    const bool good = (bool)(try_copper(m, pads) && cp_measure_loop_worst(m, &worst, shares, range)
                             && !m->answer->value.incomplete);
    cp_measure_trial_end(m);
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
        const uint32_t side = (shares[1] > shares[0]) == (i == 0U) ? 1U : 0U;
        CpMeasureRange next = range;
        if (add_edits(m, pads.capacitor[side]) && measure_again(m, &pads, &next)
            && is_better(&next, &range, (int64_t)SOME)) {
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
