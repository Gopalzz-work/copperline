/* Fuzz mode "board" of copperline-fuzz-parser. */
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include "../src/board.h"
#include "../src/board_edit.h"
#include "parts_fuzz.h"

CpPartsFuzz cp_fuzz_board;

/* Read a board and edit the track with the UUID "a". The edit must give a board
 * that the reader accepts again. A crash tells the fuzzer that it does not. */
int cp_fuzz_board(const CpFuzzInput *input, unsigned *sink)
{
    static CpBoardInfo info; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    static CpBoardInfo after; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpBoardQuery query = {"a", NULL, 0U};
    CpBoardTrack track;
    CpError error;
    bool ok = cp_board_read(input->data, input->len, &query, &info, &error);
    *sink ^= (unsigned)ok;
    *sink ^= (unsigned)info.unknown.total;
    if (!ok || !cp_board_track_read(input->data, &info, &track, &error)) {
        return 0;
    }
    CpBoardWorkspace work = {input->data, input->capacity, input->len, 0U, NULL, 0U};
    CpBoardEdit edit = {track.width_start, track.width_end, "0.125"};
    if (!cp_board_edit_apply(&work, &edit, &query, &info, &after, &error)) {
        if (work.capacity - input->len >= sizeof "0.125") {
            abort();
        }
        return 0;
    }
    ok = (bool)(cp_board_read(work.data, work.len, &query, &after, &error)
                && cp_board_track_read(work.data, &after, &track, &error)
                && track.width == 125000);
    if (!ok) {
        abort();
    }
    return 0;
}
