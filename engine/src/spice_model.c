#include "spice_model.h"
#include "text.h"

/* The characters of a statement, with the letters and the digits. The list has
 * none of $ ; " \ ` # @ and the square brackets, because ngspice uses them for
 * comments, commands and other data. */
static const char allowed[] = " _+-*/().,=<>{}'^&|!?:~";

typedef struct {
    CpSpiceLibrary *library;
    CpError *error;
    const char *text;
    size_t length;
    size_t position;
    size_t file;
    /* line is the current line, and start the first line of the statement. */
    size_t line;
    size_t start;
    size_t used;
    /* The open subcircuit, or CP_SPICE_NONE. */
    int open;
} Reader;

/* A word of the statement. */
typedef struct {
    const char *text;
    size_t count;
} Word;

static bool refuse(Reader *r, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    char full[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, full, sizeof full);
    cp_text_add(&text, "Line ");
    cp_text_uint(&text, (unsigned long long)r->start);
    cp_text_add(&text, " of a model file: ");
    cp_text_add(&text, message);
    if (r->error->status == CP_STATUS_OK) {
        cp_error_set(r->error, CP_STATUS_INPUT, "invalid_input", reason, full,
            "Use a model file with only subcircuits, models, parameters and functions, and review it again.");
    }
    return false;
}

static bool malformed(Reader *r, const char *message)
{
    return refuse(r, "malformed_model", message);
}

static bool limit(Reader *r)
{
    return refuse(r, "limit_exceeded",
                  "The models exceed a documented budget.");
}

/* Characters */

static char lower(char c)
{
    if (c >= 'A' && c <= 'Z') {
        return (char)(c - 'A' + 'a');
    }
    return c;
}

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

static bool is_letter(char c)
{
    return (bool)(c >= 'a' && c <= 'z');
}

static bool in_list(const char *list, char c)
{
    size_t i = 0U;
    while (list[i] != '\0' && list[i] != c) {
        i++;
    }
    return (bool)(list[i] != '\0');
}

static bool is_name_char(char c)
{
    return (bool)(is_letter(c) || is_digit(c) || in_list("_-.+", c));
}

/* Words */

static Word next_word(const char *text, size_t *position)
{
    Word word = {NULL, 0U};
    size_t i = *position;
    while (text[i] == ' ') {
        i++;
    }
    word.text = &text[i];
    while (text[i] != ' ' && text[i] != '\0') {
        i++;
        word.count++;
    }
    *position = i;
    return word;
}

static bool word_is(const Word *word, const char *expected)
{
    size_t i = 0U;
    while (i < word->count && expected[i] == word->text[i]) {
        i++;
    }
    return (bool)(i == word->count && expected[i] == '\0');
}

static bool word_in(const Word *word, const char *const *list, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        if (word_is(word, list[i])) {
            return true;
        }
    }
    return false;
}

/* A name of a model, a subcircuit or a terminal. */
static bool take_name(const Word *word, char out[CP_SPICE_NAME_CAP])
{
    if (word->count == 0U || word->count >= (size_t)CP_SPICE_NAME_CAP) {
        return false;
    }
    for (size_t i = 0U; i < word->count; ++i) {
        if (!is_name_char(word->text[i])) {
            return false;
        }
        out[i] = word->text[i];
    }
    out[word->count] = '\0';
    return true;
}

/* Lines */

/* True at a comment that ends the line: ; and //, and $ after a space. */
static bool starts_comment(const Reader *r, size_t first)
{
    const char *text = r->text;
    const size_t i = r->position;
    if (text[i] == ';') {
        return true;
    }
    if (text[i] == '/') {
        return (bool)(i + 1U < r->length && text[i + 1U] == '/');
    }
    return (bool)(text[i] == '$'
                  && (i == first || text[i - 1U] == ' '
                      || text[i - 1U] == '\t'));
}

static bool at_end_of_line(const Reader *r)
{
    return (bool)(r->position >= r->length || r->text[r->position] == '\n'
                  || r->text[r->position] == '\r');
}

static void skip_line(Reader *r)
{
    while (!at_end_of_line(r)) {
        r->position++;
    }
}

static void end_line(Reader *r)
{
    if (r->position < r->length && r->text[r->position] == '\r') {
        r->position++;
        if (r->position < r->length && r->text[r->position] == '\n') {
            r->position++;
        }
    } else if (r->position < r->length) {
        r->position++;
    }
}

static bool put(Reader *r, char c)
{
    char *statement = r->library->statement;
    if (c == ' ' && (r->used == 0U || statement[r->used - 1U] == ' ')) {
        return true;
    }
    if (r->used + 1U >= sizeof r->library->statement) {
        return limit(r);
    }
    statement[r->used] = c;
    r->used++;
    statement[r->used] = '\0';
    return true;
}

