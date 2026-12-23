#include "fab.h"
#include <math.h>

/* The mask and paste files. KiCad flashes the opening of a pad at the middle of
 * its copper, so an opening of another board or with another origin is at
 * another place. The box of the opening is the box of the pad with its margin. */

enum {
    OPENING_STEP_NM = 1000,
    /* KiCad draws the round parts of a free shape as straight lines. */
    FREE_STEP_NM = 6000
};

/* The corner of a free shape has any angle. The other corners have a known one. */
#define CUSTOM_PART 3.0
/* The sine of an angle that turns a pad. */
#define TURNED 1.0e-6

typedef struct {
    CpFabWork *work;
    const CpFabLayer *layer;
    CpBoardLayer row;
    const char *name;
    bool paste;
    bool bottom;
} Side;

enum { LEFT = 0, RIGHT, UP, DOWN, SIDES };

/* The place of an opening, and the smallest and the largest distance from it to
 * each side of its box. */
typedef struct {
    CpBoardPoint at;
    double least[SIDES];
    double most[SIDES];
} Opening;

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

static bool same_size(const Side *side, const CpGerberObject *flash, const Opening *opening)
{
    const CpGerberStore *store = &side->work->store;
    double far[SIDES] = {0.0, 0.0, 0.0, 0.0};
    CpGerberPoint at = cp_fab_to_gerber(side->work->origin, opening->at);
    bool same = true;
    for (uint32_t s = 0U; s < flash->shapes; ++s) {
        const CpGerberShape *shape = &store->shapes[flash->shape + s];
        double radius = (double)shape->radius;
        far[LEFT] = fmax(far[LEFT], (double)at.x - (double)shape->box.left + radius);
        far[RIGHT] = fmax(far[RIGHT], (double)shape->box.right - (double)at.x + radius);
        far[UP] = fmax(far[UP], (double)shape->box.top - (double)at.y + radius);
        far[DOWN] = fmax(far[DOWN], (double)at.y - (double)shape->box.bottom + radius);
    }
    for (size_t i = 0U; i < (size_t)SIDES; ++i) {
        same = (bool)(same && far[i] >= opening->least[i] && far[i] <= opening->most[i]);
    }
    return same;
}

/* Mark the flashes at this place with this size. If there is none, mark those of
 * another size: they are one finding. When KiCad joined the openings of the
 * mask, an area around the place is also an opening. */
static Found find_opening(const Side *side, const Opening *opening)
{
    CpFabWork *work = side->work;
    CpGerberPoint point = cp_fab_to_gerber(work->origin, opening->at);
    CpGerberProbe probe = {point, point, 0};
    Found found = OPENING_NONE;
    bool joined = (bool)(!side->paste && work->margins.joined);
    cp_gerber_find(&work->grid, &probe, (int32_t)CP_GERBER_TOUCH_NM, &work->hits);
    for (size_t i = 0U; i < work->hits.count; ++i) {
        uint32_t hit = work->hits.objects[i];
        const CpGerberObject *object = &work->store.objects[hit];
        if (!cp_gerber_step(&work->grid, object->shapes)) {
            break;
        }
        if (object->kind == CP_GERBER_REGION && joined) {
            found = OPENING_FOUND;
        } else if (object->kind == CP_GERBER_FLASH && same_place(object->a, point)) {
            bool same = same_size(side, object, opening);
            work->matched[hit] = (bool)(work->matched[hit] || same);
            found = same ? OPENING_FOUND : (found == OPENING_NONE ? OPENING_OTHER_SIZE : found);
        }
    }
    for (size_t i = 0U; i < work->hits.count && found == OPENING_OTHER_SIZE; ++i) {
        uint32_t hit = work->hits.objects[i];
        work->matched[hit] = (bool)(work->matched[hit]
                                    || same_place(work->store.objects[hit].a, point));
    }
    return found;
}

/* How much the radius of the corners of a pad can change with its margin. KiCad
 * adds the margin to the radius, or it keeps the ratio of the radius. */
