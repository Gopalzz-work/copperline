#include "fab.h"
#include "gerber_macro.h"
#include <math.h>

/* The settings of the mask and the paste openings. The board index does not have
 * them, so this file reads them from the text of the board. A pad has priority
 * over its footprint, and the footprint over the board. */

/* A value of a list: the text between its name and its end. */
typedef struct {
    const char *text;
    size_t len;
} Field;

/* The field starts with this name. Give its value. */
static bool field_at(const char *text, size_t left, const char *name, Field *field)
{
    size_t i = 0U;
    while (i < left && name[i] != '\0' && text[i] == name[i]) {
        i++;
    }
    bool space = (bool)(i < left && (text[i] == ' ' || text[i] == '\n' || text[i] == '\r'
                                     || text[i] == '\t'));
    if (name[i] != '\0' || !space) {
        return false;
    }
    field->text = &text[i];
    field->len = left - i;
    return true;
}

/* Find a list that is directly in this one, for example (name value). A name in
 * a text or in an inner list is another item. The list ends at its last bracket. */
static bool find_field(const CpFabWork *work, const CpBoardSource *source, const char *name,
                       Field *field)
{
    const char *text = work->board.text;
    size_t depth = 0U;
    bool quoted = false;
    for (size_t at = source->start; at < source->end; ++at) {
        char c = text[at];
        if (quoted) {
            at += c == '\\' ? 1U : 0U;
            quoted = (bool)(c != '"');
        } else if (c == '"') {
            quoted = true;
        } else if (c == '(' && depth == 1U
                   && field_at(&text[at + 1U], source->end - at - 1U, name, field)) {
            return true;
        } else if (c == '(') {
            depth++;
        } else if (c == ')' && depth <= 1U) {
            return false;
        } else if (c == ')') {
            depth--;
        }
    }
    return false;
}

static bool blank(char c)
{
    return (bool)(c == ' ' || c == '\n' || c == '\r' || c == '\t');
}

/* Take the next number of a field: a length in nm, or a ratio in 10^-6. */
static bool take_number(Field *field, int64_t *value)
{
    size_t start = 0U;
    while (start < field->len && blank(field->text[start])) {
        start++;
    }
    size_t end = start;
    while (end < field->len && field->text[end] != ')' && !blank(field->text[end])) {
        end++;
    }
    const char *number = &field->text[start];
    field->text += end;
    field->len -= end;
    return (bool)(cp_gerber_decimal(number, end - start, value)
                  && *value <= CP_GERBER_MAX_NM && *value >= -(int64_t)CP_GERBER_MAX_NM);
}

static bool find_number(const CpFabWork *work, const CpBoardSource *source, const char *name,
                        int64_t *value)
{
    Field field = {"", 0U};
    return (bool)(find_field(work, source, name, &field) && take_number(&field, value));
}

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
    Field field = {"", 0U};
    int64_t x = 0;
    int64_t y = 0;
    const CpBoardSource *setup = work->has_board ? setup_of(work) : NULL;
    if (setup == NULL || !find_field(work, setup, "aux_axis_origin", &field)
        || !take_number(&field, &x) || !take_number(&field, &y)) {
        return false;
    }
    origin->x = (int32_t)x;
    origin->y = (int32_t)y;
    return true;
}

static const char *const part_names[CP_FAB_SETTINGS] = {
    "solder_mask_margin", "solder_paste_margin", "solder_paste_margin_ratio"};
static const char *const board_names[CP_FAB_SETTINGS] = {
    "pad_to_mask_clearance", "pad_to_paste_clearance", "pad_to_paste_clearance_ratio"};

/* KiCad writes (tenting (front yes) (back no)). */
static CpFabViaMask tenting(const CpFabWork *work, const CpBoardSource *source, bool top)
{
    Field field = {"", 0U};
    if (!find_field(work, source, "tenting", &field)) {
        return CP_FAB_VIA_UNKNOWN;
    }
    /* The list "tenting" starts at the bracket before its name. */
    CpBoardSource inner = *source;
    inner.start = (uint32_t)((size_t)(field.text - work->board.text) - sizeof "tenting");
    if (!find_field(work, &inner, top ? "front" : "back", &field)) {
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
    int64_t width = 0;
    margins->vias[0] = setup == NULL ? CP_FAB_VIA_UNKNOWN : tenting(work, setup, true);
    margins->vias[1] = setup == NULL ? CP_FAB_VIA_UNKNOWN : tenting(work, setup, false);
    margins->footprint = CP_BOARD_NONE;
    for (size_t i = 0U; i < (size_t)CP_FAB_SETTINGS; ++i) {
        margins->board[i] = 0;
        if (setup != NULL && !find_number(work, setup, board_names[i], &margins->board[i])) {
            margins->board[i] = 0;
        }
    }
    margins->joined = (bool)(setup != NULL
        && find_number(work, setup, "solder_mask_min_width", &width) && width > 0);
}

/* The value of a pad. The pads of one footprint are together, so its values are
 * read one time. */
static int64_t setting(CpFabWork *work, uint32_t pad, size_t name) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpFabMargins *margins = &work->margins;
    const CpBoardPad *record = &work->board.pads[pad];
    int64_t value = 0;
    if (find_number(work, &record->source, part_names[name], &value)) {
        return value;
    }
    if (record->footprint >= work->board.counts.footprints) {
        return margins->board[name];
    }
    if (margins->footprint != record->footprint) {
        const CpBoardSource *part = &work->board.footprints[record->footprint].source;
        margins->footprint = record->footprint;
        for (size_t i = 0U; i < (size_t)CP_FAB_SETTINGS; ++i) {
            margins->part[i] = find_number(work, part, part_names[i], &value) ? value
                : margins->board[i];
        }
    }
    return margins->part[name];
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
    CpFabMargin margin = {0, 0};
    if (!on_copper(work, pad) || work->board.pads[pad].copper_count == 0U) {
        return margin;
    }
    const CpBoardCopper *copper = &work->board.copper[work->board.pads[pad].first_copper];
    if (!paste) {
        margin.x = (int32_t)setting(work, pad, 0U);
        /* KiCad takes at most half of the size from each side. For a custom pad this is
         * the size of the anchor, also when the shapes are larger. It does not do this for
         * the paste. */
        int32_t least = -(copper->size.x < copper->size.y ? copper->size.x : copper->size.y) / 2;
        bool custom = (bool)(copper->outline == CP_BOARD_OUTLINE_CUSTOM);
        margin.x = custom && margin.x < least ? least : margin.x;
        margin.y = margin.x;
        return margin;
    }
    /* The paste has a length and a part of the size of the pad. */
    CpBoardPoint size = copper->size;
    double most = (double)CP_GERBER_MAX_NM / 2.0;
    double fixed = (double)setting(work, pad, 1U);
    double part = (double)setting(work, pad, 2U) / 1000000.0;
    margin.x = (int32_t)lround(fmin(fmax(fixed + part * (double)size.x, -most), most));
    margin.y = (int32_t)lround(fmin(fmax(fixed + part * (double)size.y, -most), most));
    return margin;
}

CpFabViaMask cp_fab_via_mask(const CpFabWork *work, uint32_t via, bool top)
{
    CpFabViaMask mask = tenting(work, &work->board.vias[via].source, top);
    return mask == CP_FAB_VIA_UNKNOWN ? work->margins.vias[top ? 0U : 1U] : mask;
}
