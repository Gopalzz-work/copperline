#ifndef COPPERLINE_BOARD_FORMAT_H
#define COPPERLINE_BOARD_FORMAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The KiCad board formats as data. CMake generates the tables from the files
 * profiles/kicad-<version>-board.json. See docs/kicad-board-format.md. */

enum {
    CP_BOARD_MAX_COUNTS = 64,
    /* The header is in the first lists of a board. */
    CP_BOARD_HEADER_LISTS = 8,
    CP_BOARD_NOT_COUNTED = 65535
};

/* The kinds of free values that a context accepts, as bits. */
enum {
    CP_BOARD_VALUE_NUMBER = 1,
    CP_BOARD_VALUE_STRING = 2,
    CP_BOARD_VALUE_SYMBOL = 4,
    CP_BOARD_VALUE_BAR = 8
};

/* One child list or one closed-list word of a context. counter is the index of
 * the reported count of a list. More than one list can use the same count. */
typedef struct {
    const char *name;
    uint16_t target;
    uint16_t counter;
    bool legacy;
} CpBoardEntry;

/* The rules for the content of one list. Entries first_list to first_word - 1
 * are child lists. Entries first_word to end - 1 are words. Both ranges are
 * sorted by name. */
typedef struct {
    const char *name;
    uint16_t first_list;
    uint16_t first_word;
    uint16_t end;
    uint32_t max_values;
    uint32_t lengths;
    uint32_t values;
    bool identity;
} CpBoardContext;

/* A generator and version whose boards can be edited. A format without writers
 * is read-only: writers is NULL and writer_count is 0. */
typedef struct {
    const char *generator;
    const char *version;
} CpBoardWriter;

typedef struct {
    uint32_t number;
    const char *kicad;
    const char *profile;
    const char *root_name;
    uint16_t root;
    const CpBoardContext *contexts;
    size_t context_count;
    const CpBoardEntry *entries;
    size_t entry_count;
    const CpBoardWriter *writers;
    size_t writer_count;
    const char *const *count_names;
    size_t count_total;
    /* false if the board index does not know the positions of this format. */
    bool indexed;
} CpBoardFormat;

size_t cp_board_format_count(void);
const CpBoardFormat *cp_board_format_at(size_t index);
const CpBoardFormat *cp_board_format_find(uint32_t number);
const CpBoardFormat *cp_board_format_newest(void);
/* The format to convert an older board to: the newest format with a writer
 * that is newer than number, or the newest format if there is none. */
const CpBoardFormat *cp_board_format_upgrade(uint32_t number);
bool cp_board_format_writer(const CpBoardFormat *format, const char *generator,
                            const char *version);

/* Find a child list or a word. Return the entry index or entry_count. */
size_t cp_board_find_list(const CpBoardFormat *format, uint16_t context,
                          const char *name, size_t len);
size_t cp_board_find_word(const CpBoardFormat *format, uint16_t context,
                          const char *name, size_t len);

#endif
