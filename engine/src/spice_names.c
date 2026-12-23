#include "spice_names.h"
#include "text.h"

/* Defects */

static bool refuse(CpSpiceNames *n, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (n->reason == NULL) {
        n->reason = reason;
        n->message = message;
    }
    return false;
}

static bool malformed(CpSpiceNames *n, const char *message)
{
    return refuse(n, "malformed_model", message);
}

/* The defect of a cursor is a defect of the statement. */
static bool take_fault(CpSpiceNames *n, const CpSpiceCursor *c)
{
    return c->fault == NULL ? true : malformed(n, c->fault);
}

/* Names */

static bool is_name_char(char c)
{
    return (bool)(cp_spice_is_letter(c) || cp_spice_is_digit(c)
                  || (c != '\0' && cp_spice_in_list("_-.+", c)));
}

bool cp_spice_take_name(const CpSpiceWord *word, char out[CP_SPICE_NAME_CAP])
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

/* The new name, or NULL if the list is full or the name is not valid. */
static CpSpiceName *keep(CpSpiceNames *n, const CpSpiceWord *word,
                         CpSpiceNameKind kind)
{
    CpSpiceLibrary *l = n->library;
    if (l->name_count >= (size_t)CP_SPICE_MAX_NAMES) {
        (void)refuse(n, "limit_exceeded",
                     "The models exceed a documented budget.");
        return NULL;
    }
    CpSpiceName *name = &l->names[l->name_count];
    if (!cp_spice_take_name(word, name->name)) {
        (void)malformed(n,
            "The name of a parameter, a function or a model is not valid.");
        return NULL;
    }
    name->kind = kind;
    name->scope = n->scope;
    name->file = n->file;
    name->line = n->line;
    name->count = 0U;
    name->target = CP_SPICE_NONE;
    name->same = false;
    name->power = false;
    l->name_count++;
    return name;
}

/* A parameter and a function have one set of names, and a model another. */
static size_t group_of(CpSpiceNameKind kind)
{
    if (kind == CP_SPICE_NAME_MODEL) {
        return 1U;
    }
    return kind == CP_SPICE_NAME_PARAMETER || kind == CP_SPICE_NAME_HEADER
        || kind == CP_SPICE_NAME_FUNCTION ? 0U : 2U;
}

/* Keep a definition in the current scope. For a second definition of a
 * parameter or a function, ngspice silently uses the last one, also for the
 * lines before it. A name of a subcircuit can hide a global name. */
static bool define(CpSpiceNames *n, const CpSpiceWord *word,
                   CpSpiceNameKind kind)
{
    const CpSpiceLibrary *l = n->library;
    const size_t count = l->name_count;
    const CpSpiceName *name = keep(n, word, kind);
    if (name == NULL) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        if (l->names[i].scope == n->scope
            && group_of(l->names[i].kind) == group_of(kind)
            && cp_text_is(l->names[i].name, name->name)) {
            return refuse(n, "repeated_model",
                "The model files have more than one definition with this name.");
        }
    }
    return true;
}

/* Keep the names in an expression that are not arguments of its function. */
static bool keep_uses(CpSpiceNames *n, const CpSpiceWord *expression, // NOLINT(bugprone-easily-swappable-parameters)
                      const CpSpiceWord *arguments, CpSpiceNameKind kind)
{
    size_t position = 0U;
    CpSpiceWord name = {NULL, 0U};
    while (cp_spice_next_parameter(expression, &position, &name)) {
        /* A longer name is not a name of a parameter. */
        if (name.count < (size_t)CP_SPICE_NAME_CAP
            && !cp_spice_has_name(arguments, &name)
            && keep(n, &name, kind) == NULL) {
            return false;
        }
    }
    return true;
}

bool cp_spice_names_model(CpSpiceNames *names, const CpSpiceWord *word,
                          bool power)
{
    CpSpiceLibrary *l = names->library;
    if (!define(names, word, CP_SPICE_NAME_MODEL)) {
        return false;
    }
    l->names[l->name_count - 1U].power = power;
    return true;
}

bool cp_spice_names_use(CpSpiceNames *names, const CpSpiceWord *model,
                        CpSpiceNameKind kind)
{
    return (bool)(keep(names, model, kind) != NULL);
}

/* Parameters and functions */