typedef struct {
    double least;
    double most;
} Change;

static Change radius_change(const CpBoardCopper *copper, CpFabMargin margin)
{
    double before = fmin((double)copper->size.x, (double)copper->size.y);
    double after = fmin((double)copper->size.x + 2.0 * (double)margin.x,
                        (double)copper->size.y + 2.0 * (double)margin.y);
    double ratio = copper->outline == CP_BOARD_OUTLINE_ROUNDRECT ? copper->round_ratio : 0.0;
    bool round = (bool)(copper->outline == CP_BOARD_OUTLINE_CIRCLE
                        || copper->outline == CP_BOARD_OUTLINE_OVAL);
    double scaled = (round ? 0.5 : ratio) * (after - before);
    double added = fmax((double)margin.x, -ratio * before);
    Change change = {fmin(fmin(scaled, added), 0.0), fmax(fmax(scaled, added), 0.0)};
    if (round) {
        change.least = scaled;
        change.most = scaled;
    }
    return change;
}

/* A corner goes back more than the margin when the opening is smaller than the
 * pad. This is the most of it as a part of the margin. The corner of a trapezoid
 * goes back by the cotangent of half its angle. */
static double acute_part(const CpBoardCopper *copper, bool turned)
{
    double width = (double)copper->size.x;
    double height = (double)copper->size.y;
    double x = fabs((double)copper->delta.x);
    double y = fabs((double)copper->delta.y);
    if (copper->outline == CP_BOARD_OUTLINE_CUSTOM) {
        return CUSTOM_PART;
    }
    if (copper->outline == CP_BOARD_OUTLINE_TRAPEZOID && width > 0.0 && height > 0.0) {
        double part = fmax((hypot(width, x) + x) / width, (hypot(height, y) + y) / height);
        return turned ? part : part - 1.0;
    }
    return 0.0;
}

/* The opening of a pad with cut corners. KiCad moves each side by the margin, or
 * it makes the pad larger and keeps the parts of the corners. */
static void cut_opening(Opening *opening, const CpBoardCopper *copper, double angle,
                        CpFabMargin margin)
{
    CpBoardCopper scaled = *copper;
    double turn = angle * 3.14159265358979323846 / 180.0;
    double corner = fabs(cos(turn)) + fabs(sin(turn));
    double value = (double)margin.x;
    bool moved = (bool)(margin.x == margin.y);
    /* A corner of 90 degrees goes back by the diagonal of the margin. */
    double least = value < 0.0 ? value * sqrt(2.0) : value;
    double most = value < 0.0 ? value : value * corner;
    scaled.size.x = cp_fab_nm(fmax((double)copper->size.x + 2.0 * value, 0.0));
    scaled.size.y = cp_fab_nm(fmax((double)copper->size.y + 2.0 * (double)margin.y, 0.0));
    const CpBoardBox boxes[2] = {cp_fab_pad_box(copper, angle), cp_fab_pad_box(&scaled, angle)};
    CpBoardPoint at = copper->center;
    double far[2][SIDES];
    for (size_t i = 0U; i < 2U; ++i) {
        far[i][LEFT] = (double)at.x - (double)boxes[i].min.x;
        far[i][RIGHT] = (double)boxes[i].max.x - (double)at.x;
        far[i][UP] = (double)at.y - (double)boxes[i].min.y;
        far[i][DOWN] = (double)boxes[i].max.y - (double)at.y;
    }
    for (size_t i = 0U; i < (size_t)SIDES; ++i) {
        double small = moved ? fmin(far[0][i] + least, far[1][i]) : far[1][i];
        double large = moved ? fmax(far[0][i] + most, far[1][i]) : far[1][i];
        opening->least[i] = small - (double)FREE_STEP_NM;
        opening->most[i] = large + (double)FREE_STEP_NM;
    }
    opening->at = at;
}

/* The box of the opening of a pad: the box of the pad with its margin. A round
 * corner makes the box of a turned pad smaller. */
