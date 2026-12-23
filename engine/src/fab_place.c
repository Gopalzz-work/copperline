#include "fab.h"
#include "text.h"
#include <math.h>

enum {
    PLACE_STEP_NM = 1000,
    ANGLE_STEP = 10000,
    FULL_TURN = 360000000
};

static bool in_file(const CpBoardFootprint *part)
{
    return (bool)((part->attributes
        & ((uint32_t)CP_BOARD_FOOTPRINT_NOT_IN_POSITION_FILE | (uint32_t)CP_BOARD_FOOTPRINT_DNP)) == 0U);
}

static bool in_bom(const CpBoardFootprint *part)
{
    return (bool)((part->attributes & ((uint32_t)CP_BOARD_FOOTPRINT_NOT_IN_BOM
        | (uint32_t)CP_BOARD_FOOTPRINT_DNP | (uint32_t)CP_BOARD_FOOTPRINT_BOARD_ONLY)) == 0U);
}

/* The name of the reference in the store. A new name is not in a file. */
static uint32_t reference_of(CpFabWork *work, const CpBoardFootprint *part,
                             char name[CP_FAB_OBJECT_CAP])
{
    size_t len = 0U;
    cp_fab_board_name(work, part->reference, name);
    while (name[len] != '\0') {
        len++;
    }
    return cp_gerber_name(&work->store, name, len);
}

static void part_finding(CpFabWork *work, CpFabCheckId check, CpFabCode code,
                         const char *name, const CpBoardFootprint *part)
{
    CpFabFinding finding;
    cp_fab_finding_init(&finding, check, code);
    cp_fab_text(finding.object, name);
    if (part != NULL) {
        finding.has_position = true;
        finding.x = part->position.x;
        finding.y = part->position.y;
    }
    cp_fab_fail(&work->results, &finding);
}

static bool same_length(int64_t left, int64_t right)
{
    int64_t difference = left - right;
    return (bool)(difference <= PLACE_STEP_NM && difference >= -PLACE_STEP_NM);
}

static bool same_angle(int64_t left, int64_t right)
{
    int64_t difference = (left - right) % FULL_TURN;
    difference += difference < 0 ? FULL_TURN : 0;
    return (bool)(difference <= ANGLE_STEP || difference >= FULL_TURN - ANGLE_STEP);
}

static void compare_part(CpFabWork *work, const CpFabPlaced *placed,
                         const CpBoardFootprint *part, const char *name)
{
    CpBoardPoint origin = work->origin;
    int64_t angle = llround(part->angle * 1000000.0) + cp_fab_correction(work, placed);
    if (!same_length((int64_t)part->position.x - origin.x, placed->at.x)
        || !same_length((int64_t)origin.y - part->position.y, placed->at.y)) {
        part_finding(work, CP_FAB_PLACEMENT, CP_FAB_PART_POSITION, name, part);
    }
    if (placed->bottom != part->bottom) {
        part_finding(work, CP_FAB_PLACEMENT, CP_FAB_PART_SIDE, name, part);
    }
    if (!same_angle(angle, placed->angle)) {
        part_finding(work, CP_FAB_PLACEMENT, CP_FAB_PART_ROTATION, name, part);
    }
}

/* Find a part of the board by its reference. */
static bool on_board(const CpFabWork *work, uint32_t reference)
{
    return (bool)(cp_board_footprint_find(&work->board, &work->store.names[reference], 0U)
                  != CP_BOARD_NONE);
}

void cp_fab_check_placement(CpFabWork *work)
{
    if (!work->has_board || !work->placed_ready) {
        cp_fab_block(&work->results, CP_FAB_PLACEMENT,
                     work->placed_ready ? CP_FAB_MISSING_INPUT : CP_FAB_BLOCKED_BY_FILE,
                     work->placed_ready ? "--board" : "placement");
        return;
    }
    if (!work->origin_known) {
        cp_fab_block(&work->results, CP_FAB_PLACEMENT, CP_FAB_BLOCKED_BY_FILE, "copper");
        return;
    }
    cp_fab_count(work, CP_FAB_PLACEMENT, work->placed_count);
    for (uint32_t i = 0U; i < work->board.counts.footprints; ++i) {
        const CpBoardFootprint *part = &work->board.footprints[i];
        char name[CP_FAB_OBJECT_CAP];
        size_t row = cp_fab_placed_find(work, reference_of(work, part, name));
        if (row < work->placed_count) {
            compare_part(work, &work->placed[row], part, name);
        } else if (in_file(part)) {
            cp_fab_count(work, CP_FAB_PLACEMENT, 1U);
            part_finding(work, CP_FAB_PLACEMENT, CP_FAB_PART_MISSING, name, part);
        }
    }
    for (size_t i = 0U; i < work->placed_count; ++i) {
        if (!on_board(work, work->placed[i].reference)) {
            part_finding(work, CP_FAB_PLACEMENT, CP_FAB_PART_EXTRA,
                         &work->store.names[work->placed[i].reference], NULL);
        }
    }
}

void cp_fab_check_board_bom(CpFabWork *work)
{
    if (!work->has_board || !work->bought_ready) {
        return;
    }
    for (uint32_t i = 0U; i < work->board.counts.footprints; ++i) {
        const CpBoardFootprint *part = &work->board.footprints[i];
        char name[CP_FAB_OBJECT_CAP];
        uint32_t reference = reference_of(work, part, name);
        /* cp_fab_check_bom already reports a placed part. */
        if (in_bom(part) && cp_fab_bought_find(work, reference) == work->bought_count
            && cp_fab_placed_find(work, reference) == work->placed_count) {
            part_finding(work, CP_FAB_BOM, CP_FAB_BOM_PART_MISSING, name, part);
        }
    }
    for (size_t i = 0U; i < work->bought_count; ++i) {
        if (!on_board(work, work->bought[i].reference)) {
            part_finding(work, CP_FAB_BOM, CP_FAB_BOM_PART_EXTRA,
                         &work->store.names[work->bought[i].reference], NULL);
        }
    }
}
