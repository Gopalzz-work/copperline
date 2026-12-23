/* Unit tests for the memory of an open board with an index. The one argument is
 * a private directory. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "../src/board_workspace.h"

static int failures = 0;

static void check(bool ok, const char *label)
{
    if (!ok) {
        failures++;
        printf("FAIL %s\n", label);
    }
}

static bool write_board(const char *path, size_t len)
{
    FILE *file = fopen(path, "wb");
    bool ok = (bool)(file != NULL);
    for (size_t i = 0U; ok && i < len; i++) {
        ok = (bool)(fputc('a' + (int)(i % 26U), file) != EOF);
    }
    if (file != NULL && fclose(file) != 0) {
        ok = false;
    }
    return ok;
}

/* The free bytes and the index are after the board, and each byte of them can
 * be written without a change to the other parts. */
static void test_sizes(const char *path, size_t len)
{
    static const struct {
        size_t request;
        size_t expected;
    } cases[] = {
        {0U, CP_BOARD_EDIT_SLACK},
        {CP_BOARD_EDIT_SLACK, CP_BOARD_EDIT_SLACK},
        {CP_BOARD_EDIT_SLACK + 1U, CP_BOARD_EDIT_SLACK + 1U},
        {CP_BOARD_MAX_EDIT, CP_BOARD_MAX_EDIT},
        {(size_t)-1, CP_BOARD_MAX_EDIT}
    };
    CpBoardWorkspace plain;
    CpBoardWorkspace board;
    CpError error;
    check(write_board(path, len), "write the board");
    if (!cp_board_workspace_open(&plain, path, &error)) {
        check(false, "open without an index");
        return;
    }
    check(plain.index == NULL && plain.index_size == 0U
          && plain.capacity == len + (size_t)CP_BOARD_EDIT_SLACK, "no index");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; i++) {
        if (!cp_board_workspace_open_indexed(&board, path, cases[i].request, &error)) {
            check(false, "open with an index");
            continue;
        }
        size_t offset = (size_t)(board.index - (unsigned char *)board.data);
        check(board.len == len && board.capacity == len + cases[i].expected, "free bytes");
        check(offset >= board.capacity && offset < board.capacity + 16U
              && offset % 16U == 0U, "index position");
        check(board.index_size == len + len / 2U + (size_t)CP_BOARD_INDEX_BASE, "index size");
        check(board.hash == plain.hash, "hash");
        memset(board.data + board.len, 0x55, board.capacity - board.len);
        memset(board.index, 0xAA, board.index_size);
        check(memcmp(board.data, plain.data, len) == 0
              && board.data[board.capacity - 1U] == 0x55, "separate parts");
        cp_board_workspace_release(&board);
        check(board.data == NULL && board.index == NULL && board.index_size == 0U, "release");
    }
    cp_board_workspace_release(&plain);
}

int main(int argc, char **argv)
{
    char path[1024];
    CpBoardWorkspace board;
    CpError error;
    if (argc != 2) {
        return 2;
    }
    int length = snprintf(path, sizeof path, "%s/indexed-board.kicad_pcb", argv[1]);
    if (length < 0 || (size_t)length >= sizeof path) {
        return 2;
    }
    (void)remove(path);
    check(!cp_board_workspace_open_indexed(&board, path, 0U, &error)
          && board.data == NULL && board.index == NULL && board.index_size == 0U,
          "a missing board has no index");
    for (size_t len = 0U; len <= 33U; len++) {
        test_sizes(path, len);
    }
    test_sizes(path, 100000U);
    (void)remove(path);
    if (failures == 0) {
        printf("board workspace tests passed\n");
    }
    return failures == 0 ? 0 : 1;
}
