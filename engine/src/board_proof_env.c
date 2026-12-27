#include "board_proof_env.h"
#include "board_proof_copy.h"
#include "platform/platform.h"
#include "text.h"

/* KiCad has these names for each board, and does not use the environment. */
static bool is_board_name(const char *name)
{
    static const char *const names[] = {
        "TITLE", "COMPANY", "REVISION", "ISSUE_DATE", "CURRENT_DATE",
        "PROJECTNAME", "FILENAME", "LAYER"};
    bool found = false;
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        found = (bool)(found || cp_text_is(name, names[i]));
    }
    return found;
}

/* KiCad finds its own directories, also with the names of earlier versions,
 * without the environment. The name has "KICAD", the number of the version and one
 * of these words. */
static bool is_library_name(const char *name)
{
    static const char first[] = "KICAD";
    static const char *const names[] = {
        "_SYMBOL_DIR", "_FOOTPRINT_DIR", "_TEMPLATE_DIR", "_3DMODEL_DIR"};
    size_t at = 0U;
    while (at < sizeof first - 1U && name[at] == first[at]) {
        at++;
    }
    if (at < sizeof first - 1U || name[at] < '1' || name[at] > '9') {
        return false;
    }
    while (name[at] >= '0' && name[at] <= '9') {
        at++;
    }
    bool found = false;
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        found = (bool)(found || cp_text_is(&name[at], names[i]));
    }
    return found;
}

/* The place of the name in the list, or the length of the list. */
static size_t find_name(const CpProofVariables *v, const char *name, bool closed)
{
    size_t at = 0U;
    while (at < v->count && (v->items[at].closed != closed
                             || !cp_text_is(v->items[at].name, name))) {
        at++;
    }
    return at;
}

static void add_name(CpProofVariables *v, const char *name, bool closed)
{
    if (find_name(v, name, closed) < v->count) {
        return;
    }
    if (v->count == (size_t)CP_PROOF_MAX_VARIABLES) {
        v->too_many = true;
        return;
    }
    CpProofVariable *item = &v->items[v->count];
    if (cp_copy(item->name, sizeof item->name, name)) {
        item->closed = closed;
        item->defined = false;
        v->count++;
    }
}

static bool is_word(char c)
{
    return (bool)((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
                  || (c >= '0' && c <= '9') || c == '_');
}

/* Copy the start of the text up to a bracket or "$", or only its first word.
 * Return the number of its bytes. The copy ends at the capacity. */
static size_t read_name(const char *text, size_t len, bool word,
                        char name[CP_NAME_CAP])
{
    size_t at = 0U;
    while (at < len && at < (size_t)CP_NAME_CAP - 1U && text[at] != '}'
           && text[at] != '{' && text[at] != '$' && (!word || is_word(text[at]))) {
        name[at] = text[at];
        at++;
    }
    name[at] = '\0';
    return at;
}

/* Look at the text after "${". KiCad reads the first word, and takes it from the
 * environment also if the next character is not "}". A colon belongs to the name
 * for KiCad: "${R1:VALUE}" is the field of a part. The text stays as it is after
 * a backslash, also if the project defines the name. */
static void add_variable(CpProofVariables *v, const char *text, size_t len,
                         bool escaped)
{
    char word[CP_NAME_CAP];
    char name[CP_NAME_CAP];
    const size_t end = read_name(text, len, true, word);
    if (end == 0U || (end < len && text[end] == ':')
        || !cp_platform_env_exists(word)) {
        return;
    }
    const size_t last = read_name(text, len, false, name);
    const bool closed = (bool)(last < len && text[last] == '}' && !escaped);
    if (!closed) {
        add_name(v, word, false);
    } else if (!is_board_name(name) && !is_library_name(name)) {
        add_name(v, name, true);
    } else {
        /* KiCad knows this name. */
    }
}

static void add_text(CpProofVariables *v, const char *text, size_t len)
{
    for (size_t i = 0U; i + 2U < len; ++i) {
        if (text[i] == '$' && text[i + 1U] == '{') {
            add_variable(v, &text[i + 2U], len - i - 2U,
                         (bool)(i > 0U && text[i - 1U] == '\\'));
        }
    }
}

/* The place of the next quote, or len. */
static size_t next_quote(const char *text, size_t len, size_t start) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t at = start;
    while (at < len && text[at] != '"') {
        at += text[at] == '\\' ? 2U : 1U;
    }
    return at < len ? at : len;
}

