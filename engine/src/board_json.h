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

#endif
