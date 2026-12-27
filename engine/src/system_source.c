#include "system_sim.h"
#include "text.h"

/* A lexer for the part of the Modelica language that a model can use. It
 * reads comments, strings, names, numbers and operators, and it refuses each
 * construct that can reach files, programs or other code. Where the compiler
 * could read a text in another way, the filter refuses the text. */
typedef struct {
    const char *text;
    size_t len;
    size_t at;
    size_t line;
    CpError *error;
} Lexer;

enum { WORD_CAP = 64 };

static bool refuse(const Lexer *l, bool malformed, const char *what)
{
    char line[24];
    CpText text;
    cp_text_init(&text, line, sizeof line);
    cp_text_uint(&text, (unsigned long long)l->line);
    const CpSystemRefusal bad = {
        CP_STATUS_INPUT, "invalid_input", "malformed_model",
        "Correct the model file, and run the command again.",
        {"The model has ", what, " in line ", line, "."}};
    const CpSystemRefusal scope = {
        CP_STATUS_SCOPE, "unsupported_model", "unsupported_model",
        "Write the behaviour with equations of the model itself, and run the command again.",
        {"The model uses ", what, " in line ", line,
         ". Copperline does not run a model with this construct."}};
    return cp_system_refuse(l->error, malformed ? &bad : &scope);
}

static char peek(const Lexer *l, size_t ahead)
{
    return (char)(ahead < l->len - l->at ? l->text[l->at + ahead] : '\0');
}

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static bool is_letter(char c)
{
    return (bool)((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                  || c == '_');
}

static void step(Lexer *l)
{
    if (l->text[l->at] == '\n') {
        l->line++;
    }
    l->at++;
}

static void skip_line(Lexer *l)
{
    while (l->at < l->len && l->text[l->at] != '\n') {
        l->at++;
    }
}

/* Comments do not nest. The compiler reads a second start in a comment in the
 * same way. */
static bool skip_block(Lexer *l)
{
    const Lexer start = *l;
    l->at += 2U;
    while (l->at < l->len) {
        if (peek(l, 0U) == '*' && peek(l, 1U) == '/') {
            l->at += 2U;
            return true;
        }
        step(l);
    }
    return refuse(&start, true, "a comment without an end");
}

static bool skip_string(Lexer *l)
{
    const Lexer start = *l;
    l->at++;
    while (l->at < l->len) {
        const char c = peek(l, 0U);
        if (c == '"') {
            l->at++;
            return true;
        }
        if (c == '\\' && l->at + 1U < l->len) {
            l->at++;
        }
        step(l);
    }
    return refuse(&start, true, "a string without an end");
}

static void skip_digits(Lexer *l)
{
    while (is_digit(peek(l, 0U))) {
        l->at++;
    }
}

/* An exponent needs a digit. Without it, the letter e starts a name. */
static void skip_number(Lexer *l)
{
    skip_digits(l);
    if (peek(l, 0U) == '.') {
        l->at++;
        skip_digits(l);
    }
    const char e = peek(l, 0U);
    if (e != 'e' && e != 'E') {
        return;
    }
    const char sign = peek(l, 1U);
    const size_t skip = sign == '+' || sign == '-' ? 2U : 1U;
    if (is_digit(peek(l, skip))) {
        l->at += skip;
        skip_digits(l);
    }
}

static bool starts_with(const char *text, const char *prefix) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (prefix[i] != '\0' && text[i] == prefix[i]) {
        i++;
    }
    return (bool)(prefix[i] == '\0');
}

/* Names that load code or files, print, end the run early, or show a path. The
 * other scripting functions of OpenModelica are only in the package
 * OpenModelica, so a model cannot call them without the name of the package.
 * But a function of the model with the name of a function of the script build.mos
 * can hide it: with an own getErrorString, OpenModelica 1.28 does not show a
 * warning of the compile. So a model cannot use the names of the script. */
