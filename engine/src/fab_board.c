#include "board.h"
#include "fab.h"
#include "text.h"

static bool index_board(CpFabWork *work, CpError *error)
{
    /* Too large for the stack. */
    static CpBoardInfo info;
    CpSha256 hash;
    cp_board_info_init(&info);
    if (!cp_board_read(work->board_file.data, work->board_file.len, NULL, &info, error)
        || !cp_board_index_build(&work->board, &work->board_file, error)) {
        return false;
    }
    cp_sha256_init(&hash);
    cp_sha256_update(&hash, work->board_file.data, work->board_file.len);
    cp_sha256_final(&hash, work->board_sha256);
    return true;
}

/* Nothing in a Gerber file shows the difference between a net with this name and no net. */
static bool has_false_net(const CpFabWork *work)
{
    bool found = false;
    for (uint32_t i = 0U; i < work->board.net_count && !found; ++i) {
        found = cp_board_text_is(&work->board, work->board.nets[i].name, "N/C");
    }
    return found;
}

bool cp_fab_open_board(CpFabWork *work, const char *path, CpError *error)
{
    work->has_board = false;
    work->false_net = false;
    work->board_sha256[0] = '\0';
    if (path == NULL) {
        return true;
    }
    if (!cp_board_workspace_open_indexed(&work->board_file, path, (size_t)CP_BOARD_EDIT_SLACK,
                                         error)) {
        return false;
    }
    work->has_board = index_board(work, error);
    if (work->has_board) {
        cp_fab_read_arcs(work);
        work->false_net = has_false_net(work);
    } else {
        cp_board_workspace_release(&work->board_file);
    }
    return work->has_board;
}

void cp_fab_close_board(CpFabWork *work)
{
    if (work->has_board) {
        cp_board_workspace_release(&work->board_file);
        work->has_board = false;
    }
}

void cp_fab_board_name(const CpFabWork *work, CpBoardText text, char out[CP_FAB_OBJECT_CAP])
{
    out[0] = '\0';
    if (!cp_board_text_copy(&work->board, text, out, (size_t)CP_FAB_OBJECT_CAP)) {
        out[(size_t)CP_FAB_OBJECT_CAP - 1U] = '\0';
    }
}

bool cp_fab_board_text(const CpFabWork *work, CpBoardText text, char out[CP_FAB_CELL_CAP])
{
    out[0] = '\0';
    return cp_board_text_copy(&work->board, text, out, (size_t)CP_FAB_CELL_CAP);
}

uint32_t cp_fab_reference(CpFabWork *work, const CpBoardFootprint *part,
                          char name[CP_FAB_OBJECT_CAP])
{
    char full[CP_FAB_CELL_CAP];
    size_t len = 0U;
    cp_fab_board_name(work, part->reference, name);
    (void)cp_fab_board_text(work, part->reference, full);
    while (len < sizeof full && full[len] != '\0') {
        len++;
    }
    return cp_gerber_name(&work->store, full, len);
}

void cp_fab_pad_name(const CpFabWork *work, uint32_t pad, char out[CP_FAB_OBJECT_CAP])
{
    const CpBoardPad *record = &work->board.pads[pad];
    char part[CP_FAB_OBJECT_CAP] = {0};
    char number[CP_FAB_OBJECT_CAP];
    CpText text;
    if (record->footprint != CP_BOARD_NONE) {
        cp_fab_board_name(work, work->board.footprints[record->footprint].reference, part);
    }
    cp_fab_board_name(work, record->number, number);
    cp_text_init(&text, out, (size_t)CP_FAB_OBJECT_CAP);
    cp_text_add(&text, part);
    cp_text_add(&text, " pin ");
    cp_text_add(&text, number);
}

bool cp_fab_same_net(const CpFabWork *work, uint32_t object, CpBoardText net)
{
    const char *name = &work->store.names[work->store.objects[object].net];
    /* KiCad also writes this name for an object without a net. */
    bool none = (bool)(name[0] == '\0' || cp_text_is(name, "N/C"));
    return (bool)((none && net.len == 0U) || cp_board_text_is(&work->board, net, name));
}


CpFabReading cp_fab_board_thickness(const CpFabWork *work, int32_t *thickness)
{
    const CpBoardIndex *board = &work->board;
    CpFabReading found = CP_FAB_READ_NONE;
    for (uint32_t i = 0U; i < board->counts.others && found == CP_FAB_READ_NONE; ++i) {
        const CpBoardOther *other = &board->others[i];
        if (other->footprint == CP_BOARD_NONE && cp_board_text_is(board, other->type, "general")) {
            found = cp_fab_find_number(work, &other->source, "thickness", thickness);
        }
    }
    return found;
}

static bool next_part(char letter)
{
    return (bool)(((unsigned)letter & 0xC0U) == 0x80U);
}

/* The number of characters. A character of UTF-8 can have more than one byte. */
static size_t character_count(const char *text)
{
    size_t count = 0U;
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        count += next_part(text[i]) ? 0U : 1U;
    }
    return count;
}

/* The start of the last characters of the name that the netlist has. */
static size_t kept_part(const char *netlist, const char *board)
{
    size_t count = character_count(board);
    size_t skip = 0U;
    size_t at = 0U;
    if (character_count(netlist) == (size_t)CP_FAB_NETLIST_NAME && count > (size_t)CP_FAB_NETLIST_NAME) {
        skip = count - (size_t)CP_FAB_NETLIST_NAME;
    }
    while (skip > 0U) {
        at++;
        skip -= next_part(board[at]) ? 0U : 1U;
    }
    return at;
}

/* KiCad writes a short net name of the netlist in upper case, and '?' for each
 * letter that is not a visible ASCII letter. */
bool cp_fab_short_net(const char *netlist, const char *board)
{
    size_t i = 0U;
    size_t j = kept_part(netlist, board);
    while (netlist[i] != '\0' && board[j] != '\0') {
        char c = board[j];
        bool lower = (bool)(c >= 'a' && c <= 'z');
        int upper = lower ? c - ('a' - 'A') : c;
        bool visible = (bool)(c > ' ' && c <= '~');
        if (netlist[i] != c && netlist[i] != (visible ? upper : '?')) {
            return false;
        }
        /* KiCad writes one question mark for a letter of more than one byte. */
        bool one_mark = (bool)(netlist[i] != c && !visible);
        i++;
        j++;
        while (one_mark && next_part(board[j])) {
            j++;
        }
    }
    return (bool)(netlist[i] == board[j]);
}
