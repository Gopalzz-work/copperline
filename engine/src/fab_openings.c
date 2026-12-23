#include "fab.h"

/* The mask and paste files. KiCad flashes the opening of a pad at the middle of
 * its copper, so an opening of another board or with another origin is at
 * another place. The size of an opening has a margin and is not compared. */

enum { OPENING_STEP_NM = 1000 };

typedef struct {
    CpFabWork *work;
    const CpFabLayer *layer;
    CpBoardLayer row;
    const char *name;
} Side;

static void opening_finding(const Side *side, CpFabCode code, CpBoardPoint at, const char *object)
{
    CpFabFinding finding;
    if (side->work->grid.incomplete) {
        return;
    }
    cp_fab_finding_init(&finding, CP_FAB_OPENINGS, code);
    cp_fab_text(finding.object, object);
    cp_fab_text(finding.other, side->name);
    finding.has_position = true;
    finding.x = at.x;
    finding.y = at.y;
    cp_fab_fail(&side->work->results, &finding);
}

static bool same_place(CpGerberPoint left, CpGerberPoint right)
{
    int64_t x = (int64_t)left.x - right.x;
    int64_t y = (int64_t)left.y - right.y;
    return (bool)(x <= OPENING_STEP_NM && x >= -OPENING_STEP_NM && y <= OPENING_STEP_NM
                  && y >= -OPENING_STEP_NM);
}

/* Mark the flashes with this middle. KiCad can also draw an area around some
 * openings that are near each other. */
static bool find_opening(const Side *side, CpBoardPoint at)
{
    CpFabWork *work = side->work;
    CpGerberPoint point = cp_fab_to_gerber(work->origin, at);
    CpGerberProbe probe = {point, point, 0};
    bool found = false;
    cp_gerber_find(&work->grid, &probe, (int32_t)CP_GERBER_TOUCH_NM, &work->hits);
    for (size_t i = 0U; i < work->hits.count; ++i) {
        uint32_t hit = work->hits.objects[i];
        const CpGerberObject *object = &work->store.objects[hit];
        bool flash = (bool)(object->kind == CP_GERBER_FLASH);
        if (!flash || same_place(object->a, point)) {
            work->matched[hit] = true;
            found = true;
        }
    }
    return found;
}

static CpBoardPoint middle_of(const Side *side, uint32_t index)
{
    const CpBoardIndex *board = &side->work->board;
    CpBoardRef ref = {CP_BOARD_KIND_PAD, index};
    const CpBoardCopper *copper = cp_board_copper_at(board, ref, side->row);
    return copper == NULL ? board->pads[index].position : copper->center;
}

static void compare_side(const Side *side)
{
    CpFabWork *work = side->work;
    const CpBoardIndex *board = &work->board;
    for (size_t i = side->layer->first; i < side->layer->end; ++i) {
        work->matched[i] = false;
    }
    for (uint32_t i = 0U; i < board->counts.pads; ++i) {
        if (!cp_board_layer_has(board->pads[i].layers, side->row)) {
            continue;
        }
        CpBoardPoint at = middle_of(side, i);
        cp_fab_count(work, CP_FAB_OPENINGS, 1U);
        if (!find_opening(side, at)) {
            char name[CP_FAB_OBJECT_CAP];
            cp_fab_pad_name(work, i, name);
            opening_finding(side, CP_FAB_OPENING_MISSING, at, name);
        }
    }
    for (uint32_t i = 0U; i < board->counts.vias; ++i) {
        (void)find_opening(side, board->vias[i].position);
    }
    for (size_t i = side->layer->first; i < side->layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        if (object->kind == CP_GERBER_FLASH && !work->matched[i]) {
            CpBoardPoint at = {object->a.x + work->origin.x, work->origin.y - object->a.y};
            opening_finding(side, CP_FAB_OPENING_EXTRA, at, "opening");
        }
    }
}

static bool uses(const CpBoardIndex *board, CpBoardLayer row)
{
    for (uint32_t i = 0U; i < board->counts.pads; ++i) {
        if (cp_board_layer_has(board->pads[i].layers, row)) {
            return true;
        }
    }
    return false;
}