static void set_box(const CpFabWork *work, Opening *opening, const CpBoardCopper *copper,
                    double angle, CpFabMargin margin)
{
    double turn = angle * 3.14159265358979323846 / 180.0;
    double across = fabs(cos(turn));
    double along = fabs(sin(turn));
    double x = (double)margin.x * across + (double)margin.y * along;
    double y = (double)margin.x * along + (double)margin.y * across;
    if (copper->chamfer != 0U) {
        cut_opening(opening, copper, angle, margin);
        return;
    }
    CpBoardBox box = cp_fab_pad_box(copper, angle);
    CpBoardBox least = copper->outline == CP_BOARD_OUTLINE_CUSTOM
        ? cp_fab_custom_box(&work->board, copper, angle) : box;
    CpBoardPoint at = copper->center;
    const double sides[SIDES] = {
        (double)at.x - (double)box.min.x + x, (double)box.max.x - (double)at.x + x,
        (double)at.y - (double)box.min.y + y, (double)box.max.y - (double)at.y + y};
    const double inner[SIDES] = {
        (double)at.x - (double)least.min.x + x, (double)least.max.x - (double)at.x + x,
        (double)at.y - (double)least.min.y + y, (double)least.max.y - (double)at.y + y};
    Change change = radius_change(copper, margin);
    bool free = (bool)(copper->outline == CP_BOARD_OUTLINE_CUSTOM || copper->chamfer_ratio > 0.0
                       || copper->outline == CP_BOARD_OUTLINE_TRAPEZOID);
    double step = free ? (double)FREE_STEP_NM : 2.0 * (double)OPENING_STEP_NM;
    /* A free shape can also have round parts. Their radius changes by the margin. */
    change.least = free ? fmin(change.least, (double)margin.x) : change.least;
    double less = change.most * (across + along - 1.0);
    if (free) {
        /* An acute corner goes back more than the margin. */
        less += acute_part(copper, fmin(across, along) > TURNED)
            * fmax(-fmin((double)margin.x, (double)margin.y), 0.0);
    }
    for (size_t i = 0U; i < (size_t)SIDES; ++i) {
        opening->least[i] = inner[i] - less - step;
        opening->most[i] = sides[i] - change.least * (across + along - 1.0) + step;
    }
    opening->at = at;
}

static void compare_pad(const Side *side, uint32_t pad)
{
    CpFabWork *work = side->work;
    const CpBoardPad *record = &work->board.pads[pad];
    CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    const CpBoardCopper *copper = cp_board_copper_at(&work->board, ref, side->row);
    CpFabMargin margin = cp_fab_opening_margin(work, pad, side->paste);
    char name[CP_FAB_OBJECT_CAP];
    Opening opening;
    if (copper == NULL) {
        return;
    }
    set_box(work, &opening, copper, record->angle, margin);
    cp_fab_count(work, CP_FAB_OPENINGS, 1U);
    Found found = find_opening(side, &opening);
    bool open = (bool)((int64_t)copper->size.x + 2 * (int64_t)margin.x > 0
                       && (int64_t)copper->size.y + 2 * (int64_t)margin.y > 0);
    cp_fab_pad_name(work, pad, name);
    if (open && found == OPENING_NONE) {
        opening_finding(side, CP_FAB_OPENING_MISSING, opening.at, name);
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
    int32_t value = (int32_t)work->margins.board[0];
    CpFabMargin margin = {value, value};
    char net[CP_FAB_OBJECT_CAP];
    Opening opening;
    if (copper == NULL || mask == CP_FAB_VIA_COVERED) {
        return;
    }
    set_box(work, &opening, copper, 0.0, margin);
    cp_fab_count(work, CP_FAB_OPENINGS, 1U);
    Found found = find_opening(side, &opening);
    cp_fab_board_name(work, via->net_name, net);
    const char *name = net[0] == '\0' ? "via" : net;
    if (found == OPENING_NONE && mask == CP_FAB_VIA_OPEN
        && (int64_t)copper->size.x + 2 * (int64_t)value > 0) {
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
