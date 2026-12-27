#ifndef COPPERLINE_BOARD_LEX_H
#define COPPERLINE_BOARD_LEX_H

#include <stdbool.h>
#include <stddef.h>

/* Tokens of a KiCad board file. The rules follow KiCad's own board lexer:
 * comment lines, the separate '|' token and string escapes. */
typedef enum {
    CP_BOARD_END = 0,
    CP_BOARD_OPEN = 1,
    CP_BOARD_CLOSE = 2,
    CP_BOARD_STRING = 3,
    CP_BOARD_SYMBOL = 4,
    CP_BOARD_NUMBER = 5,
    CP_BOARD_BAR = 6,
    CP_BOARD_BAD = 7
} CpBoardTokenKind;

/* start and len cover the raw bytes. A string token includes its quotes.
 * line and column start at 1. The column counts bytes. */
typedef struct {
    CpBoardTokenKind kind;
    size_t start;
    size_t len;
    size_t line;
    size_t column;
} CpBoardToken;

typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    size_t line;
    size_t line_start;
    bool blank_line;
    /* The number of tokens up to now. */
    unsigned tokens;
    const char *problem;
} CpBoardLexer;

void cp_board_lex_init(CpBoardLexer *lexer, const char *text, size_t len);
/* Read the next token. A CP_BOARD_BAD token sets lexer->problem. All reads of a
 * board use this function, so it also looks if the caller stops the operation. */
void cp_board_lex_next(CpBoardLexer *lexer, CpBoardToken *token);

#endif
