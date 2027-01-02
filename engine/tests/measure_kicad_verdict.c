#include "measure_kicad.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The verdict of KiCad for each limit, and the known reasons of a difference. */

const char *mk_why_name(MkWhy why)
{
    static const char *const names[] = {"defect", "fan-out", "not-parallel", "from-pads",
                                        "corner", "track", "branch", "zones", "two-layers",
                                        "over-edge", "arc", "touch", "small-pad", "round-edge",
                                        "other-net"};
    return why < MK_WHY_COUNT ? names[why] : "unknown";
}

/* ---- The findings of a check ----------------------------------------------------------- */

static bool type_is(const MkFinding *finding, const char *key)
{
    return (bool)(finding->type == cp_drc_check_find(key));
}

/* A short circuit has no limit in KiCad. */
static bool is_short(const MkFinding *finding)
{
    return (bool)(type_is(finding, "shorting_items") || type_is(finding, "tracks_crossing"));
}

/* Two rules match a pair of nets, and KiCad names the last one. It counts for the other one too
 * if both have the same limit. */
static bool is_near(const MkBoard *board, const MkFinding *finding, const MkCheck *check,
                    MkSide side)
{
    const uint32_t net = check->nets[0];
    const uint32_t other = finding->nets[0] == net ? finding->nets[1] : finding->nets[0];
    const MkCheck *named = finding->check < board->count ? &board->checks[finding->check] : NULL;
    if ((finding->nets[0] != net && finding->nets[1] != net) || other == CP_BOARD_NONE
        || other == net || other == board->ground) {
        return false;
    }
    return (bool)(is_short(finding)
                  || (named != NULL && named->rule == check->rule
                      && named->limits[side].min == check->limits[side].min));
}

static bool has_part(const MkCheck *check, const MkFinding *finding)
{
    bool found = (bool)(check->part == CP_BOARD_NONE);
    for (int i = 0; i < 2; ++i) {
        found = (bool)(found || (finding->objects[i].kind == CP_BOARD_KIND_FOOTPRINT
                                 && finding->objects[i].index == check->part));
    }
    return found;
}

/* The next finding from place that belongs to this limit, or CP_BOARD_NONE. */
static uint32_t next_finding(const MkBoard *board, const MkFindings *findings, uint32_t number,
                             MkSide side, uint32_t place)
{
    const MkCheck *check = &board->checks[number];
    const unsigned round = mk_round(check->rule, side);
    for (uint32_t i = place; i < findings->count; ++i) {
        const MkFinding *finding = &findings->items[i];
        if (finding->round != round) {
            continue;
        }
        if (check->rule == CP_OBL_CRITICAL_SPACING ? is_near(board, finding, check, side)
            : check->rule == CP_OBL_MECHANICS_COURTYARD_OVERLAPS
                ? type_is(finding, "courtyards_overlap") && has_part(check, finding)
                : finding->check == number) {
            return i;
        }
    }
    return CP_BOARD_NONE;
}

/* KiCad has one finding for each side of the board, and Copperline counts pairs of parts. */
static bool is_first_pair(const MkFindings *findings, uint32_t place)
{
    const MkFinding *finding = &findings->items[place];
    bool first = true;
    for (uint32_t i = 0U; first && i < place; ++i) {
        const MkFinding *other = &findings->items[i];
        first = !(other->round == finding->round && other->type == finding->type
                  && other->objects[0].index == finding->objects[0].index
                  && other->objects[1].index == finding->objects[1].index);
    }
    return first;
}

/* ---- The copper ------------------------------------------------------------------------ */

static bool same_object(CpBoardRef one, CpBoardRef two)
{
    return (bool)(one.kind == two.kind && one.index == two.index);
}

static const CpBoardSegment *track_of(const MkBoard *board, CpBoardRef ref)
{
    return ref.kind == CP_BOARD_KIND_TRACK ? &board->index.tracks[ref.index] : NULL;
}

/* ---- The known differences ------------------------------------------------------------- */

static bool part_has_net(const MkBoard *board, uint32_t part, uint32_t net)
{
    const CpBoardFootprint *record = &board->index.footprints[part];
    bool found = false;
    for (uint32_t i = 0U; !found && i < record->pad_count; ++i) {
        found = (bool)(board->index.pads[record->first_pad + i].net == net);
    }
    return found;
}

/* One of the two objects is a pad of a part that has both nets, or a trace from such a pad. */
static bool in_fan_out(const MkBoard *board, const MkFinding *finding)
{
    bool found = false;
    for (uint32_t part = 0U; !found && part < board->index.counts.footprints; ++part) {
        if (!part_has_net(board, part, finding->nets[0])
            || !part_has_net(board, part, finding->nets[1])) {
            continue;
        }
        for (int i = 0; i < 2; ++i) {
            const CpBoardRef ref = finding->objects[i];
            const CpBoardSegment *track = track_of(board, ref);
            found = (bool)(found
                || (ref.kind == CP_BOARD_KIND_PAD && board->index.pads[ref.index].footprint == part)
                || (track != NULL && mk_ends_in(board, track, part) != 0U));
        }
    }
    return found;
}

