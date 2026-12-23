#include "board.h"
#include "fab.h"
#include "text.h"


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

/* KiCad writes a short net name of the netlist in upper case, and '?' for each
 * letter that is not a visible ASCII letter. */
static bool same_net(const char *netlist, const char *board)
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
        i++;
        j++;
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
        if (net != 0U && same_net(&work->store.names[net], name)) {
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

void cp_fab_find_ties(CpFabWork *work)
{
    const CpBoardIndex *board = &work->board;
    work->tie_count = 0U;
    for (uint32_t i = 0U; work->has_board && i < board->counts.footprints; ++i) {
        const CpBoardFootprint *footprint = &board->footprints[i];
        uint32_t first = 0U;
        for (uint32_t j = 0U; footprint->net_tie && j < footprint->pad_count; ++j) {
            const CpBoardPad *pad = &board->pads[footprint->first_pad + j];
            uint32_t net = netlist_net(work, pad->net_name);
            add_tie(work, first, net);
            first = first == 0U ? net : first;
        }
    }
}