/* Add the rest of the line to the statement in lower case. Sequences of white
 * space become one space. */
static bool take_line(Reader *r)
{
    const size_t first = r->position;
    if (!put(r, ' ')) {
        return false;
    }
    while (!at_end_of_line(r)) {
        char c = lower(r->text[r->position]);
        if (c == '\t') {
            c = ' ';
        }
        if (starts_comment(r, first)) {
            skip_line(r);
            return true;
        }
        if (!is_letter(c) && !is_digit(c) && !in_list(allowed, c)) {
            return malformed(r, "A character is not permitted.");
        }
        if (!put(r, c)) {
            return false;
        }
        r->position++;
    }
    return true;
}

/* Statements */

static bool emit_text(Reader *r, const char *text, char end)
{
    CpSpiceLibrary *l = r->library;
    size_t i = 0U;
    while (text[i] != '\0') {
        if (l->length + 2U >= sizeof l->text) {
            return limit(r);
        }
        l->text[l->length] = text[i];
        l->length++;
        i++;
    }
    if (l->length + 2U >= sizeof l->text) {
        return limit(r);
    }
    l->text[l->length] = end;
    l->length++;
    l->text[l->length] = '\0';
    return true;
}

/* Braces, parentheses and quotation marks are closed in the statement. */
static bool is_balanced(const char *text)
{
    size_t round = 0U;
    size_t curly = 0U;
    bool quoted = false;
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        const char c = text[i];
        if ((c == ')' && round == 0U) || (c == '}' && curly == 0U)) {
            return false;
        }
        round += c == '(' ? 1U : 0U;
        round -= c == ')' ? 1U : 0U;
        curly += c == '{' ? 1U : 0U;
        curly -= c == '}' ? 1U : 0U;
        quoted = c == '\'' ? (bool)!quoted : quoted;
    }
    return (bool)(round == 0U && curly == 0U && !quoted);
}

/* The next word of letters, digits and _ in an expression. */
static Word next_identifier(const char *text, size_t *position)
{
    Word word = {NULL, 0U};
    size_t i = *position;
    while (text[i] != '\0' && !is_letter(text[i]) && !is_digit(text[i])
           && text[i] != '_') {
        i++;
    }
    word.text = &text[i];
    while (is_letter(text[i]) || is_digit(text[i]) || text[i] == '_') {
        i++;
        word.count++;
    }
    *position = i;
    return word;
}

/* True for file, input_file and each other name with this end. */
static bool names_file(const Word *word)
{
    const Word end = {&word->text[word->count >= 4U ? word->count - 4U : 0U],
                      word->count >= 4U ? 4U : 0U};
    return word_is(&end, "file");
}

/* A model must not read a file, and each run must give the same result. The
 * functions poly, table and laplace need a code model of ngspice, and
 * Copperline runs ngspice without them. */
static bool check_words(Reader *r)
{
    static const char *const random[] = {"trnoise", "trrandom", "external",
        "gauss", "agauss", "unif", "aunif", "limit", "sgauss", "sunif",
        "poisson", "exponential"};
    static const char *const functions[] = {"poly", "table", "laplace"};
    size_t position = 0U;
    Word word = next_identifier(r->library->statement, &position);
    while (word.count > 0U) {
        if (names_file(&word)) {
            return refuse(r, "external_include",
                          "A model must not read another file.");
        }
        if (word_in(&word, random, sizeof random / sizeof random[0])) {
            return refuse(r, "unsupported_model",
                          "Random and external values are not supported.");
        }
        if (word_in(&word, functions, sizeof functions / sizeof functions[0])) {
            return refuse(r, "unsupported_model",
                "The functions POLY, TABLE and LAPLACE are not supported.");
        }
        word = next_identifier(r->library->statement, &position);
    }
    return true;
}

/* Definitions */

static CpSpiceDefinition *define(Reader *r, const char *name, CpSpiceType type)
{
    CpSpiceLibrary *l = r->library;
    for (size_t i = 0U; i < l->definition_count; ++i) {
        if (cp_text_is(l->definitions[i].name, name)) {
            (void)refuse(r, "repeated_model",
                "The model files have more than one definition with this name.");
            return NULL;
        }
    }
    if (l->definition_count >= (size_t)CP_SPICE_MAX_DEFINITIONS) {
        (void)limit(r);
        return NULL;
    }
    CpSpiceDefinition *d = &l->definitions[l->definition_count];
    (void)cp_copy(d->name, sizeof d->name, name);
    d->type = type;
    d->file = r->file;
    d->first_terminal = l->terminal_count;
    d->terminal_count = 0U;
    l->definition_count++;
    return d;
}

