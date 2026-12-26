#include "fab.h"
#include <math.h>

/* The mask and paste files. KiCad flashes the opening of a pad at the middle of
 * its copper, so an opening of another board or with another origin is at
 * another place. The opening has the shape of the pad with its margin. */

enum { OPENING_STEP_NM = 1000, MAX_PIECES = 64 };

typedef struct {
    CpFabWork *work;
    const CpFabLayer *layer;
    CpBoardLayer row;
    const char *name;
    bool paste;
    bool bottom;
} Side;

typedef enum {
    OPENING_NONE = 0,
    OPENING_OTHER_SIZE,
    OPENING_FOUND
} Found;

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

/* An object at the place of an opening. An area counts only when it has the shape, or
 * when KiCad joined the openings of the mask. */
static Found look_at(const Side *side, const CpFabExpected *expected, uint32_t hit)
{
    CpFabWork *work = side->work;
    const CpGerberObject *object = &work->store.objects[hit];
    CpGerberPoint point = cp_fab_to_gerber(work->origin, expected->copper->center);
    bool area = (bool)(object->kind == CP_GERBER_REGION);
    if (!area && (object->kind != CP_GERBER_FLASH || !same_place(object->a, point))) {
        return OPENING_NONE;
    }
    const CpFabImage image = {&hit, 1U};
    CpFabFit fit = cp_fab_fit(work, expected, &image);
    if (fit == CP_FAB_FIT_SAME || (area && fit == CP_FAB_FIT_UNKNOWN)) {
        work->matched[hit] = true;
        return fit == CP_FAB_FIT_SAME ? OPENING_FOUND : OPENING_OTHER_SIZE;
    }
    if (area) {
        return !side->paste && work->margins.joined ? OPENING_FOUND : OPENING_NONE;
    }
    return OPENING_OTHER_SIZE;
}

/* Mark the objects at this place with this shape. If there is none, mark the flashes
 * with another shape: they are one finding. */
static Found find_opening(const Side *side, const CpFabExpected *expected)
{
    CpFabWork *work = side->work;
    CpGerberPoint point = cp_fab_to_gerber(work->origin, expected->copper->center);
    CpGerberProbe probe = {point, point, 0};
    Found found = OPENING_NONE;
    cp_gerber_find(&work->grid, &probe, (int32_t)CP_GERBER_TOUCH_NM, &work->hits);
    for (size_t i = 0U; i < work->hits.count; ++i) {
        Found next = look_at(side, expected, work->hits.objects[i]);
        found = found == OPENING_NONE || next == OPENING_FOUND ? next : found;
    }
    for (size_t i = 0U; i < work->hits.count && found == OPENING_OTHER_SIZE; ++i) {
        uint32_t hit = work->hits.objects[i];
        work->matched[hit] = (bool)(work->matched[hit]
                                    || same_place(work->store.objects[hit].a, point));
    }
    return found;
}

bool cp_fab_in_box(const CpFabWork *work, const CpGerberObject *object, const CpFabExpected *expected)
{
    const CpBoardBox *box = &expected->copper->box;
    int64_t larger = expected->margin.x > 0 ? (int64_t)expected->margin.x + OPENING_STEP_NM : 0;
    CpBoardPoint first = {cp_fab_nm((double)box->min.x - (double)larger),
                          cp_fab_nm((double)box->min.y - (double)larger)};
    CpBoardPoint last = {cp_fab_nm((double)box->max.x + (double)larger),
                         cp_fab_nm((double)box->max.y + (double)larger)};
    CpGerberPoint low = cp_fab_to_gerber(work->origin, first);
    CpGerberPoint high = cp_fab_to_gerber(work->origin, last);
    bool inside = (bool)(object->kind == CP_GERBER_REGION && object->shapes > 0U);
    for (uint32_t i = 0U; i < object->shapes && inside; ++i) {
        const CpGerberBox *part = &work->store.shapes[object->shape + i].box;
        inside = (bool)(part->left >= low.x && part->right <= high.x && part->bottom >= high.y
                        && part->top <= low.y);
    }
    return inside;
}

/* The pieces of an opening: KiCad flashes each of them at the middle of the pad, or it
 * draws areas. */
static void find_pieces(const Side *side, const CpFabExpected *expected, uint32_t pieces[MAX_PIECES],
                        CpFabImage *image)
{
    CpFabWork *work = side->work;
    CpGerberPoint point = cp_fab_to_gerber(work->origin, expected->copper->center);
    image->objects = pieces;
    image->count = 0U;
    if (!cp_gerber_step(&work->grid, side->layer->end - side->layer->first)) {
        return;
    }
    for (size_t i = side->layer->first; i < side->layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        bool flash = (bool)(object->kind == CP_GERBER_FLASH && same_place(object->a, point));
        if ((flash || cp_fab_in_box(work, object, expected)) && image->count < (size_t)MAX_PIECES) {
            pieces[image->count] = (uint32_t)i;
            image->count++;
        }
    }
}

