#include "board_lex.h"
#include "platform/platform.h"
#include "text.h"

enum {
    /* About 5 ms. */
    CHECK_TOKENS = 16384
};

void cp_board_lex_init(CpBoardLexer *lexer, const char *text, size_t len)
{
    lexer->text = text;
    lexer->len = len;
    lexer->pos = 0U;
    lexer->line = 1U;
    lexer->line_start = 0U;
    lexer->blank_line = true;
    lexer->tokens = 0U;
    lexer->problem = NULL;
}

static bool is_separator(char c)
{
    return (bool)(c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '('
                  || c == ')' || c == '|' || c == '\0');
}

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static size_t skip_digits(const char *text, size_t pos, size_t len)
{
    while (pos < len && is_digit(text[pos])) {
        pos++;
    }
    return pos;
}

static size_t skip_sign(const char *text, size_t pos, size_t len)
{
    return pos < len && (text[pos] == '-' || text[pos] == '+') ? pos + 1U : pos;
}

/* A number has at least one digit, an optional fraction and an optional
 * exponent, and it must use the complete token. */
static bool is_number(const char *text, size_t len)
{
    size_t pos = skip_sign(text, 0U, len);
    size_t whole = pos;
    pos = skip_digits(text, pos, len);
    bool digits = (bool)(pos > whole);
    if (pos < len && text[pos] == '.') {
        size_t fraction = pos + 1U;
        pos = skip_digits(text, fraction, len);
        digits = (bool)(digits || pos > fraction);
    }
    if (digits && pos < len && (text[pos] == 'e' || text[pos] == 'E')) {
        size_t exponent = skip_sign(text, pos + 1U, len);
        pos = skip_digits(text, exponent, len);
        digits = (bool)(pos > exponent);
    }
    return (bool)(digits && pos == len);
}

static void new_line(CpBoardLexer *lexer)
{
    lexer->line++;
    lexer->line_start = lexer->pos;
    lexer->blank_line = true;
}

/* A line whose first visible character is '#' is a comment. Stop before the
 * end of the line, so the caller counts it. */
static void skip_comment(CpBoardLexer *lexer)
{
    size_t start = lexer->pos;
    while (lexer->pos < lexer->len && lexer->text[lexer->pos] != '\n'
           && lexer->text[lexer->pos] != '\0') {
        lexer->pos++;
    }
    if (!cp_utf8_valid(lexer->text + start, lexer->pos - start)) {
        lexer->pos = start;
        lexer->problem = "A comment is not valid UTF-8.";
    }
}

static void skip_space(CpBoardLexer *lexer)
{
    while (lexer->pos < lexer->len && lexer->problem == NULL) {
        char c = lexer->text[lexer->pos];
        if (c == '\n') {
            lexer->pos++;
            new_line(lexer);
        } else if (c == ' ' || c == '\t' || c == '\r') {
            lexer->pos++;
        } else if (c == '#' && lexer->blank_line) {
            skip_comment(lexer);
        } else {
            return;
        }
    }
}

/* A backslash protects only a quote or another backslash. KiCad reads all
 * other escapes from the characters that follow. */
static void read_string(CpBoardLexer *lexer, CpBoardToken *token)
{
    const char *text = lexer->text;
    unsigned char seen = 0U;
    size_t pos = lexer->pos + 1U;
    while (pos < lexer->len && text[pos] != '"') {
        if (text[pos] == '\n' || text[pos] == '\0') {
            break;
        }
        if (text[pos] == '\\' && pos + 1U < lexer->len
            && (text[pos + 1U] == '"' || text[pos + 1U] == '\\')) {
            pos++;
        }
        seen = (unsigned char)(seen | (unsigned char)text[pos]);
        pos++;
    }
    if (pos >= lexer->len || text[pos] != '"') {
        lexer->problem = pos < lexer->len && text[pos] == '\0'
            ? "A string contains a NUL byte."
            : "A string has no closing quote on its line.";
        return;
    }
    pos++;
    token->len = pos - lexer->pos;
    if (seen >= 0x80U && !cp_utf8_valid(text + lexer->pos, token->len)) {
        lexer->problem = "A string is not valid UTF-8.";
        return;
    }
    token->kind = CP_BOARD_STRING;
    lexer->pos = pos;
}

static void read_symbol(CpBoardLexer *lexer, CpBoardToken *token)
{
    const char *text = lexer->text;
    unsigned char seen = 0U;
    size_t pos = lexer->pos;
    while (pos < lexer->len && !is_separator(text[pos])) {
        seen = (unsigned char)(seen | (unsigned char)text[pos]);
        pos++;
    }
    token->len = pos - lexer->pos;
    if (token->len == 0U) {
        lexer->problem = "The file contains a NUL byte.";
        return;
    }
    if (seen >= 0x80U && !cp_utf8_valid(text + lexer->pos, token->len)) {
        lexer->problem = "A word is not valid UTF-8.";
        return;
    }
    token->kind = text[lexer->pos] <= '9' && is_number(text + lexer->pos, token->len)
        ? CP_BOARD_NUMBER : CP_BOARD_SYMBOL;
    lexer->pos = pos;
}

void cp_board_lex_next(CpBoardLexer *lexer, CpBoardToken *token)
{
    lexer->tokens++;
    if (lexer->tokens % (unsigned)CHECK_TOKENS == 0U && cp_platform_interrupted()) {
        lexer->problem = "The read was stopped.";
    }
    if (lexer->problem == NULL) {
        skip_space(lexer);
    }
    token->kind = CP_BOARD_BAD;
    token->start = lexer->pos;
    token->len = 0U;
    token->line = lexer->line;
    token->column = lexer->pos - lexer->line_start + 1U;
    if (lexer->problem != NULL) {
        return;
    }
    if (lexer->pos >= lexer->len) {
        token->kind = CP_BOARD_END;
        return;
    }
    lexer->blank_line = false;
    char c = lexer->text[lexer->pos];
    if (c == '"') {
        read_string(lexer, token);
        return;
    }
    if (c != '(' && c != ')' && c != '|') {
        read_symbol(lexer, token);
        return;
    }
    token->kind = c == '(' ? CP_BOARD_OPEN
        : (c == ')' ? CP_BOARD_CLOSE : CP_BOARD_BAR);
    token->len = 1U;
    lexer->pos++;
}