static bool parameter_name_ok(CpSpiceNames *n, const CpSpiceWord *name)
{
    if (!cp_spice_is_identifier(name)) {
        return malformed(n,
            "The name of a parameter has only letters, digits and _, and starts with a letter or _.");
    }
    return !cp_spice_reserved_parameter(name) ? true
        : malformed(n, "A parameter has a name that ngspice uses itself.");
}

/* ngspice uses its own value of pi in some expressions. */
static bool is_pi(const CpSpiceWord *value)
{
    static const char digits[] = "3.14";
    size_t start = 0U;
    size_t i = 0U;
    while (start < value->count
           && cp_spice_in_list("{' ", value->text[start])) {
        start++;
    }
    while (digits[i] != '\0' && start + i < value->count
           && value->text[start + i] == digits[i]) {
        i++;
    }
    return (bool)(digits[i] == '\0');
}

/* The names of the arguments of a function: identifiers, each one time. The
 * cursor is at the parenthesis. */
static bool take_arguments(CpSpiceNames *n, CpSpiceCursor *c,
                           CpSpiceWord *arguments)
{
    if (!cp_spice_enclosed(c, arguments)) {
        return take_fault(n, c);
    }
    const size_t end = (size_t)(&arguments->text[arguments->count] - c->text);
    CpSpiceCursor part = {c->text, end - arguments->count, NULL};
    while (!cp_spice_at(&part, ')')) {
        const CpSpiceWord name = cp_spice_item(&part);
        const CpSpiceWord before = {arguments->text,
            (size_t)(name.text - arguments->text)};
        if (!cp_spice_is_identifier(&name)
            || cp_spice_has_name(&before, &name)) {
            return malformed(n, "The arguments of a function are not different names.");
        }
        part.at += name.count;
        if (cp_spice_take(&part, ',') && cp_spice_at(&part, ')')) {
            return malformed(n, "The arguments of a function are not different names.");
        }
    }
    return true;
}

/* The body of a function: an expression in braces or quotation marks, or one
 * without them up to the end. ngspice adds a text after the braces to the
 * body. */
static bool take_body(CpSpiceNames *n, CpSpiceCursor *c,
                      const CpSpiceWord *arguments)
{
    CpSpiceWord body = {NULL, 0U};
    if (cp_spice_at(c, '{') || cp_spice_at(c, '\'')) {
        if (!cp_spice_enclosed(c, &body)) {
            return take_fault(n, c);
        }
        if (!cp_spice_at(c, '\0')) {
            return malformed(n, "A function has a text after its expression.");
        }
    } else {
        body.text = &c->text[c->at];
        while (body.text[body.count] != '\0') {
            body.count++;
        }
        c->at += body.count;
    }
    const char *defect = cp_spice_check_expression(&body,
        cp_spice_has_signal(body.text) ? CP_SPICE_SIGNALS
                                       : CP_SPICE_PARAMETERS, arguments);
    if (defect != NULL) {
        return malformed(n, defect);
    }
    return n->scope != CP_SPICE_NONE ? true
        : keep_uses(n, &body, arguments, CP_SPICE_NAME_FUNCTION_USE);
}

/* The name, the arguments and the body of a function. The cursor is at the
 * name. */
static bool take_function(CpSpiceNames *n, CpSpiceCursor *c)
{
    CpSpiceWord arguments = {NULL, 0U};
    const CpSpiceWord name = cp_spice_item(c);
    c->at += name.count;
    if (!cp_spice_at(c, '(')) {
        return malformed(n, "A function has no list of arguments.");
    }
    if (!cp_spice_is_identifier(&name)) {
        return malformed(n,
            "The name of a function has only letters, digits and _, and starts with a letter or _.");
    }
    if (cp_spice_reserved_function(&name)) {
        return malformed(n, "A function has a name that ngspice uses itself.");
    }
    if (!define(n, &name, CP_SPICE_NAME_FUNCTION)
        || !take_arguments(n, c, &arguments)) {
        return false;
    }
    (void)cp_spice_take(c, '=');
    return take_body(n, c, &arguments);
}

bool cp_spice_names_function(CpSpiceNames *names, CpSpiceCursor *cursor)
{
    cp_spice_skip_spaces(cursor);
    return take_function(names, cursor);
}

