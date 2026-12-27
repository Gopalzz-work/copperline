#ifndef COPPERLINE_BOARD_JSON_H
#define COPPERLINE_BOARD_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sink.h"

/* A small JSON writer for the board reports. A failed write stays recorded.
 * bytes is the size of the text up to now. A byte of a character outside ASCII
 * counts two times, because such a character can need more tokens. Without an
 * output, the writer only counts: this measures a part before it is written. */
typedef struct {
    CpSink *out;
    bool failed;
    size_t bytes;
} CpBoardJson;

/* The output can be a stream or a buffer, so the command line and the MCP
 * server get the same bytes from one writer. */
void cp_board_json_init(CpBoardJson *json, CpSink *out);
/* Write a part of the document as it is. */
void cp_board_json_raw(CpBoardJson *json, const char *text);
/* Write a value. A character that a person cannot see and a character that
 * changes the direction of the text become an escape. A byte that is not valid
 * UTF-8 becomes the replacement character. */
void cp_board_json_string(CpBoardJson *json, const char *text);
void cp_board_json_uint(CpBoardJson *json, unsigned long long value);
void cp_board_json_int(CpBoardJson *json, int32_t value);
void cp_board_json_bool(CpBoardJson *json, bool value);
/* Write an angle in degrees with up to six decimals. */
void cp_board_json_angle(CpBoardJson *json, double value);
void cp_board_json_hash(CpBoardJson *json, uint64_t hash);
/* Write the name of an object member. The first form also opens the object.
 * The second form starts with the comma. */
void cp_board_json_first(CpBoardJson *json, const char *name);
void cp_board_json_field(CpBoardJson *json, const char *name);
/* Write the end of the document. Return false if a write failed. */
bool cp_board_json_finish(CpBoardJson *json);

/* A list in pages. A page has at most max entries, and only entries for which it
 * has the bytes. Its first entry always gets a place, so that the next page can
 * start after it. */
typedef struct {
    size_t from;  /* The first entry of the page, from 0. */
    size_t max;
    size_t size;  /* The bytes of an empty page. */
    size_t left;
    size_t count; /* The entries of this page up to now. */
    bool full;
} CpBoardJsonPage;

enum {
    /* A reply without --limit has at most 1,500 tokens, and each reply has at
     * most 8,000. These are the sizes of the report with its page. A page has
     * at least CP_BOARD_PAGE_MIN bytes, also after a long path. */
    CP_BOARD_REPORT_SHORT = 2850,
    CP_BOARD_REPORT_LONG = 15000,
    CP_BOARD_PAGE_MIN = 500
};

/* Start the page. limit is 0 if the user gave none. */
void cp_board_json_page_open(CpBoardJson *json, CpBoardJsonPage *page, const char *name,
                             uint32_t from, uint32_t limit, size_t total);
/* Reserve the bytes of the next entry. Return false if the page is full. */
bool cp_board_json_page_take(CpBoardJson *json, CpBoardJsonPage *page, size_t bytes);
void cp_board_json_page_close(CpBoardJson *json, const CpBoardJsonPage *page, size_t total);


#endif
