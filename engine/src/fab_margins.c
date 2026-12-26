#include "fab.h"
#include <math.h>

/* The settings of the mask and the paste openings. The board index does not have
 * them, so this file reads them from the text of the board. A pad has priority
 * over its footprint, and the footprint over the board. */

static const CpBoardSource *setup_of(const CpFabWork *work)
{
    const CpBoardIndex *board = &work->board;
    for (uint32_t i = 0U; i < board->counts.others; ++i) {
        const CpBoardOther *other = &board->others[i];
        if (other->footprint == CP_BOARD_NONE && cp_board_text_is(board, other->type, "setup")) {
            return &other->source;
        }
    }
    return NULL;
}

bool cp_fab_drill_origin(const CpFabWork *work, CpBoardPoint *origin)
{
    CpFabField field = {"", 0U};
    const CpBoardSource *setup = work->has_board ? setup_of(work) : NULL;
    return (bool)(setup != NULL && cp_fab_find_field(work, setup, "aux_axis_origin", &field)
        && cp_fab_take_number(&field, &origin->x) == CP_FAB_READ_VALUE
        && cp_fab_take_number(&field, &origin->y) == CP_FAB_READ_VALUE);
}

static const char *const part_names[CP_FAB_SETTINGS] = {
    "solder_mask_margin", "solder_paste_margin", "solder_paste_margin_ratio"};
static const char *const board_names[CP_FAB_SETTINGS] = {
    "pad_to_mask_clearance", "pad_to_paste_clearance", "pad_to_paste_clearance_ratio"};

/* A value that cannot be read must not give a result, so it is not the value of the other
 * list. */
static CpFabSetting read_setting(const CpFabWork *work, const CpBoardSource *source,
                                 const char *name, CpFabSetting other)
{
    CpFabSetting result = {0, true};
    CpFabReading number = cp_fab_find_number(work, source, name, &result.value);
    result.known = (bool)(number == CP_FAB_READ_VALUE);
    return number == CP_FAB_READ_NONE ? other : result;
}

/* KiCad writes (tenting (front yes) (back no)). */
static CpFabViaMask tenting(const CpFabWork *work, const CpBoardSource *source, bool top)
{
    CpFabField field = {"", 0U};
    if (!cp_fab_find_field(work, source, "tenting", &field)) {
        return CP_FAB_VIA_UNKNOWN;
    }
    /* The list "tenting" starts at the bracket before its name. */
    CpBoardSource inner = *source;
    inner.start = (uint32_t)((size_t)(field.text - work->board.text) - sizeof "tenting");
    if (!cp_fab_find_field(work, &inner, top ? "front" : "back", &field)) {
        return CP_FAB_VIA_UNKNOWN;
    }
    size_t at = 0U;
    while (at < field.len && field.text[at] == ' ') {
        at++;
    }
    bool yes = (bool)(at < field.len && field.text[at] == 'y');
    bool no = (bool)(at + 1U < field.len && field.text[at] == 'n' && field.text[at + 1U] == 'o'
                     && at + 2U < field.len && field.text[at + 2U] == ')');
    CpFabViaMask open = no ? CP_FAB_VIA_OPEN : CP_FAB_VIA_UNKNOWN;
    return yes ? CP_FAB_VIA_COVERED : open;
}

void cp_fab_read_margins(CpFabWork *work)
{
    CpFabMargins *margins = &work->margins;
    const CpBoardSource *setup = setup_of(work);
    int32_t width = 0;
    margins->vias[0] = setup == NULL ? CP_FAB_VIA_UNKNOWN : tenting(work, setup, true);
    margins->vias[1] = setup == NULL ? CP_FAB_VIA_UNKNOWN : tenting(work, setup, false);
    margins->footprint = CP_BOARD_NONE;
    for (size_t i = 0U; i < (size_t)CP_FAB_SETTINGS; ++i) {
        const CpFabSetting none = {0, true};
        margins->board[i] = setup == NULL ? none : read_setting(work, setup, board_names[i], none);
    }
    /* Without a value that can be read, nothing says that no openings are joined. */
    CpFabReading number = setup == NULL ? CP_FAB_READ_NONE
        : cp_fab_find_number(work, setup, "solder_mask_min_width", &width);
    margins->joined = (bool)(number == CP_FAB_READ_UNKNOWN
                             || (number == CP_FAB_READ_VALUE && width > 0));
}

/* The value of a pad. The pads of one footprint are together, so its values are
 * read one time. */
