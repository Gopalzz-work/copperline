#include "spice_element.h"
#include "spice_names.h"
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
        char c = cp_spice_lower(r->text[r->position]);
        if (c == '\t') {
            c = ' ';
        }
        if (starts_comment(r, first)) {
            skip_line(r);
            return true;
        }
        if (!cp_spice_is_letter(c) && !cp_spice_is_digit(c)
            && !cp_spice_in_list(allowed, c)) {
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

/* True for file, input_file and each other name with this end. */
static bool names_file(const CpSpiceWord *word)
{
    const size_t count = word->count >= 4U ? 4U : 0U;
    const CpSpiceWord end = {&word->text[word->count - count], count};
    return cp_spice_word_is(&end, "file");
}

/* A model must not read a file, and each run must give the same result. The
 * functions poly, table and laplace need a code model of ngspice, and
 * Copperline runs ngspice without them. */
static bool check_words(Reader *r)
{
    static const char *const random[] = {"trnoise", "trrandom", "external",
        "gauss", "agauss", "unif", "aunif", "sgauss", "sunif",
        "poisson", "exponential"};
    static const char *const functions[] = {"poly", "table", "laplace"};
    size_t position = 0U;
    CpSpiceWord word = cp_spice_next_identifier(r->library->statement,
                                                &position);
    while (word.count > 0U) {
        if (names_file(&word)) {
            return refuse(r, "external_include",
                          "A model must not read another file.");
        }
        if (cp_spice_word_in(&word, random, sizeof random / sizeof random[0])) {
            return refuse(r, "unsupported_model",
                          "Random and external values are not supported.");
        }
        if (cp_spice_word_is(&word, "limit")) {
            return refuse(r, "unsupported_model",
                "ngspice reads limit(x,lo,hi) as a random value. Write min(max(x,lo),hi).");
        }
        if (cp_spice_word_in(&word, functions,
                             sizeof functions / sizeof functions[0])) {
            return refuse(r, "unsupported_model",
                "The functions POLY, TABLE and LAPLACE are not supported.");
        }
        word = cp_spice_next_identifier(r->library->statement, &position);
    }
    return true;
}

/* Names */

static bool repeated(Reader *r)
{
    return refuse(r, "repeated_model",
        "The model files have more than one definition with this name.");
}

static CpSpiceNames names_of(const Reader *r)
{
    const CpSpiceNames names = {r->library, r->file, r->start, r->open, NULL,
                                NULL};
    return names;
}

/* Give the defect of the names of a statement. */
static bool names_ok(Reader *r, const CpSpiceNames *names)
{
    if (names->reason == NULL) {
        return true;
    }
    r->start = names->line;
    return refuse(r, names->reason, names->message);
}

static bool cursor_ok(Reader *r, const CpSpiceCursor *cursor)
{
    return cursor->fault == NULL ? true : malformed(r, cursor->fault);
}

/* Definitions */

static CpSpiceDefinition *define(Reader *r, const char *name, CpSpiceType type)
{
    CpSpiceLibrary *l = r->library;
    for (size_t i = 0U; i < l->definition_count; ++i) {
        if (cp_text_is(l->definitions[i].name, name)) {
            (void)repeated(r);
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
    d->power = false;
    d->initial = false;
    d->elements = 0U;
    d->expanded = 0U;
    d->sum = 0U;
    d->file = r->file;
    d->line = r->start;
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

static bool has_equals(const CpSpiceWord *word)
{
    for (size_t i = 0U; i < word->count; ++i) {
        if (word->text[i] == '=') {
            return true;
        }
    }
    return false;
}

/* True for the first word of the parameters: params:, a=1 or a before =. */
static bool starts_parameters(const char *text, const CpSpiceWord *word, // NOLINT(bugprone-easily-swappable-parameters)
                              size_t position)
{
    return (bool)(cp_spice_word_is(word, "params:") || has_equals(word)
                  || (text[position] == ' ' && text[position + 1U] == '='));
}

static bool open_subcircuit(Reader *r, size_t position)
{
    const char *text = r->library->statement;
    char name[CP_SPICE_NAME_CAP];
    CpSpiceWord word = cp_spice_next_word(text, &position);
    if (r->open != CP_SPICE_NONE) {
        return refuse(r, "unsupported_model",
                      "A subcircuit inside a subcircuit is not supported.");
    }
    if (!cp_spice_take_name(&word, name)) {
        return malformed(r, "The name of a subcircuit is not valid.");
    }
    CpSpiceDefinition *d = define(r, name, CP_SPICE_SUBCIRCUIT);
    if (d == NULL) {
        return false;
    }
    size_t from = position;
    word = cp_spice_next_word(text, &position);
    while (word.count > 0U && !starts_parameters(text, &word, position)) {
        if (!cp_spice_take_name(&word, name)) {
            return malformed(r, "The name of a terminal is not valid.");
        }
        if (!add_terminal(r, d, name)) {
            return false;
        }
        from = position;
        word = cp_spice_next_word(text, &position);
    }
    if (d->terminal_count == 0U) {
        return malformed(r, "A subcircuit has no terminal.");
    }
    r->open = (int)(r->library->definition_count - 1U);
    CpSpiceNames names = names_of(r);
    CpSpiceCursor cursor = {text, from, NULL};
    (void)cp_spice_names_parameters(&names, &cursor, CP_SPICE_NAME_HEADER);
    return (bool)(names_ok(r, &names) && emit_text(r, text, '\n'));
}

static bool close_subcircuit(Reader *r, size_t position)
{
    const char *text = r->library->statement;
    const CpSpiceWord word = cp_spice_next_word(text, &position);
    if (r->open == CP_SPICE_NONE
        || (word.count > 0U
            && !cp_spice_word_is(&word, r->library->definitions[r->open].name))
        || cp_spice_next_word(text, &position).count > 0U) {
        return malformed(r, ".ends does not agree with .subckt.");
    }
    r->open = CP_SPICE_NONE;
    return emit_text(r, text, '\n');
}

/* The levels of each type that ngspice 42 has and that write no file. Each
 * other level is refused: BSIM and SOI models write a file with a fixed name
 * in the working directory, and ngspice silently uses another level for some
 * unknown ones. */
static const char *levels_of(const CpSpiceWord *type)
{
    static const struct {
        const char *type;
        const char *levels;
    } rules[] = {{"nmos", "12369"}, {"pmos", "12369"}, {"npn", "149"},
                 {"pnp", "149"}, {"njf", "12"}, {"pjf", "12"}, {"d", "13"}};
    for (size_t i = 0U; i < sizeof rules / sizeof rules[0]; ++i) {
        if (cp_spice_word_is(type, rules[i].type)) {
            return rules[i].levels;
        }
    }
    return "1";
}

/* True for a level that is one permitted digit. at is after the word level. */
static bool level_ok(const char *text, size_t at, const char *levels) // NOLINT(bugprone-easily-swappable-parameters)
{
    const size_t start = at;
    while (cp_spice_in_list(" =", text[at])) {
        at++;
    }
    return (bool)(at > start && cp_spice_in_list(levels, text[at])
                  && (text[at + 1U] == '\0'
                      || cp_spice_in_list(" ,)", text[at + 1U])));
}

/* ngspice finds the text level at any place of the model. So each one must be
 * the parameter, with a permitted level. */
static bool check_level(Reader *r, const CpSpiceWord *type, size_t position)
{
    static const char level[] = "level";
    const size_t length = sizeof level - 1U;
    const char *text = r->library->statement;
    for (size_t i = position; text[i] != '\0'; ++i) {
        size_t k = 0U;
        while (k < length && text[i + k] == level[k]) {
            k++;
        }
        if (k == length
            && (!cp_spice_in_list(" ,(", text[i - 1U])
                || !level_ok(text, i + k, levels_of(type)))) {
            return refuse(r, "unsupported_model",
                "The level of a model is not one of the permitted numbers.");
        }
    }
    return true;
}

/* ngspice does not end if the name of a model has the word vdmos. */
static bool has_power_word(const char *name)
{
    size_t position = 0U;
    CpSpiceWord word = cp_spice_next_identifier(name, &position);
    while (word.count > 0U && !cp_spice_word_is(&word, "vdmos")) {
        word = cp_spice_next_identifier(name, &position);
    }
    return (bool)(word.count > 0U);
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
    const CpSpiceWord word = cp_spice_next_word(text, &position);
    const CpSpiceWord type = cp_spice_next_identifier(text, &position);
    CpSpiceType kind = CP_SPICE_INNER;
    if (!cp_spice_take_name(&word, name) || has_power_word(name)) {
        return malformed(r, "The name of a model is not valid.");
    }
    bool known = cp_spice_word_in(&type, inner, sizeof inner / sizeof inner[0]);
    for (size_t i = 0U; i < sizeof types / sizeof types[0]; ++i) {
        if (cp_spice_word_is(&type, outer[i])) {
            kind = types[i];
            known = true;
        }
    }
    if (!known) {
        return refuse(r, "unsupported_model",
                      "The type of this model is not supported.");
    }
    if (!check_level(r, &type, position)) {
        return false;
    }
    /* A model in a subcircuit has no meaning outside it. */
    CpSpiceNames names = names_of(r);
    static const char *const powers[] = {"vdmos", "vdmosn", "vdmosp"};
    const bool power = cp_spice_word_in(&type, powers,
                                        sizeof powers / sizeof powers[0]);
    if (r->open == CP_SPICE_NONE) {
        CpSpiceDefinition *d = define(r, name, kind);
        if (d == NULL) {
            return false;
        }
        d->power = power;
    } else if (!cp_spice_names_model(&names, &word, power)) {
        return names_ok(r, &names);
    }
    CpSpiceCursor cursor = {text, position, NULL};
    (void)cp_spice_check_parameters(&cursor, &type);
    return (bool)(cursor_ok(r, &cursor) && emit_text(r, text, '\n'));
}

/* .param a=1, or .func name(arguments) {expression}. */
static bool add_names(Reader *r, size_t position, bool function)
{
    const char *text = r->library->statement;
    CpSpiceNames names = names_of(r);
    CpSpiceCursor cursor = {text, position, NULL};
    (void)(function ? cp_spice_names_function(&names, &cursor)
        : cp_spice_names_parameters(&names, &cursor, CP_SPICE_NAME_PARAMETER));
    return (bool)(names_ok(r, &names) && emit_text(r, text, '\n'));
}

static bool add_command(Reader *r)
{
    static const char *const includes[] = {".include", ".inc", ".incl", ".lib",
                                           ".endl"};
    const char *text = r->library->statement;
    size_t position = 0U;
    const CpSpiceWord word = cp_spice_next_word(text, &position);
    if (cp_spice_word_is(&word, ".subckt")) {
        return open_subcircuit(r, position);
    }
    if (cp_spice_word_is(&word, ".ends")) {
        return close_subcircuit(r, position);
    }
    if (cp_spice_word_is(&word, ".model")) {
        return add_model(r, position);
    }
    if (cp_spice_word_is(&word, ".param")) {
        return add_names(r, position, false);
    }
    if (cp_spice_word_is(&word, ".func")) {
        return add_names(r, position, true);
    }
    return cp_spice_word_in(&word, includes,
                            sizeof includes / sizeof includes[0])
        ? refuse(r, "external_include", "A model must not read another file.")
        : refuse(r, "unapproved_command",
                 "Only .subckt, .ends, .model, .param and .func are permitted.");
}

/* The rest of an element that is not a call, and the name of its model. */
static bool take_element(Reader *r, CpSpiceCursor *cursor, CpSpiceNames *names)
{
    const char *text = r->library->statement;
    CpSpiceDefinition *d = &r->library->definitions[r->open];
    CpSpiceWord model = {NULL, 0U};
    bool initial = false;
    if (!cp_spice_check_element(cursor, &initial)) {
        return false;
    }
    d->initial = (bool)(d->initial || initial);
    if (text[0] == 'm' && cp_spice_has_bulk(text, &model)) {
        return cp_spice_names_use(names, &model, CP_SPICE_NAME_BULK);
    }
    return !cp_spice_take_model(text, &model)
        || cp_spice_names_use(names, &model, CP_SPICE_NAME_VALUE);
}

/* Elements are only in a subcircuit, so that a model file cannot change the
 * circuit of the design. */
static bool add_element(Reader *r)
{
    static const char kinds[] = "rclkdqmjzefghvibswtx";
    const char *text = r->library->statement;
    char name[CP_SPICE_NAME_CAP];
    size_t position = 0U;
    const CpSpiceWord first = cp_spice_next_word(text, &position);
    if (r->open == CP_SPICE_NONE) {
        return malformed(r, "An element is outside a subcircuit.");
    }
    if (!cp_spice_in_list(kinds, text[0])) {
        return refuse(r, "unsupported_model",
                      "This kind of element is not supported.");
    }
    if (!cp_spice_take_name(&first, name)) {
        return malformed(r, "The name of an element is not valid.");
    }
    CpSpiceCursor cursor = {text, 0U, NULL};
    CpSpiceNames names = names_of(r);
    r->library->definitions[r->open].elements++;
    (void)(text[0] == 'x' ? cp_spice_names_call(&names, &cursor)
                          : take_element(r, &cursor, &names));
    return (bool)(cursor_ok(r, &cursor) && names_ok(r, &names)
                  && emit_text(r, text, '\n'));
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
    return cp_spice_is_letter(text[0]) ? add_element(r)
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
        library->name_count = 0U;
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
    if (r.open != CP_SPICE_NONE) {
        return malformed(&r, "A subcircuit has no .ends.");
    }
    CpSpiceNames names = names_of(&r);
    (void)cp_spice_names_check(&names);
    return names_ok(&r, &names);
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
        folded[i] = cp_spice_lower(folded[i]);
    }
    for (size_t i = 0U; i < library->definition_count; ++i) {
        if (library->definitions[i].file == file
            && cp_text_is(library->definitions[i].name, folded)) {
            return (int)i;
        }
    }
    return CP_SPICE_NONE;
}