static MkWhy why_gap(const MkBoard *board, const MkFinding *finding)
{
    const CpBoardSegment *one = track_of(board, finding->objects[0]);
    const CpBoardSegment *two = track_of(board, finding->objects[1]);
    if (one == NULL || two == NULL) {
        return MK_WHY_DEFECT;
    }
    return (mk_ends_in(board, one, CP_BOARD_NONE) & mk_ends_in(board, two, CP_BOARD_NONE)) != 0U
        ? MK_WHY_START : MK_WHY_DEFECT;
}

/* The number after a text, in nanometres, or -1. */
static double number_after(const char *description, const char *start)
{
    const char *at = strstr(description, start);
    return at == NULL ? -1.0 : strtod(at + strlen(start), NULL) * 1e6;
}

/* KiCad has another uncoupled length. The separate calculation must give both values: that of
 * KiCad, which writes 0.1 um, and that of Copperline. Both take the length of the longer line, and
 * subtract the same length for two arcs. If KiCad loses the two arcs, Copperline does too. */
static MkWhy why_uncoupled(const MkBoard *board, const MkFindings *findings, uint32_t number)
{
    const MkCheck *check = &board->checks[number];
    const uint32_t place = next_finding(board, findings, number, MK_READ, 0U);
    const double read = place == CP_BOARD_NONE ? 0.0
        : number_after(findings->items[place].text, "actual ");
    MkAccount sum;
    mk_pair_account(board, check->nets, &sum);
    /* KiCad rounds the middle of an arc. This calculation does not. */
    const double close = 50.0 + (double)(check->high - check->limits[MK_HIGH].max)
        + (sum.arcs > 0.0 ? 500.0 : 0.0);
    const double both = fmax(0.0, fmax(sum.lines[0], sum.lines[1]) - sum.kicad);
    const double lost = sum.arcs > 0.0 && fabs(read - both) > close ? sum.arcs : 0.0;
    const double kicad = both + lost;
    const double native = lost
        + fmax(sum.lines[0] - sum.native[0], sum.lines[1] - sum.native[1]);
    if (fabs(read - kicad) > close || fabs(native - (double)check->high) > close) {
        printf("    The calculation gives %.1f nm for KiCad (%.1f) and %.1f nm for Copperline.\n",
               kicad, read, native);
        return MK_WHY_DEFECT;
    }
    if (kicad < native) {
        return sum.starts[0] > 0.0 ? MK_WHY_START : MK_WHY_DEFECT;
    }
    return sum.hidden.length > 0.0 ? MK_WHY_CORNER : MK_WHY_DEFECT;
}

static bool has_gap(const MkMissed *missed, const MkCheck *check, MkSide side)
{
    const double gap = side == MK_HIGH ? missed->high - (double)check->high
                                       : missed->low - (double)check->low;
    return (bool)(missed->length > 0.0 && fabs(gap) <= 2.0);
}

/* The largest or the smallest gap is at a part that KiCad does not count. */
static MkWhy why_no_gap(const MkBoard *board, const MkCheck *check, MkSide side)
{
    MkAccount sum;
    mk_pair_account(board, check->nets, &sum);
    if (has_gap(&sum.angled, check, side)) {
        return MK_WHY_NOT_PARALLEL;
    }
    return has_gap(&sum.hidden, check, side) ? MK_WHY_CORNER : MK_WHY_DEFECT;
}

/* The narrowest copper is a track with this width in the file, and no wider way connects the pads. */
static MkWhy why_width(const MkBoard *board, const MkCheck *check)
{
    const CpBoardNet *net = &board->index.nets[check->nets[0]];
    bool found = false;
    for (uint32_t i = net->first_item; !found && i < net->first_item + net->item_count; ++i) {
        const CpBoardSegment *track = track_of(board, board->index.net_items[i]);
        found = (bool)(track != NULL && track->width == check->low);
    }
    if (found) {
        return mk_width_agrees(board, check) ? MK_WHY_TRACK : MK_WHY_DEFECT;
    }
    return mk_why_neck(board, check);
}

/* KiCad does not compare two objects that have no copper on the same layer. It also does not
 * compare two zones if the boxes around their copper do not touch: see testZonesToZones in
 * drc_test_provider_copper_clearance.cpp. */
static MkWhy why_not_near(const MkBoard *board, const MkCheck *check)
{
    CpBoardFacts one;
    CpBoardFacts two;
    if (!cp_board_facts(&board->index, check->places[0], &one)
        || !cp_board_facts(&board->index, check->places[1], &two)) {
        return MK_WHY_DEFECT;
    }
    if (!mk_gap_agrees(board, check)) {
        return MK_WHY_DEFECT;
    }
    if (!cp_board_layer_overlap(one.layers, two.layers)) {
        return MK_WHY_LAYERS;
    }
    if (mk_other_arc(board, check)) {
        return MK_WHY_ARC;
    }
    const bool zones = (bool)(check->places[0].kind == CP_BOARD_KIND_ZONE
                              && check->places[1].kind == CP_BOARD_KIND_ZONE);
    const bool apart = (bool)(one.box.max.x < two.box.min.x || two.box.max.x < one.box.min.x
                              || one.box.max.y < two.box.min.y || two.box.max.y < one.box.min.y);
    return zones && apart ? MK_WHY_ZONES : MK_WHY_DEFECT;
}