static bool add_terminal(Reader *r, CpSpiceDefinition *d, const char *name)
{
    CpSpiceLibrary *l = r->library;
    if (cp_text_is(name, "0") || cp_text_is(name, "gnd")) {
        return malformed(r, "A terminal has the name of the ground node.");
    }
    for (size_t i = 0U; i < d->terminal_count; ++i) {
        if (cp_text_is(l->terminals[d->first_terminal + i], name)) {
            return malformed(r, "A subcircuit has a terminal two times.");
        }
    }
    if (l->terminal_count >= (size_t)CP_SPICE_MAX_TERMINALS) {
        return limit(r);
    }
    (void)cp_copy(l->terminals[l->terminal_count], sizeof l->terminals[0], name);
    l->terminal_count++;
    d->terminal_count++;
    return true;
}

static bool has_equals(const Word *word)
{
    for (size_t i = 0U; i < word->count; ++i) {
        if (word->text[i] == '=') {
            return true;
        }
    }
    return false;
}

/* True for the first word of the parameters: params:, a=1 or a before =. */
static bool starts_parameters(const char *text, const Word *word, // NOLINT(bugprone-easily-swappable-parameters)
                              size_t position)
{
    return (bool)(word_is(word, "params:") || has_equals(word)
                  || (text[position] == ' ' && text[position + 1U] == '='));
}

static bool open_subcircuit(Reader *r, size_t position)
{
    const char *text = r->library->statement;
    char name[CP_SPICE_NAME_CAP];
    Word word = next_word(text, &position);
    if (r->open != CP_SPICE_NONE) {
        return refuse(r, "unsupported_model",
                      "A subcircuit inside a subcircuit is not supported.");
    }
    if (!take_name(&word, name)) {
        return malformed(r, "The name of a subcircuit is not valid.");
    }
    CpSpiceDefinition *d = define(r, name, CP_SPICE_SUBCIRCUIT);
    if (d == NULL) {
        return false;
    }
    word = next_word(text, &position);
    while (word.count > 0U && !starts_parameters(text, &word, position)) {
        if (!take_name(&word, name)) {
            return malformed(r, "The name of a terminal is not valid.");
        }
        if (!add_terminal(r, d, name)) {
            return false;
        }
        word = next_word(text, &position);
    }
    if (d->terminal_count == 0U) {
        return malformed(r, "A subcircuit has no terminal.");
    }
    r->open = (int)(r->library->definition_count - 1U);
    return emit_text(r, text, '\n');
}

static bool close_subcircuit(Reader *r, size_t position)
{
    const char *text = r->library->statement;
    const Word word = next_word(text, &position);
    if (r->open == CP_SPICE_NONE
        || (word.count > 0U
            && !word_is(&word, r->library->definitions[r->open].name))
        || next_word(text, &position).count > 0U) {
        return malformed(r, ".ends does not agree with .subckt.");
    }
    r->open = CP_SPICE_NONE;
    return emit_text(r, text, '\n');
}

/* The type is before a parenthesis, as in d(is=1n), or a word. */
static bool add_model(Reader *r, size_t position)
{
    static const char *const outer[] = {"d", "npn", "pnp"};
    static const CpSpiceType types[] = {CP_SPICE_DIODE, CP_SPICE_NPN,
                                        CP_SPICE_PNP};
    static const char *const inner[] = {"nmos", "pmos", "njf", "pjf", "vdmos",
        "vdmosn", "vdmosp", "nmf", "pmf", "sw", "csw", "r", "res", "c", "cap",
        "l", "ind"};
    const char *text = r->library->statement;
    char name[CP_SPICE_NAME_CAP];
    const Word word = next_word(text, &position);
    const Word type = next_identifier(text, &position);
    CpSpiceType kind = CP_SPICE_INNER;
    if (!take_name(&word, name)) {
        return malformed(r, "The name of a model is not valid.");
    }
    bool known = word_in(&type, inner, sizeof inner / sizeof inner[0]);
    for (size_t i = 0U; i < sizeof types / sizeof types[0]; ++i) {
        if (word_is(&type, outer[i])) {
            kind = types[i];
            known = true;
        }
    }
    if (!known) {
        return refuse(r, "unsupported_model",
                      "The type of this model is not supported.");
    }
    /* A model in a subcircuit has no meaning outside it. */
    return (bool)((r->open != CP_SPICE_NONE || define(r, name, kind) != NULL)
                  && emit_text(r, text, '\n'));
}

static bool add_command(Reader *r)
{
    static const char *const includes[] = {".include", ".inc", ".incl", ".lib",
                                           ".endl"};
    static const char *const plain[] = {".param", ".func"};
    const char *text = r->library->statement;
    size_t position = 0U;
    const Word word = next_word(text, &position);
    if (word_is(&word, ".subckt")) {
        return open_subcircuit(r, position);
    }
    if (word_is(&word, ".ends")) {
        return close_subcircuit(r, position);
    }
    if (word_is(&word, ".model")) {
        return add_model(r, position);
    }
    if (word_in(&word, plain, sizeof plain / sizeof plain[0])) {
        return next_word(text, &position).count > 0U ? emit_text(r, text, '\n')
            : malformed(r, "A statement has no content.");
    }
    return word_in(&word, includes, sizeof includes / sizeof includes[0])
        ? refuse(r, "external_include", "A model must not read another file.")
        : refuse(r, "unapproved_command",
                 "Only .subckt, .ends, .model, .param and .func are permitted.");
}

