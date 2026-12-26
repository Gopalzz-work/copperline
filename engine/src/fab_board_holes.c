#include "fab.h"
#include "text.h"
#include <math.h>

/* A drill file has steps of 0.001 mm. */
enum { HOLE_STEP_NM = 2000 };

static bool close_to(int64_t left, int64_t right)
{
    int64_t difference = left - right;
    return (bool)(difference <= (int64_t)HOLE_STEP_NM && difference >= -(int64_t)HOLE_STEP_NM);
}

CpGerberPoint cp_fab_to_gerber(CpBoardPoint origin, CpBoardPoint point)
{
    int64_t x = (int64_t)point.x - origin.x;
    int64_t y = (int64_t)origin.y - point.y;
    int64_t most = CP_GERBER_MAX_NM;
    x = x > most ? most : x;
    y = y > most ? most : y;
    CpGerberPoint result = {(int32_t)(x < -most ? -most : x), (int32_t)(y < -most ? -most : y)};
    return result;
}

static bool same_end(CpGerberPoint left, CpGerberPoint right)
{
    return (bool)(close_to(left.x, right.x) && close_to(left.y, right.y));
}

/* The kind of a hole counts too: other limits and other checks apply to a via. */
static bool same_hole(const CpDrillHole *left, const CpDrillHole *right)
{
    bool ends = (bool)((same_end(left->a, right->a) && same_end(left->b, right->b))
                       || (same_end(left->a, right->b) && same_end(left->b, right->a)));
    return (bool)(ends && left->plated == right->plated && left->via == right->via
                  && close_to(left->diameter, right->diameter)
                  && left->from == right->from && left->to == right->to);
}

/* The first hole in the order of x that is not left of this position. */
static size_t first_from(const CpFabWork *work, int64_t x)
{
    size_t low = 0U;
    size_t high = work->drills.count;
    while (low < high) {
        size_t middle = low + ((high - low) / 2U);
        bool before = (bool)(cp_fab_hole_middle(&work->drills.holes[work->hole_order[middle]]).x < x);
        low = before ? middle + 1U : low;
        high = before ? high : middle;
    }
    return low;
}

/* Find the hole of the board in the drill files. Two equal holes at one
 * position need two entries. */
static bool find_hole(CpFabWork *work, const CpDrillHole *wanted)
{
    int64_t x = cp_fab_hole_middle(wanted).x;
    size_t i = first_from(work, x - (int64_t)HOLE_STEP_NM);
    while (i < work->drills.count) {
        uint32_t index = work->hole_order[i];
        const CpDrillHole *hole = &work->drills.holes[index];
        if (cp_fab_hole_middle(hole).x > x + (int64_t)HOLE_STEP_NM
            || !cp_gerber_step(&work->grid, 1U)) {
            return false;
        }
        if (!work->hole_found[index] && same_hole(hole, wanted)) {
            work->hole_found[index] = true;
            return true;
        }
        i++;
    }
    return false;
}

static void hole_differs(CpFabWork *work, CpFabCode code, const CpDrillHole *hole,
                         const char *object)
{
    CpFabFinding finding;
    if (work->grid.incomplete) {
        return;
    }
    cp_fab_finding_init(&finding, CP_FAB_DRILL, code);
    cp_fab_text(finding.object, object);
    cp_fab_text(finding.other, "board");
    cp_fab_place(&finding, cp_fab_hole_middle(hole));
    cp_fab_fail(&work->results, &finding);
}

/* The two centers of the ends of a slot. A round hole has one center. */
static void pad_hole(const CpBoardPad *pad, CpGerberPoint middle, CpDrillHole *hole)
{
    bool wide = (bool)(pad->drill.x > pad->drill.y);
    int32_t across = wide ? pad->drill.y : pad->drill.x;
    int32_t along = wide ? pad->drill.x : pad->drill.y;
    bool slot = (bool)(pad->drill_oval && across > 0 && along > across);
    double turn = (pad->angle + (wide ? 0.0 : 90.0)) * 3.14159265358979323846 / 180.0;
    double half = slot ? (double)(along - across) / 2.0 : 0.0;
    int32_t x = (int32_t)lround(half * cos(turn));
    int32_t y = (int32_t)lround(half * sin(turn));
    hole->a.x = middle.x - x;
    hole->a.y = middle.y - y;
    hole->b.x = middle.x + x;
    hole->b.y = middle.y + y;
    hole->diameter = slot ? across : pad->drill.x;
}

static void pad_differs(CpFabWork *work, const CpBoardPad *pad, const CpDrillHole *hole)
{
    char name[CP_FAB_OBJECT_CAP];
    char part[CP_FAB_OBJECT_CAP];
    char number[CP_FAB_OBJECT_CAP];
    CpText text;
    part[0] = '\0';
    if (pad->footprint < work->board.counts.footprints) {
        cp_fab_board_name(work, work->board.footprints[pad->footprint].reference, part);
    }
    cp_fab_board_name(work, pad->number, number);
    cp_text_init(&text, name, sizeof name);
    cp_text_add(&text, "hole of ");
    cp_text_add(&text, part);
    cp_text_char(&text, '-');
    cp_text_add(&text, number);
    hole_differs(work, CP_FAB_HOLE_MISSING, hole, name);
}

static void compare_pads(CpFabWork *work)
{
    for (uint32_t i = 0U; i < work->board.counts.pads; ++i) {
        const CpBoardPad *pad = &work->board.pads[i];
        CpDrillHole hole = {{0, 0}, {0, 0}, 0, 0U, 1U, (uint16_t)work->layer_count,
                            (bool)(pad->type != CP_BOARD_PAD_NP_THRU_HOLE), false};
        if (pad->drill.x <= 0) {
            continue;
        }
        pad_hole(pad, cp_fab_to_gerber(work->origin, pad->position), &hole);
        cp_fab_count(work, CP_FAB_DRILL, 1U);
        if (!find_hole(work, &hole)) {
            pad_differs(work, pad, &hole);
        }
    }
}

static void compare_vias(CpFabWork *work)
{
    for (uint32_t i = 0U; i < work->board.counts.vias; ++i) {
        const CpBoardVia *via = &work->board.vias[i];
        CpGerberPoint at = cp_fab_to_gerber(work->origin, via->position);
        CpDrillHole hole = {at, at, via->drill, 0U, (uint16_t)(via->top + 1U),
                            (uint16_t)(via->bottom + 1U), true, true};
        cp_fab_count(work, CP_FAB_DRILL, 1U);
        if (!find_hole(work, &hole)) {
            char net[CP_FAB_OBJECT_CAP];
            cp_fab_board_name(work, via->net_name, net);
            hole_differs(work, CP_FAB_HOLE_MISSING, &hole, net[0] == '\0' ? "via" : net);
        }
    }
}

void cp_fab_check_board_holes(CpFabWork *work)
{
    if (!work->drills_ready) {
        return;
    }
    for (size_t i = 0U; i < work->drills.count; ++i) {
        work->hole_found[i] = false;
    }
    compare_pads(work);
    compare_vias(work);
    for (size_t i = 0U; i < work->drills.count; ++i) {
        const CpDrillHole *hole = &work->drills.holes[i];
        if (!work->hole_found[i]) {
            hole_differs(work, CP_FAB_HOLE_EXTRA, hole, hole->plated ? "hole" : "hole without plating");
        }
    }
}