/* KiCad finds nothing and Copperline does. */
static MkWhy why_missing(const MkBoard *board, const MkFindings *findings, uint32_t number,
                         MkSide side)
{
    const MkCheck *check = &board->checks[number];
    switch (check->rule) {
    case CP_OBL_PAIR_UNCOUPLED_LENGTH:
        return why_uncoupled(board, findings, number);
    case CP_OBL_PAIR_GAP:
        return why_no_gap(board, check, side);
    case CP_OBL_CURRENT_COPPER_WIDTH:
        return why_width(board, check);
    case CP_OBL_CRITICAL_SPACING:
    case CP_OBL_ISOLATION_CLEARANCE:
        return why_not_near(board, check);
    case CP_OBL_ISOLATION_CREEPAGE:
        return strstr(check->note, "over the edge") != NULL
                && mk_edge_agrees(board, check, (double)MK_LAMINATE) ? MK_WHY_EDGE : MK_WHY_DEFECT;
    default:
        return MK_WHY_DEFECT;
    }
}

/* KiCad found the narrower copper of another path. The note of Copperline has the narrowest
 * copper of all other paths, so no place there is narrower. KiCad writes 0.1 um. */
static MkWhy why_branch(const MkFinding *finding, const char *note)
{
    const double branch = number_after(note, "A branch beside this path has only ");
    return branch >= 0.0 && number_after(finding->text, "actual ") >= branch - 200.0
        ? MK_WHY_BRANCH : MK_WHY_DEFECT;
}

static MkWhy why_finding(const MkBoard *board, const MkFinding *finding, const MkCheck *check)
{
    const CpOblRuleId rule = check->rule;
    if (rule == CP_OBL_PAIR_GAP) {
        return why_gap(board, finding);
    }
    if (rule == CP_OBL_CURRENT_COPPER_WIDTH && mk_is_elsewhere(board, finding, check->nets[0])) {
        return MK_WHY_OTHER_NET;
    }
    if (rule == CP_OBL_CURRENT_COPPER_WIDTH) {
        return mk_only_touch(board, check->nets[0], finding->text,
                             number_after(finding->text, "actual "))
            ? MK_WHY_TOUCH : why_branch(finding, check->note);
    }
    return rule == CP_OBL_CRITICAL_SPACING && in_fan_out(board, finding) ? MK_WHY_FAN_OUT
                                                                         : MK_WHY_DEFECT;
}

/* ---- The verdicts ---------------------------------------------------------------------- */

/* KiCad must find the place that Copperline names, and not only another one. */
static bool at_place(const MkBoard *board, const MkFinding *finding, const MkCheck *check)
{
    const bool two = (bool)(check->rule == CP_OBL_CRITICAL_SPACING
                            || check->rule == CP_OBL_ISOLATION_CLEARANCE);
    (void)board;
    return (bool)(!two
        || (same_object(finding->objects[0], check->places[0])
            && same_object(finding->objects[1], check->places[1]))
        || (same_object(finding->objects[0], check->places[1])
            && same_object(finding->objects[1], check->places[0])));
}

bool mk_violated(const MkBoard *board, const MkFindings *findings, uint32_t number, MkSide side)
{
    const MkCheck *check = &board->checks[number];
    int64_t pairs = 0;
    bool found = false;
    for (uint32_t i = next_finding(board, findings, number, side, 0U); i != CP_BOARD_NONE;
         i = next_finding(board, findings, number, side, i + 1U)) {
        pairs += is_first_pair(findings, i) ? CP_OBL_SCALE : 0;
        found = (bool)(found || side == MK_PASS || at_place(board, &findings->items[i], check));
    }
    return check->rule == CP_OBL_MECHANICS_COURTYARD_OVERLAPS
        ? (bool)(pairs > check->limits[side].max) : found;
}

MkWhy mk_why(const MkBoard *board, const MkFindings *findings, uint32_t number, MkSide side)
{
    const MkCheck *check = &board->checks[number];
    MkWhy why = MK_WHY_DEFECT;
    if (side != MK_PASS || check->rule == CP_OBL_PAIR_UNCOUPLED_LENGTH) {
        return why_missing(board, findings, number, side);
    }
    for (uint32_t i = next_finding(board, findings, number, side, 0U); i != CP_BOARD_NONE;
         i = next_finding(board, findings, number, side, i + 1U)) {
        why = why_finding(board, &findings->items[i], check);
        if (why == MK_WHY_DEFECT) {
            return why;
        }
    }
    return why;
}