static CpFabSetting setting(CpFabWork *work, uint32_t pad, size_t name) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpFabMargins *margins = &work->margins;
    const CpBoardPad *record = &work->board.pads[pad];
    bool part = (bool)(record->footprint < work->board.counts.footprints);
    if (part && margins->footprint != record->footprint) {
        const CpBoardSource *source = &work->board.footprints[record->footprint].source;
        margins->footprint = record->footprint;
        for (size_t i = 0U; i < (size_t)CP_FAB_SETTINGS; ++i) {
            margins->part[i] = read_setting(work, source, part_names[i], margins->board[i]);
        }
    }
    return read_setting(work, &record->source, part_names[name],
                        part ? margins->part[name] : margins->board[name]);
}

/* The largest opening that a Gerber file of this check can have. */
static bool in_range(CpBoardPoint size, CpFabMargin margin)
{
    const int64_t most = (int64_t)CP_GERBER_MAX_NM;
    return (bool)((int64_t)size.x + 2 * (int64_t)margin.x <= most
                  && (int64_t)size.y + 2 * (int64_t)margin.y <= most);
}

/* The change of the size for the mask. */
static CpFabMargin mask_margin(const CpBoardCopper *copper, CpFabSetting fixed)
{
    /* KiCad takes at most half of the size from each side. For a custom pad this is
     * the size of the anchor, also when the shapes are larger. It does not do this for
     * the paste. */
    int32_t least = -(copper->size.x < copper->size.y ? copper->size.x : copper->size.y) / 2;
    bool custom = (bool)(copper->outline == CP_BOARD_OUTLINE_CUSTOM);
    int32_t value = custom && fixed.value < least ? least : fixed.value;
    CpFabMargin margin = {value, value, true};
    margin.known = (bool)(fixed.known && in_range(copper->size, margin));
    return margin;
}

/* A length and a part of the size, for one direction of the paste. */
static double paste_side(CpFabSetting fixed, CpFabSetting ratio, int32_t size)
{
    return (double)fixed.value + (double)ratio.value / 1000000.0 * (double)size;
}

/* The change of the size for the paste. */
static CpFabMargin paste_margin(const CpBoardCopper *copper, CpFabSetting fixed, CpFabSetting ratio)
{
    /* Nothing is left of a pad after a larger negative margin. */
    double wide = (double)copper->box.max.x - (double)copper->box.min.x;
    double high = (double)copper->box.max.y - (double)copper->box.min.y;
    double least = -fmin(wide + high + 1.0, (double)CP_GERBER_MAX_NM);
    double most = (double)CP_GERBER_MAX_NM;
    double x = paste_side(fixed, ratio, copper->size.x);
    double y = paste_side(fixed, ratio, copper->size.y);
    CpFabMargin margin = {(int32_t)lround(fmin(fmax(x, least), most)),
                          (int32_t)lround(fmin(fmax(y, least), most)), true};
    margin.known = (bool)(fixed.known && ratio.known && in_range(copper->size, margin));
    return margin;
}

/* A pad that is only an opening has the size of the opening. */
static bool on_copper(const CpFabWork *work, uint32_t pad)
{
    bool found = false;
    for (uint32_t i = 0U; i < work->board.copper_count && !found; ++i) {
        found = cp_board_layer_has(work->board.pads[pad].layers, (CpBoardLayer)i);
    }
    return found;
}

CpFabMargin cp_fab_opening_margin(CpFabWork *work, uint32_t pad, bool paste)
{
    const CpFabMargin margin = {0, 0, true};
    if (!on_copper(work, pad) || work->board.pads[pad].copper_count == 0U) {
        return margin;
    }
    const CpBoardCopper *copper = &work->board.copper[work->board.pads[pad].first_copper];
    if (!paste) {
        return mask_margin(copper, setting(work, pad, 0U));
    }
    return paste_margin(copper, setting(work, pad, 1U), setting(work, pad, 2U));
}

CpFabMargin cp_fab_via_margin(const CpFabWork *work, const CpBoardCopper *copper)
{
    return mask_margin(copper, work->margins.board[0]);
}

CpFabViaMask cp_fab_via_mask(const CpFabWork *work, uint32_t via, bool top)
{
    CpFabViaMask mask = tenting(work, &work->board.vias[via].source, top);
    return mask == CP_FAB_VIA_UNKNOWN ? work->margins.vias[top ? 0U : 1U] : mask;
}