void cp_proof_variables_board(CpProofVariables *variables, const char *text,
                              size_t len)
{
    variables->count = 0U;
    variables->too_many = false;
    for (size_t at = next_quote(text, len, 0U); at < len;
         at = next_quote(text, len, at + 1U)) {
        const size_t start = at + 1U;
        at = next_quote(text, len, start);
        if (cp_proof_is_text(text, start)) {
            add_text(variables, &text[start], at - start);
        }
    }
}

/* A value without a character that starts an expression or changes it. Another
 * value can have the variable itself, for example TEMP = "${TEMP} C", and the text
 * on the board then has it too. */
static bool is_plain(const char *text, size_t len)
{
    bool plain = true;
    for (size_t i = 0U; i < len; ++i) {
        plain = (bool)(plain && text[i] != '$' && text[i] != '@' && text[i] != '\\');
    }
    return plain;
}

/* The project defines this name. The last value counts for KiCad. */
static void mark_name(CpProofVariable *item, const char *text, size_t len)
{
    item->defined = is_plain(text, len);
    item->closed = (bool)(item->closed && item->defined);
}

/* Read the text variables. Add the names in their values, or mark each name that
 * has a value. */
static void read_variables(CpProofVariables *v, CpJsonPull *pull, bool mark)
{
    while (cp_json_pull_member(pull)) {
        const size_t at = find_name(v, pull->text, true);
        if (!cp_json_pull_value(pull)) {
            return;
        }
        if (pull->token.kind != CP_JSON_TOKEN_STRING) {
            (void)cp_json_pull_skip(pull);
            continue;
        }
        /* The text between the quotes. */
        const char *text = pull->scanner.text + pull->token.offset + 1U;
        const size_t len = pull->token.length - 2U;
        if (mark && at < v->count) {
            mark_name(&v->items[at], text, len);
        } else if (!mark) {
            add_text(v, text, len);
        } else {
            /* A variable that is not in the environment. */
        }
    }
}

static bool read_project(CpProofVariables *v, const char *text, size_t len,
                         CpJsonPull *pull, bool mark)
{
    bool more = (bool)(cp_json_pull_init(pull, text, len)
                       && cp_json_pull_object(pull) && cp_json_pull_member(pull));
    while (more) {
        const bool found = cp_text_is(pull->text, "text_variables");
        if (cp_json_pull_value(pull) && found
            && pull->token.kind == CP_JSON_TOKEN_OBJECT_BEGIN) {
            read_variables(v, pull, mark);
        } else {
            (void)cp_json_pull_skip(pull);
        }
        more = cp_json_pull_member(pull);
    }
    return cp_json_pull_finish(pull);
}

bool cp_proof_variables_project(CpProofVariables *variables, const char *text,
                                size_t len, CpJsonPull *pull, CpError *error)
{
    cp_error_clear(error);
    if (!read_project(variables, text, len, pull, false)
        || !read_project(variables, text, len, pull, true)) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "invalid_project",
            "The project file is not a complete JSON document.",
            "Open and save the project in KiCad.");
        return false;
    }
    return true;
}

size_t cp_proof_variables_undefined(const CpProofVariables *variables,
                                    const char **first)
{
    size_t count = variables->too_many ? 1U : 0U;
    *first = "";
    for (size_t i = variables->count; i > 0U; --i) {
        if (!variables->items[i - 1U].defined) {
            *first = variables->items[i - 1U].name;
            count++;
        }
    }
    return count;
}
