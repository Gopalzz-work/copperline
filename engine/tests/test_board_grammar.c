/* Compare the entries of one board format with the entries that a set of
 * boards uses.
 *
 * Usage: copperline-board-grammar <format> <current-boards...> [--legacy <legacy-boards...>]
 *
 * Current boards must be valid and must use every entry that is not marked
 * legacy. They must not use a legacy entry. Legacy boards must use every
 * legacy entry. */
#include <stdio.h>
#include <stdlib.h>
#include "board.h"
#include "board_workspace.h"
#include "text.h"

enum { MAX_ENTRIES = 8192, CURRENT = 1, LEGACY = 2 };

static CpBoardInfo info;
static unsigned char seen[MAX_ENTRIES];
static unsigned char used[MAX_ENTRIES];

static bool read_file(const char *path, const CpBoardFormat *format,
                      unsigned char bit)
{
    CpBoardWorkspace board;
    CpError error;
    for (size_t i = 0U; i < (size_t)MAX_ENTRIES; ++i) {
        seen[i] = 0U;
    }
    if (!cp_board_workspace_open(&board, path, &error)) {
        printf("FAIL %s: %s\n", path, error.message);
        return false;
    }
    CpBoardQuery query = {NULL, seen, (size_t)MAX_ENTRIES};
    bool valid = cp_board_read(board.data, board.len, &query, &info, &error);
    if (!valid) {
        printf("FAIL %s: %s %s\n", path, error.reason, error.message);
        for (size_t i = 0U; i < info.unknown.listed; ++i) {
            printf("  unknown %s line %zu count %zu\n", info.unknown.items[i].path,
                   info.unknown.items[i].line, info.unknown.items[i].count);
        }
    } else if (info.format != format) {
        printf("FAIL %s: the board has another format\n", path);
        valid = false;
    }
    /* Only a legacy rule for every name accepts these lists. A current board
     * must not have one: it can be a new item without a rule of its own. */
    for (size_t i = 0U; bit == (unsigned char)CURRENT && i < info.skipped.listed; ++i) {
        printf("FAIL %s: no rule has the name of %s line %zu count %zu\n", path,
               info.skipped.items[i].path, info.skipped.items[i].line,
               info.skipped.items[i].count);
        valid = false;
    }
    for (size_t i = 0U; valid && i < format->entry_count; ++i) {
        if (seen[i] != 0U) {
            used[i] = (unsigned char)(used[i] | bit);
        }
    }
    cp_board_workspace_release(&board);
    return valid;
}

static size_t check_entry(const CpBoardFormat *format, const CpBoardContext *context,
                          size_t index)
{
    const CpBoardEntry *entry = &format->entries[index];
    const char *kind = index < context->first_word ? "list" : "word";
    if (!entry->legacy && (used[index] & (unsigned char)CURRENT) == 0U) {
        printf("FAIL no current fixture has the %s %s/%s\n", kind, context->name,
               entry->name);
        return 1U;
    }
    if (entry->legacy && (used[index] & (unsigned char)CURRENT) != 0U) {
        printf("FAIL a current fixture has the legacy %s %s/%s\n", kind,
               context->name, entry->name);
        return 1U;
    }
    if (entry->legacy && (used[index] & (unsigned char)LEGACY) == 0U) {
        printf("FAIL no legacy fixture has the legacy %s %s/%s\n", kind,
               context->name, entry->name);
        return 1U;
    }
    return 0U;
}

int main(int argc, char **argv)
{
    unsigned char bit = (unsigned char)CURRENT;
    size_t failures = 0U;
    size_t legacy = 0U;
    const CpBoardFormat *format = argc < 3 ? NULL
        : cp_board_format_find((uint32_t)strtoul(argv[1], NULL, 10));
    if (format == NULL || format->entry_count > (size_t)MAX_ENTRIES) {
        printf("FAIL the first argument must be a supported board format\n");
        return 2;
    }
    for (int i = 2; i < argc; ++i) {
        if (cp_text_is(argv[i], "--legacy")) {
            bit = (unsigned char)LEGACY;
        } else if (!read_file(argv[i], format, bit)) {
            failures++;
        }
    }
    for (size_t c = 0U; c < format->context_count; ++c) {
        const CpBoardContext *context = &format->contexts[c];
        for (size_t i = context->first_list; i < context->end; ++i) {
            failures += check_entry(format, context, i);
            legacy += format->entries[i].legacy ? 1U : 0U;
        }
    }
    printf("%s: %d boards, %zu entries, %zu legacy, %zu failures\n",
           failures == 0U ? "PASS" : "FAIL", argc - 2, format->entry_count, legacy,
           failures);
    return failures == 0U ? 0 : 1;
}