static bool is_forbidden(const char *word)
{
    static const char *const words[] = {
        "external", "annotation", "import", "within", "pure", "impure",
        "Modelica", "ModelicaServices", "Complex", "ExternalObject",
        "loadResource", "terminate", "print", "classDirectory",
        "getInstanceName", "getErrorString", "buildModel", "cd", "loadFile",
        "getEnvironmentVar", "setCommandLineOptions"};
    static const char *const prefixes[] = {
        "OpenModelica", "ModelicaInternal", "OMC", "__"};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (cp_text_is(word, words[i])) {
            return true;
        }
    }
    for (size_t i = 0U; i < sizeof prefixes / sizeof prefixes[0]; ++i) {
        if (starts_with(word, prefixes[i])) {
            return true;
        }
    }
    return false;
}

/* A word that is longer than the buffer still keeps each forbidden prefix. */
static bool check_word(Lexer *l)
{
    char word[WORD_CAP];
    CpText text;
    cp_text_init(&text, word, sizeof word);
    while (is_letter(peek(l, 0U)) || is_digit(peek(l, 0U))) {
        cp_text_char(&text, peek(l, 0U));
        l->at++;
    }
    if (!is_forbidden(word)) {
        return true;
    }
    char what[WORD_CAP + 16];
    cp_text_init(&text, what, sizeof what);
    cp_text_add(&text, "the name ");
    cp_text_add(&text, word);
    return refuse(l, false, what);
}

static bool check_symbol(Lexer *l)
{
    static const char symbols[] = "()[]{},;:=+-*/^.<>";
    const char c = peek(l, 0U);
    if ((unsigned char)c > 126U) {
        return refuse(l, false,
                      "a character that is not ASCII outside a comment and a string");
    }
    if (c == '\'') {
        return refuse(l, false, "a name in single quotation marks");
    }
    for (size_t i = 0U; i < sizeof symbols - 1U; ++i) {
        if (c == symbols[i]) {
            l->at++;
            return true;
        }
    }
    char what[] = "the character ?";
    what[sizeof what - 2U] = c;
    return refuse(l, false, what);
}

static bool check_token(Lexer *l)
{
    const char c = peek(l, 0U);
    const char next = peek(l, 1U);
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
        step(l);
        return true;
    }
    if (c == '/' && next == '/') {
        skip_line(l);
        return true;
    }
    if (c == '/' && next == '*') {
        return skip_block(l);
    }
    if (c == '"') {
        return skip_string(l);
    }
    if (is_digit(c)) {
        skip_number(l);
        return true;
    }
    return is_letter(c) ? check_word(l) : check_symbol(l);
}

/* A carriage return without a line feed can end a comment for one program and
 * not for another, so it is not permitted. */
static bool check_characters(Lexer *l)
{
    while (l->at < l->len) {
        const unsigned char c = (unsigned char)peek(l, 0U);
        const bool lone = (bool)(c == (unsigned char)'\r'
                                 && peek(l, 1U) != '\n');
        if (lone || c == 127U
            || (c < 32U && c != (unsigned char)'\t'
                && c != (unsigned char)'\r' && c != (unsigned char)'\n')) {
            return refuse(l, true, "a control character");
        }
        step(l);
    }
    l->at = 0U;
    l->line = 1U;
    return true;
}

bool cp_system_source_check(const char *text, size_t len, CpError *error)
{
    if (text == NULL || error == NULL) {
        return false;
    }
    cp_error_clear(error);
    Lexer l = {text, len, 0U, 1U, error};
    if (len == 0U) {
        return refuse(&l, true, "no text");
    }
    if (len > (size_t)CP_SYSTEM_MODEL_MAX_BYTES) {
        const CpSystemRefusal large = {
            CP_STATUS_INPUT, "invalid_input", "limit_exceeded",
            "Use a smaller model file.",
            {"The model file is larger than 256 KiB."}};
        return cp_system_refuse(error, &large);
    }
    if (!cp_utf8_valid(text, len)) {
        const CpSystemRefusal encoding = {
            CP_STATUS_INPUT, "invalid_input", "malformed_model",
            "Save the model file as UTF-8, and run the command again.",
            {"The model file is not valid UTF-8."}};
        return cp_system_refuse(error, &encoding);
    }
    if (!check_characters(&l)) {
        return false;
    }
    /* Each token has at least one byte. */
    while (l.at < l.len) {
        if (!check_token(&l)) {
            return false;
        }
    }
    return true;
}