/* Return true when all of them had a match before. */
static bool match_image(CpFabWork *work, const CpFabImage *image)
{
    bool all = true;
    for (size_t i = 0U; i < image->count; ++i) {
        all = (bool)(all && work->matched[image->objects[i]]);
        work->matched[image->objects[i]] = true;
    }
    return all;
}

/* The opening of a free pad can be more than one piece. A smaller opening can also be
 * nothing, and it can be beside the middle of the pad. So compare all pieces as one image. */
static Found find_as_pieces(const Side *side, const CpFabExpected *expected)
{
    CpFabWork *work = side->work;
    uint32_t pieces[MAX_PIECES];
    CpFabImage image;
    find_pieces(side, expected, pieces, &image);
    CpFabFit fit = cp_fab_fit(work, expected, &image);
    if (fit == CP_FAB_FIT_SAME) {
        (void)match_image(work, &image);
        return OPENING_FOUND;
    }
    if (fit == CP_FAB_FIT_UNKNOWN && image.count == 0U) {
        return OPENING_OTHER_SIZE;
    }
    /* Very thin pieces can be in the tolerance alone, but not as one image. */
    Found found = find_opening(side, expected);
    return match_image(work, &image) ? found : OPENING_OTHER_SIZE;
}

/* Nothing says which size the opening must have. Its flashes are not other openings. */
static void unknown_size(const Side *side, const CpBoardCopper *copper, const char *name)
{
    CpFabWork *work = side->work;
    CpGerberPoint point = cp_fab_to_gerber(work->origin, copper->center);
    for (size_t i = side->layer->first; i < side->layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        work->matched[i] = (bool)(work->matched[i]
            || (object->kind == CP_GERBER_FLASH && same_place(object->a, point)));
    }
    cp_fab_block(&work->results, CP_FAB_OPENINGS, CP_FAB_OPENING_SIZE, name);
}

static void compare_pad(const Side *side, uint32_t pad)
{
    CpFabWork *work = side->work;
    const CpBoardPad *record = &work->board.pads[pad];
    CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    const CpBoardCopper *copper = cp_board_copper_at(&work->board, ref, side->row);
    CpFabMargin margin = cp_fab_opening_margin(work, pad, side->paste);
    char name[CP_FAB_OBJECT_CAP];
    const CpFabExpected expected = {copper, record->angle, margin};
    if (copper == NULL) {
        return;
    }
    cp_fab_count(work, CP_FAB_OPENINGS, 1U);
    cp_fab_pad_name(work, pad, name);
    if (!margin.known) {
        unknown_size(side, copper, name);
        return;
    }
    bool free = (bool)(copper->outline == CP_BOARD_OUTLINE_CUSTOM
                       || copper->outline == CP_BOARD_OUTLINE_TRAPEZOID);
    bool smaller = (bool)(free && margin.x < 0);
    Found found = smaller ? OPENING_NONE : find_opening(side, &expected);
    if (free && found != OPENING_FOUND) {
        found = find_as_pieces(side, &expected);
    }
    /* find_as_pieces also finds an opening of which nothing is left. */
    bool open = (bool)(smaller || ((int64_t)copper->size.x + 2 * (int64_t)margin.x > 0
                                   && (int64_t)copper->size.y + 2 * (int64_t)margin.y > 0));
    if (open && found == OPENING_NONE) {
        opening_finding(side, CP_FAB_OPENING_MISSING, copper->center, name);
    }
    if (found == OPENING_OTHER_SIZE) {
        cp_fab_block(&work->results, CP_FAB_OPENINGS, CP_FAB_OPENING_SIZE, name);
    }
}