/* A board without surface parts on a side needs no paste file for it. */
static bool ready(const Side *side)
{
    CpFabWork *work = side->work;
    if (side->row == CP_BOARD_NO_LAYER) {
        return false;
    }
    if (side->layer->file == (size_t)CP_FAB_MAX_FILES && !uses(&work->board, side->row)) {
        return false;
    }
    if (!side->layer->complete) {
        if (side->layer->file == (size_t)CP_FAB_MAX_FILES
            && (side->layer == &work->pastes[0] || side->layer == &work->pastes[1])) {
            cp_fab_file_fail(&work->results, CP_FAB_FILES, CP_FAB_MISSING_FILE, side->name, "");
        }
        cp_fab_block(&work->results, CP_FAB_OPENINGS, CP_FAB_BLOCKED_BY_FILE, side->name);
        return false;
    }
    if (!cp_gerber_grid_build(&work->grid, &work->store, side->layer->first, side->layer->end,
                              (int32_t)CP_GERBER_TOUCH_NM)) {
        cp_fab_block(&work->results, CP_FAB_OPENINGS, CP_FAB_LIMIT_REACHED, side->name);
        return false;
    }
    return true;
}

static bool line_in_file(const CpFabWork *work, const CpFabLayer *layer, const CpBoardShape *shape)
{
    CpGerberPoint a = cp_fab_to_gerber(work->origin, work->board.points[shape->first_point]);
    CpGerberPoint b = cp_fab_to_gerber(work->origin, work->board.points[shape->first_point + 1U]);
    for (size_t i = layer->first; i < layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        if (object->kind == CP_GERBER_LINE
            && ((same_place(object->a, a) && same_place(object->b, b))
                || (same_place(object->a, b) && same_place(object->b, a)))) {
            return true;
        }
    }
    return false;
}

/* The legend is not compared line by line, because KiCad can cut its lines at
 * the mask. But one of the first lines must be at its place. */
static void compare_legend(CpFabWork *work, const CpFabLayer *layer, const char *name)
{
    const CpBoardIndex *board = &work->board;
    CpBoardLayer row = cp_board_layer_find(board, name);
    size_t lines = 0U;
    bool found = false;
    for (uint32_t i = 0U; i < board->counts.shapes && lines < 64U && layer->complete && !found; ++i) {
        const CpBoardShape *shape = &board->shapes[i];
        if (shape->layer == row && shape->kind == CP_BOARD_SHAPE_LINE && shape->point_count == 2U) {
            lines++;
            found = line_in_file(work, layer, shape);
        }
    }
    if (lines > 0U && !found) {
        cp_fab_block(&work->results, CP_FAB_EXPORT, CP_FAB_LEGEND_POSITION,
                     work->files.files[layer->file].name);
    }
}

void cp_fab_check_openings(CpFabWork *work)
{
    static const char *const names[4] = {"mask_top", "mask_bottom", "paste_top", "paste_bottom"};
    static const char *const rows[4] = {"F.Mask", "B.Mask", "F.Paste", "B.Paste"};
    if (!work->has_board) {
        cp_fab_block(&work->results, CP_FAB_OPENINGS, CP_FAB_MISSING_INPUT, "--board");
        return;
    }
    if (!work->origin_known) {
        cp_fab_block(&work->results, CP_FAB_OPENINGS, CP_FAB_BLOCKED_BY_FILE, "copper");
        return;
    }
    cp_fab_count(work, CP_FAB_OPENINGS, 0U);
    for (size_t i = 0U; i < 4U; ++i) {
        const CpFabLayer *layer = i < 2U ? &work->masks[i] : &work->pastes[i - 2U];
        Side side = {work, layer, cp_board_layer_find(&work->board, rows[i]), names[i]};
        if (ready(&side)) {
            compare_side(&side);
        }
    }
    compare_legend(work, &work->silks[0], "F.SilkS");
    compare_legend(work, &work->silks[1], "B.SilkS");
    cp_fab_check_search(work);
}