static bool take_parameter(CpSpiceNames *n, CpSpiceCursor *c,
                           CpSpiceNameKind kind)
{
    static const CpSpiceWord none = {"", 0U};
    CpSpiceWord value = {NULL, 0U};
    const CpSpiceWord name = cp_spice_item(c);
    if (!cp_spice_at_key(c)) {
        return malformed(n, "A statement has a text that is not a parameter with a value.");
    }
    c->at += name.count;
    if (!cp_spice_take(c, '=') || !parameter_name_ok(n, &name)
        || !define(n, &name, kind)) {
        return false;
    }
    if (!cp_spice_free_value(c, &value)) {
        return take_fault(n, c);
    }
    if (cp_spice_word_is(&name, "pi") && !is_pi(&value)) {
        return malformed(n, "The parameter pi has another value than in ngspice.");
    }
    return kind != CP_SPICE_NAME_HEADER ? true
        : keep_uses(n, &value, &none, CP_SPICE_NAME_HEADER_USE);
}

/* Go past params: if it is the next word. */
static void skip_mark(CpSpiceCursor *c)
{
    static const char mark[] = "params:";
    size_t i = 0U;
    cp_spice_skip_spaces(c);
    while (mark[i] != '\0' && c->text[c->at + i] == mark[i]) {
        i++;
    }
    c->at += mark[i] == '\0' ? i : 0U;
}

bool cp_spice_names_parameters(CpSpiceNames *names, CpSpiceCursor *cursor,
                               CpSpiceNameKind kind)
{
    if (kind == CP_SPICE_NAME_HEADER) {
        skip_mark(cursor);
    } else if (cp_spice_at(cursor, '\0')) {
        return malformed(names, "A statement has no parameter with a value.");
    }
    while (!cp_spice_at(cursor, '\0')) {
        CpSpiceCursor next = *cursor;
        next.at += cp_spice_item(cursor).count;
        /* .param f(x)={x} defines a function. */
        const bool function = (bool)(kind == CP_SPICE_NAME_PARAMETER
                                     && next.at > cursor->at
                                     && cp_spice_at(&next, '('));
        if (!(function ? take_function(names, cursor)
                       : take_parameter(names, cursor, kind))) {
            return false;
        }
        (void)cp_spice_take(cursor, ',');
    }
    return true;
}

/* Calls */

static bool take_argument(CpSpiceNames *n, CpSpiceCursor *c)
{
    CpSpiceWord value = {NULL, 0U};
    if (!cp_spice_at_key(c)) {
        return malformed(n, "A call of a subcircuit has a text that is not a parameter with a value.");
    }
    const CpSpiceWord key = cp_spice_item(c);
    if (!parameter_name_ok(n, &key)) {
        return false;
    }
    CpSpiceName *argument = keep(n, &key, CP_SPICE_NAME_ARGUMENT);
    c->at += key.count;
    if (argument == NULL || !cp_spice_take(c, '=')) {
        return false;
    }
    if (!cp_spice_free_value(c, &value)) {
        return take_fault(n, c);
    }
    CpSpiceWord inside = value;
    CpSpiceCursor part = {c->text, (size_t)(value.text - c->text), NULL};
    if (value.text[0] == '{' || value.text[0] == '\'') {
        (void)cp_spice_enclosed(&part, &inside);
    }
    argument->same = cp_spice_same_word(&inside, &key);
    return keep_uses(n, &value, &key, CP_SPICE_NAME_ARGUMENT_USE);
}

bool cp_spice_names_call(CpSpiceNames *names, CpSpiceCursor *cursor)
{
    CpSpiceWord last = {NULL, 0U};
    size_t count = 0U;
    cp_spice_skip_spaces(cursor);
    CpSpiceWord word = cp_spice_item(cursor);
    /* The mark params: is not a name. */
    while (word.count > 0U && !cp_spice_at_key(cursor)
           && word.text[word.count - 1U] != ':') {
        char name[CP_SPICE_NAME_CAP];
        if (!cp_spice_take_name(&word, name)) {
            return malformed(names, "A call of a subcircuit has a name that is not valid.");
        }
        last = word;
        count++;
        cursor->at += word.count;
        cp_spice_skip_spaces(cursor);
        word = cp_spice_item(cursor);
    }
    /* The name of the element, the nodes and the subcircuit. */
    if (count < 3U) {
        return malformed(names, "An element is not complete.");
    }
    CpSpiceName *call = keep(names, &last, CP_SPICE_NAME_CALL);
    if (call == NULL) {
        return false;
    }
    call->count = count - 2U;
    skip_mark(cursor);
    while (!cp_spice_at(cursor, '\0')) {
        if (!take_argument(names, cursor)) {
            return false;
        }
        (void)cp_spice_take(cursor, ',');
    }
    return true;
}