/* The mask covers a via, or it has an opening of the size of the via. */
static void compare_via(const Side *side, uint32_t index)
{
    CpFabWork *work = side->work;
    const CpBoardVia *via = &work->board.vias[index];
    CpBoardLayer row = side->bottom ? (CpBoardLayer)(work->board.copper_count - 1U) : 0U;
    CpBoardRef ref = {CP_BOARD_KIND_VIA, index};
    const CpBoardCopper *copper = cp_board_copper_at(&work->board, ref, row);
    CpFabViaMask mask = cp_fab_via_mask(work, index, (bool)!side->bottom);
    char net[CP_FAB_OBJECT_CAP];
    if (copper == NULL || mask == CP_FAB_VIA_COVERED) {
        return;
    }
    const CpFabExpected expected = {copper, 0.0, cp_fab_via_margin(work, copper)};
    cp_fab_count(work, CP_FAB_OPENINGS, 1U);
    cp_fab_board_name(work, via->net_name, net);
    const char *name = net[0] == '\0' ? "via" : net;
    if (!expected.margin.known) {
        unknown_size(side, copper, name);
        return;
    }
    Found found = find_opening(side, &expected);
    if (found == OPENING_NONE && mask == CP_FAB_VIA_OPEN
        && (int64_t)copper->size.x + 2 * (int64_t)expected.margin.x > 0) {
        opening_finding(side, CP_FAB_OPENING_MISSING, via->position, name);
    }
    if (found == OPENING_OTHER_SIZE) {
        cp_fab_block(&work->results, CP_FAB_OPENINGS, CP_FAB_OPENING_SIZE, name);
    }
}

/* The tracks and the shapes of the board that also open the mask. */
static bool open_copper(const Side *side)
{
    const CpBoardIndex *board = &side->work->board;
    CpBoardLayer row = side->bottom ? (CpBoardLayer)(board->copper_count - 1U) : 0U;
    bool found = false;
    for (uint32_t i = 0U; i < board->counts.tracks && !found; ++i) {
        found = (bool)(board->tracks[i].mask_open && board->tracks[i].layer == row);
    }
    for (uint32_t i = 0U; i < board->counts.shapes && !found; ++i) {
        found = (bool)(board->shapes[i].mask_open && board->shapes[i].layer == row);
    }
    return found;
}

/* The board has something else than pads and vias that makes openings. */
static bool has_drawings(const Side *side)
{
    const CpBoardIndex *board = &side->work->board;
    bool found = (bool)(!side->paste && (side->work->margins.joined || open_copper(side)));
    for (uint32_t i = 0U; i < board->counts.shapes && !found; ++i) {
        found = (bool)(board->shapes[i].layer == side->row);
    }
    for (uint32_t i = 0U; i < board->counts.labels && !found; ++i) {
        found = (bool)(board->labels[i].layer == side->row && !board->labels[i].hidden);
    }
    for (uint32_t i = 0U; i < board->counts.others && !found; ++i) {
        found = (bool)(board->others[i].layer == side->row);
    }
    for (uint32_t i = 0U; i < board->counts.zones && !found; ++i) {
        found = cp_board_layer_has(board->zones[i].layers, side->row);
    }
    return found;
}

/* Openings that no pad and no via of the board explains. A drawing gives no
 * flash. */
static void compare_rest(const Side *side)
{
    CpFabWork *work = side->work;
    bool drawings = has_drawings(side);
    if (drawings) {
        cp_fab_block(&work->results, CP_FAB_OPENINGS, CP_FAB_OPENING_GRAPHICS,
                     work->files.files[side->layer->file].name);
    }
    for (size_t i = side->layer->first; i < side->layer->end; ++i) {
        const CpGerberObject *object = &work->store.objects[i];
        cp_fab_count(work, CP_FAB_OPENINGS, 1U);
        if (!work->matched[i] && (object->kind == CP_GERBER_FLASH || !drawings)) {
            CpBoardPoint at = {object->a.x + work->origin.x, work->origin.y - object->a.y};
            opening_finding(side, CP_FAB_OPENING_EXTRA, at, "opening");
        }
    }
}

static void compare_side(const Side *side)
{
    CpFabWork *work = side->work;
    const CpBoardIndex *board = &work->board;
    for (size_t i = side->layer->first; i < side->layer->end; ++i) {
        work->matched[i] = false;
    }
    for (uint32_t i = 0U; i < board->counts.pads; ++i) {
        if (cp_board_layer_has(board->pads[i].layers, side->row)) {
            compare_pad(side, i);
        }
    }
    for (uint32_t i = 0U; i < board->counts.vias && !side->paste; ++i) {
        compare_via(side, i);
    }
    compare_rest(side);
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
        cp_fab_block_layer(work, CP_FAB_OPENINGS, side->layer, side->name);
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
    cp_fab_read_margins(work);
    for (size_t i = 0U; i < 4U; ++i) {
        const CpFabLayer *layer = i < 2U ? &work->masks[i] : &work->pastes[i - 2U];
        Side side = {work, layer, cp_board_layer_find(&work->board, rows[i]), names[i],
                     (bool)(i >= 2U), (bool)(i % 2U == 1U)};
        if (ready(&side)) {
            compare_side(&side);
        }
    }
    compare_legend(work, &work->silks[0], "F.SilkS");
    compare_legend(work, &work->silks[1], "B.SilkS");
    cp_fab_check_search(work);
}