/* Elements are only in a subcircuit, so that a model file cannot change the
 * circuit of the design. */
static bool add_element(Reader *r)
{
    static const char kinds[] = "rclkdqmjzefghvibswtx";
    const char *text = r->library->statement;
    char name[CP_SPICE_NAME_CAP];
    size_t position = 0U;
    size_t count = 1U;
    const Word first = next_word(text, &position);
    if (r->open == CP_SPICE_NONE) {
        return malformed(r, "An element is outside a subcircuit.");
    }
    if (!in_list(kinds, text[0])) {
        return refuse(r, "unsupported_model",
                      "This kind of element is not supported.");
    }
    if (!take_name(&first, name)) {
        return malformed(r, "The name of an element is not valid.");
    }
    while (count < 3U && next_word(text, &position).count > 0U) {
        count++;
    }
    return count == 3U ? emit_text(r, text, '\n')
                       : malformed(r, "An element is not complete.");
}

/* End the statement that the last lines made. */
static bool end_statement(Reader *r)
{
    char *text = r->library->statement;
    while (r->used > 0U && text[r->used - 1U] == ' ') {
        r->used--;
        text[r->used] = '\0';
    }
    if (r->used == 0U) {
        return true;
    }
    r->used = 0U;
    if (!is_balanced(text)) {
        return malformed(r, "A bracket or a quotation mark is not closed.");
    }
    if (!check_words(r)) {
        return false;
    }
    if (text[0] == '.') {
        return add_command(r);
    }
    return is_letter(text[0]) ? add_element(r)
        : malformed(r, "A statement must start with a letter or a dot.");
}

/* ngspice runs the text after *# as a command. */
static bool check_comment(Reader *r)
{
    if (r->position + 1U < r->length && r->text[r->position + 1U] == '#') {
        r->start = r->line;
        return refuse(r, "unapproved_command",
                      "A comment that starts with *# is a command of ngspice.");
    }
    skip_line(r);
    return true;
}

static bool read_line(Reader *r)
{
    while (!at_end_of_line(r) && (r->text[r->position] == ' '
                                  || r->text[r->position] == '\t')) {
        r->position++;
    }
    if (at_end_of_line(r)) {
        return true;
    }
    if (r->text[r->position] == '*') {
        return check_comment(r);
    }
    if (r->text[r->position] == '+') {
        r->position++;
        if (r->used == 0U) {
            r->start = r->line;
            return malformed(r, "A continuation line has no statement.");
        }
        return take_line(r);
    }
    if (!end_statement(r)) {
        return false;
    }
    r->start = r->line;
    return take_line(r);
}

void cp_spice_library_reset(CpSpiceLibrary *library)
{
    if (library != NULL) {
        library->definition_count = 0U;
        library->terminal_count = 0U;
        library->length = 0U;
        library->text[0] = '\0';
        library->statement[0] = '\0';
    }
}

bool cp_spice_library_add(CpSpiceLibrary *library, size_t file, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *text, size_t length, CpError *error)
{
    if (library == NULL || text == NULL || error == NULL) {
        return false;
    }
    Reader r = {library, error, text, length, 0U, file, 1U, 1U, 0U,
                CP_SPICE_NONE};
    library->statement[0] = '\0';
    if (length > (size_t)CP_SPICE_MAX_FILE) {
        return limit(&r);
    }
    while (r.position < r.length) {
        if (!read_line(&r)) {
            return false;
        }
        end_line(&r);
        r.line++;
    }
    if (!end_statement(&r)) {
        return false;
    }
    return r.open == CP_SPICE_NONE ? true
        : malformed(&r, "A subcircuit has no .ends.");
}

int cp_spice_library_find(const CpSpiceLibrary *library, size_t file,
                          const char *name)
{
    char folded[CP_SPICE_NAME_CAP];
    if (library == NULL || name == NULL
        || !cp_copy(folded, sizeof folded, name)) {
        return CP_SPICE_NONE;
    }
    for (size_t i = 0U; folded[i] != '\0'; ++i) {
        folded[i] = lower(folded[i]);
    }
    for (size_t i = 0U; i < library->definition_count; ++i) {
        if (library->definitions[i].file == file
            && cp_text_is(library->definitions[i].name, folded)) {
            return (int)i;
        }
    }
    return CP_SPICE_NONE;
}
