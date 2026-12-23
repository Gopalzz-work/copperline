#include "board.h"
#include "fab.h"
#include "gerber_macro.h"
#include "text.h"

enum { THICKNESS_STEP_NM = 10000 };

static bool index_board(CpFabWork *work, CpError *error)
{
    CpBoardInfo info;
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

bool cp_fab_open_board(CpFabWork *work, const char *path, CpError *error)
{
    work->has_board = false;
    work->board_sha256[0] = '\0';
    if (path == NULL) {
        return true;
    }
    if (!cp_board_workspace_open_indexed(&work->board_file, path, (size_t)CP_BOARD_EDIT_SLACK,
                                         error)) {
        return false;
    }
    work->has_board = index_board(work, error);
    if (!work->has_board) {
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

uint32_t cp_fab_reference(CpFabWork *work, const CpBoardFootprint *part,
                          char name[CP_FAB_OBJECT_CAP])
{
    size_t len = 0U;
    cp_fab_board_name(work, part->reference, name);
    while (name[len] != '\0') {
        len++;
    }
    return cp_gerber_name(&work->store, name, len);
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
    bool none = (bool)(name[0] == '\0' || cp_text_is(name, "N/C"));
    return none ? (bool)(net.len == 0U) : cp_board_text_is(&work->board, net, name);
}

/* The text starts with the word. */
static bool word_at(const char *text, size_t left, const char *word)
{
    size_t i = 0U;
    while (i < left && word[i] != '\0' && text[i] == word[i]) {
        i++;
    }
    return (bool)(word[i] == '\0');
}

/* The number that starts here and ends at a bracket is the thickness of the job. */
static bool same_thickness(const CpFabWork *work, const char *number, size_t left)
{
    size_t size = 0U;
    int64_t value = 0;
    while (size < left && number[size] != ')') {
        size++;
    }
    return (bool)(!cp_gerber_decimal(number, size, &value)
        || (value - work->thickness <= THICKNESS_STEP_NM
            && work->thickness - value <= THICKNESS_STEP_NM));
}

/* KiCad writes (general (thickness 1.6)). */
static bool general_thickness(const CpFabWork *work, const CpBoardOther *general)
{
    static const char word[] = "(thickness ";
    size_t size = sizeof word - 1U;
    for (size_t at = general->source.start; at < general->source.end; ++at) {
        size_t left = general->source.end - at;
        if (word_at(&work->board.text[at], left, word)) {
            return same_thickness(work, &work->board.text[at + size], left - size);
        }
    }
    return true;
}

bool cp_fab_board_thickness(const CpFabWork *work)
{
    const CpBoardIndex *board = &work->board;
    bool same = true;
    for (uint32_t i = 0U; i < board->counts.others && same; ++i) {
        const CpBoardOther *other = &board->others[i];
        if (other->footprint == CP_BOARD_NONE && cp_board_text_is(board, other->type, "general")) {
            same = general_thickness(work, other);
        }
    }
    return same;
}

/* KiCad writes a short net name of the netlist in upper case, and '?' for each
 * letter that is not a visible ASCII letter. */
bool cp_fab_short_net(const char *netlist, const char *board)
{
    size_t i = 0U;
    size_t j = 0U;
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
        while (one_mark && ((unsigned)board[j] & 0xC0U) == 0x80U) {
            j++;
        }
    }
    return (bool)(netlist[i] == board[j]);
}

/* The name of a board net in the netlist, or 0. */
static uint32_t netlist_net(const CpFabWork *work, CpBoardText text)
{
    char name[CP_FAB_OBJECT_CAP];
    cp_fab_board_name(work, text, name);
    for (size_t i = 0U; i < work->netlist.count && name[0] != '\0'; ++i) {
        uint32_t net = work->netlist.points[i].net;
        if (net != 0U && cp_fab_short_net(&work->store.names[net], name)) {
            return net;
        }
    }
    return 0U;
}

static void add_tie(CpFabWork *work, uint32_t left, uint32_t right)
{
    if (left != 0U && right != 0U && left != right && work->tie_count < (size_t)CP_FAB_MAX_TIES) {
        CpFabTie tie = {left < right ? left : right, left < right ? right : left, false};
        work->ties[work->tie_count] = tie;
        work->tie_count++;
    }
}

static void add_tie_part(CpFabWork *work, const CpBoardFootprint *footprint)
{
    char name[CP_FAB_OBJECT_CAP];
    if (work->tie_part_count < (size_t)CP_FAB_MAX_TIES) {
        work->tie_parts[work->tie_part_count] = cp_fab_reference(work, footprint, name);
        work->tie_part_count++;
    }
}

void cp_fab_find_ties(CpFabWork *work)
{
    const CpBoardIndex *board = &work->board;
    work->tie_count = 0U;
    work->tie_part_count = 0U;
    for (uint32_t i = 0U; work->has_board && i < board->counts.footprints; ++i) {
        const CpBoardFootprint *footprint = &board->footprints[i];
        uint32_t first = 0U;
        if (footprint->net_tie) {
            add_tie_part(work, footprint);
        }
        for (uint32_t j = 0U; footprint->net_tie && j < footprint->pad_count; ++j) {
            const CpBoardPad *pad = &board->pads[footprint->first_pad + j];
            uint32_t net = netlist_net(work, pad->net_name);
            add_tie(work, first, net);
            first = first == 0U ? net : first;
        }
    }
}

