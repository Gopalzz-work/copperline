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

/* KiCad writes some letters of a value as a word in the board, for example
 * "{slash}", but not in the other files. Give the letter at this place, and the
 * number of bytes that it uses. */
static char board_letter(const char *board, size_t *len)
{
    static const struct {
        const char *word;
        char letter;
    } words[] = {
        {"{slash}", '/'}, {"{backslash}", '\\'}, {"{dblquote}", '"'}, {"{quote}", '\''},
        {"{lt}", '<'}, {"{gt}", '>'}, {"{bar}", '|'}, {"{comma}", ','}, {"{colon}", ':'},
        {"{space}", ' '}, {"{dollar}", '$'}, {"{tab}", '\t'}, {"{return}", '\n'},
        {"{brace}", '{'}};
    for (size_t i = 0U; board[0] == '{' && i < sizeof words / sizeof words[0]; ++i) {
        size_t same = 0U;
        while (words[i].word[same] != '\0' && words[i].word[same] == board[same]) {
            same++;
        }
        if (words[i].word[same] == '\0') {
            *len = same;
            return words[i].letter;
        }
    }
    *len = 1U;
    return board[0];
}

static bool same_text(const char *board, const char *file)
{
    size_t i = 0U;
    size_t j = 0U;
    size_t len = 0U;
    while (board[i] != '\0' && file[j] != '\0') {
        if (board_letter(&board[i], &len) != file[j]) {
            return false;
        }
        i += len;
        j++;
    }
    return (bool)(board[i] == file[j]);
}

/* The placement file has the footprint without its library. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool same_values(CpFabWork *work, const CpBoardFootprint *part, uint32_t value,
                        uint32_t footprint)
{
    char board[CP_FAB_CELL_CAP];
    bool complete = cp_fab_board_text(work, part->value, board);
    const char *file = &work->store.names[value];
    bool same = (bool)(complete && (cp_text_is(board, file) || same_text(board, file)));
    complete = cp_fab_board_text(work, part->library_id, board);
    const char *name = &work->store.names[footprint];
    return (bool)(same && complete && (cp_text_is(board, name) || cp_fab_same_footprint(board, name)));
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
    if (!in_file(part)) {
        part_finding(work, CP_FAB_PLACEMENT, CP_FAB_PART_NOT_FITTED, name, part);
    }
    if (!same_values(work, part, placed->value, placed->footprint)) {
        part_finding(work, CP_FAB_PLACEMENT, CP_FAB_PART_VALUE, name, part);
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
        cp_fab_block(&work->results, CP_FAB_PLACEMENT,
                     work->grid.incomplete ? CP_FAB_LIMIT_REACHED : CP_FAB_BLOCKED_BY_FILE, "copper");
        return;
    }
    cp_fab_count(work, CP_FAB_PLACEMENT, work->placed_count);
    for (uint32_t i = 0U; i < work->board.counts.footprints; ++i) {
        const CpBoardFootprint *part = &work->board.footprints[i];
        char name[CP_FAB_OBJECT_CAP];
        size_t row = cp_fab_placed_find(work, cp_fab_reference(work, part, name));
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

static void compare_bought(CpFabWork *work, const CpBoardFootprint *part)
{
    char name[CP_FAB_OBJECT_CAP];
    uint32_t reference = cp_fab_reference(work, part, name);
    size_t row = cp_fab_bought_find(work, reference);
    bool wanted = in_bom(part);
    if (row < work->bought_count && !wanted) {
        part_finding(work, CP_FAB_BOM, CP_FAB_PART_NOT_FITTED, name, part);
    }
    if (row < work->bought_count && wanted
        && !same_values(work, part, work->bought[row].value, work->bought[row].footprint)) {
        part_finding(work, CP_FAB_BOM, CP_FAB_PART_VALUE, name, part);
    }
    /* cp_fab_check_bom already reports a placed part. */
    if (wanted && row == work->bought_count
        && cp_fab_placed_find(work, reference) == work->placed_count) {
        part_finding(work, CP_FAB_BOM, CP_FAB_BOM_PART_MISSING, name, part);
    }
}

void cp_fab_check_board_bom(CpFabWork *work)
{
    if (!work->has_board || !work->bought_ready) {
        return;
    }
    for (uint32_t i = 0U; i < work->board.counts.footprints; ++i) {
        compare_bought(work, &work->board.footprints[i]);
    }
    for (size_t i = 0U; i < work->bought_count; ++i) {
        if (!on_board(work, work->bought[i].reference)) {
            part_finding(work, CP_FAB_BOM, CP_FAB_BOM_PART_EXTRA,
                         &work->store.names[work->bought[i].reference], NULL);
        }
    }
}
