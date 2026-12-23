#include "spice_expression.h"

enum { MAX_LEVELS = 64 };

/* The functions of ngspice 42. parameters is true if the evaluator of
 * parameters has the function: there, its name without parentheses is silently
 * nothing. most is 0 for a function without a limit. exact is true if a very
 * small change of the argument can change the result. */
typedef struct {
    const char *name;
    size_t least;
    size_t most;
    bool parameters;
    bool exact;
} Function;

static const Function functions[] = {
    {"abs", 1U, 1U, true, false}, {"acos", 1U, 1U, true, false},
    {"acosh", 1U, 1U, true, false}, {"arctan", 1U, 1U, true, false},
    {"asin", 1U, 1U, true, false}, {"asinh", 1U, 1U, true, false},
    {"atan", 1U, 1U, true, false}, {"atanh", 1U, 1U, true, false},
    {"ceil", 1U, 1U, true, true}, {"cos", 1U, 1U, true, false},
    {"cosh", 1U, 1U, true, false}, {"exp", 1U, 1U, true, false},
    {"floor", 1U, 1U, true, true}, {"int", 1U, 1U, true, true},
    {"ln", 1U, 1U, true, false}, {"log", 1U, 1U, true, false},
    {"log10", 1U, 1U, true, false}, {"max", 2U, 2U, true, false},
    {"min", 2U, 2U, true, false}, {"nint", 1U, 1U, true, true},
    {"pow", 2U, 2U, true, false}, {"pwr", 2U, 2U, true, false},
    {"sgn", 1U, 1U, true, true}, {"sin", 1U, 1U, true, false},
    {"sinh", 1U, 1U, true, false}, {"sqr", 1U, 1U, true, false},
    {"sqrt", 1U, 1U, true, false}, {"tan", 1U, 1U, true, false},
    {"tanh", 1U, 1U, true, false}, {"ternary_fcn", 3U, 3U, true, false},
    {"agauss", 3U, 3U, true, false}, {"aunif", 2U, 2U, true, false},
    {"gauss", 3U, 3U, true, false}, {"limit", 2U, 2U, true, false},
    {"unif", 2U, 2U, true, false}, {"ddt", 1U, 1U, false, false},
    {"eq0", 1U, 1U, false, true}, {"ge0", 1U, 1U, false, true},
    {"gt0", 1U, 1U, false, true}, {"le0", 1U, 1U, false, true},
    {"lt0", 1U, 1U, false, true}, {"ne0", 1U, 1U, false, true},
    {"u", 1U, 1U, false, true}, {"u2", 1U, 1U, false, false},
    {"uramp", 1U, 1U, false, false}, {"pwl", 5U, 0U, false, false},
    {"pwl_derivative", 5U, 0U, false, false}, {"v", 1U, 2U, false, false},
    {"i", 1U, 1U, false, false}};

/* What an expression, or a part of it, has: a value of the simulation, a
 * parameter, and a comparison. */
typedef struct {
    bool signal;
    bool parameter;
    bool compared;
} Content;

/* An open bracket. call is true for the arguments of a function, and function
 * is NULL for one that ngspice does not have. part is the content after the
 * last && || ? : or comma, and all is the content of the bracket. */
typedef struct {
    const Function *function;
    size_t commas;
    size_t conditions;
    /* The position of the text in the bracket. */
    size_t start;
    char close;
    bool call;
    /* A ! is before the operand. ngspice evaluates it before a power. */
    bool inverted;
    /* The operand is the right side of a power. */
    bool powered;
    Content part;
    Content all;
} Level;

/* operand is true if an operand must come now. first is true if no operator is
 * before it in the bracket. negative is true after a number with a sign that
 * follows an operator. */
typedef struct {
    CpSpiceWord text;
    size_t at;
    CpSpiceEvaluator evaluator;
    const CpSpiceWord *arguments;
    const char *fault;
    Level levels[MAX_LEVELS];
    size_t depth;
    bool operand;
    bool first;
    bool sign;
    bool negative;
} Parser;

static const char incomplete[] = "An expression is not complete.";
static const char inexact[] =
    "ngspice rounds a parameter in an expression of the simulation. Compare it in a .param statement.";

static bool fail(Parser *p, const char *message)
{
    if (p->fault == NULL) {
        p->fault = message;
    }
    return false;
}

static const Function *find_function(const CpSpiceWord *name)
{
    for (size_t i = 0U; i < sizeof functions / sizeof functions[0]; ++i) {
        if (cp_spice_word_is(name, functions[i].name)) {
            return &functions[i];
        }
    }
    return NULL;
}

/* Text */

/* The character at an offset from the position, or a null byte. */
static char look(const Parser *p, size_t offset)
{
    if (p->at + offset >= p->text.count) {
        return '\0';
    }
    return p->text.text[p->at + offset];
}

static void skip_spaces(Parser *p)
{
    while (look(p, 0U) == ' ') {
        p->at++;
    }
}

/* The letters, digits and _ at a position of an expression. */
static CpSpiceWord name_at(const CpSpiceWord *text, size_t at)
{
    CpSpiceWord name = {&text->text[at], 0U};
    while (at + name.count < text->count
           && (cp_spice_is_letter(name.text[name.count])
               || cp_spice_is_digit(name.text[name.count])
               || name.text[name.count] == '_')) {
        name.count++;
    }
    return name;
}

static size_t past_spaces(const CpSpiceWord *text, size_t at)
{
    while (at < text->count && text->text[at] == ' ') {
        at++;
    }
    return at;
}

static bool is_call(const CpSpiceWord *text, size_t at)
{
    const size_t next = past_spaces(text, at);
    return (bool)(next < text->count && text->text[next] == '(');
}

/* Brackets */

static bool open_level(Parser *p, char close, bool call,
                       const Function *function)
{
    if (p->depth + 1U >= (size_t)MAX_LEVELS) {
        return fail(p, "An expression has too many brackets.");
    }
    p->depth++;
    const Level level = {.function = function, .start = p->at, .close = close,
                         .call = call};
    p->levels[p->depth] = level;
    p->operand = true;
    p->first = true;
    return true;
}

static bool count_ok(const Level *level)
{
    const Function *f = level->function;
    const size_t count = level->commas + 1U;
    if (f == NULL) {
        return true;
    }
    /* A list of points has one x and pairs. */
    return (bool)(count >= f->least && (f->most == 0U ? count % 2U == 1U
                                                      : count <= f->most));
}

/* True for two equal numbers, or for two equal texts. */
static bool same_value(const CpSpiceWord *left, const CpSpiceWord *right)
{
    static const double exact = 1e-12;
    double a = 0.0;
    double b = 0.0;
    if (cp_spice_read_number(left, &a) && cp_spice_read_number(right, &b)) {
        const double low = a < b ? a : b;
        const double high = a < b ? b : a;
        return (bool)(high - low <= exact * (high > -low ? high : -low));
    }
    return cp_spice_same_word(left, right);
}

/* The next argument of a function, without the spaces around it. at is then
 * after its comma. */
static CpSpiceWord next_argument(const CpSpiceWord *list, size_t *at)
{
    size_t depth = 0U;
    size_t from = *at;
    size_t i = from;
    while (i < list->count && (depth > 0U || list->text[i] != ',')) {
        depth += cp_spice_in_list("({", list->text[i]) ? 1U : 0U;
        depth -= cp_spice_in_list(")}", list->text[i]) && depth > 0U ? 1U : 0U;
        i++;
    }
    *at = i + 1U;
    while (from < i && list->text[from] == ' ') {
        from++;
    }
    while (i > from && list->text[i - 1U] == ' ') {
        i--;
    }
    const CpSpiceWord argument = {&list->text[from], i - from};
    return argument;
}

/* pwl(x, x1, y1, x2, y2, ...) continues in a straight line before its first
 * point and after its last one. A flat segment at each end stops this. */
static bool ends_flat(const CpSpiceWord *list)
{
    CpSpiceWord last = {NULL, 0U};
    bool flat = false;
    size_t values = 0U;
    size_t at = 0U;
    for (size_t i = 0U; at <= list->count; ++i) {
        const CpSpiceWord argument = next_argument(list, &at);
        if (i < 2U || i % 2U != 0U) {
            continue;
        }
        flat = (bool)(values > 0U && same_value(&last, &argument));
        if (values == 1U && !flat) {
            return false;
        }
        last = argument;
        values++;
    }
    return flat;
}

static bool points_ok(Parser *p, const Level *level)
{
    const CpSpiceWord list = {&p->text.text[level->start],
                              p->at - level->start};
    return level->function == NULL || level->function->most != 0U
            || ends_flat(&list)
        ? true : fail(p, "ngspice continues pwl() in a straight line outside its points. Add a point with the same value before the first one and after the last one, as in pwl(x,-1,0,0,0,1,5,2,5).");
}

/* End a part of an expression. In the simulation, ngspice reads the parameter 3
 * as a number that is a little more than 3. So k==3 and k<=3 are false. */
static bool end_part(Parser *p)
{
    static const Content none = {false, false, false};
    Content *part = &p->levels[p->depth].part;
    if (p->evaluator == CP_SPICE_SIGNALS && part->compared && part->parameter
        && !part->signal) {
        return fail(p, inexact);
    }
    *part = none;
    return true;
}

static void add_content(Parser *p, bool signal, bool parameter) // NOLINT(bugprone-easily-swappable-parameters)
{
    Level *level = &p->levels[p->depth];
    level->part.signal = (bool)(level->part.signal || signal);
    level->part.parameter = (bool)(level->part.parameter || parameter);
    level->all.signal = (bool)(level->all.signal || signal);
    level->all.parameter = (bool)(level->all.parameter || parameter);
}

static bool close_level(Parser *p)
{
    const Level *level = &p->levels[p->depth];
    if (p->depth == 0U || look(p, 0U) != level->close
        || level->conditions > 0U) {
        return fail(p, incomplete);
    }
    if (!count_ok(level)) {
        return fail(p, "A function of ngspice has another number of arguments.");
    }
    if (!points_ok(p, level) || !end_part(p)) {
        return false;
    }
    const Content all = level->all;
    if (p->evaluator == CP_SPICE_SIGNALS && level->function != NULL
        && level->function->exact && all.parameter && !all.signal) {
        return fail(p, inexact);
    }
    p->at++;
    p->depth--;
    p->operand = false;
    p->negative = false;
    add_content(p, all.signal, all.parameter);
    return true;
}

/* Operands */

/* The nodes of v(a,b), or the source of i(a). ngspice does not put the argument
 * of a function there: it silently uses a node with this name. */
static bool take_nodes(Parser *p)
{
    CpSpiceWord name = {&p->text.text[p->at], 0U};
    size_t count = 0U;
    while (look(p, 0U) != ')') {
        const char c = look(p, 0U);
        if (c == '\0' || c == '(') {
            return fail(p, incomplete);
        }
        p->at++;
        if (c == ' ' || c == ',') {
            name.text = &p->text.text[p->at];
            name.count = 0U;
            continue;
        }
        name.count++;
        count++;
        const char next = look(p, 0U);
        if ((next == ')' || next == ' ' || next == ',')
            && p->arguments != NULL
            && cp_spice_has_name(p->arguments, &name)) {
            return fail(p, "An argument of a function cannot name a node.");
        }
    }
    p->at++;
    p->operand = false;
    add_content(p, true, false);
    return count > 0U ? true : fail(p, incomplete);
}

/* The name of a parameter, of an argument, or of a value of ngspice. An
 * argument can have each content. */
static bool take_value_name(Parser *p, const CpSpiceWord *name)
{
    static const char *const signals[] = {"time", "temper", "hertz"};
    static const char *const constants[] = {"pi", "e"};
    const bool signal = (bool)(cp_spice_word_in(name, signals,
                                   sizeof signals / sizeof signals[0])
        || (p->arguments != NULL && cp_spice_has_name(p->arguments, name)));
    p->operand = false;
    add_content(p, signal, (bool)(!signal && !cp_spice_word_in(name, constants,
        sizeof constants / sizeof constants[0])));
    return true;
}

static bool take_name(Parser *p)
{
    const CpSpiceWord name = name_at(&p->text, p->at);
    const Function *function = find_function(&name);
    p->at += name.count;
    if (!is_call(&p->text, p->at)) {
        return function != NULL && function->parameters
            ? fail(p, "The name of a function has no arguments.")
            : take_value_name(p, &name);
    }
    p->at = past_spaces(&p->text, p->at) + 1U;
    if (cp_spice_word_is(&name, "v") || cp_spice_word_is(&name, "i")) {
        return take_nodes(p);
    }
    return open_level(p, ')', true, function);
}

static bool take_number(Parser *p)
{
    const CpSpiceWord rest = {&p->text.text[p->at], p->text.count - p->at};
    const size_t length = cp_spice_number_length(rest.text, rest.count);
    if (length == 0U) {
        return fail(p, "A number has a text that ngspice does not read.");
    }
    if (p->evaluator == CP_SPICE_PARAMETERS && length >= 3U) {
        const CpSpiceWord end = {&rest.text[length - 3U], 3U};
        if (cp_spice_word_is(&end, "mil")) {
            return fail(p, "ngspice reads the unit mil in an expression as milli.");
        }
    }
    p->at += length;
    p->operand = false;
    return true;
}

/* The evaluator of parameters keeps a minus after an operator for the next
 * number, and not for the next operand. */
static bool take_sign(Parser *p)
{
    const char c = look(p, 0U);
    if (p->sign) {
        return fail(p, "Two signs are together in an expression.");
    }
    p->sign = true;
    p->at++;
    if (c == '!') {
        p->levels[p->depth].inverted = true;
    }
    if (c == '!' || p->first || p->evaluator == CP_SPICE_SIGNALS) {
        return true;
    }
    skip_spaces(p);
    if (c == '+' || (!cp_spice_is_digit(look(p, 0U)) && look(p, 0U) != '.')) {
        return fail(p, "Put a value with a sign after an operator in parentheses, as in 2*(-a).");
    }
    p->negative = true;
    return true;
}

static bool take_operand(Parser *p)
{
    const char c = look(p, 0U);
    if (c == '+' || c == '-' || c == '!') {
        return take_sign(p);
    }
    p->sign = false;
    if (c == '(') {
        p->at++;
        return open_level(p, ')', false, NULL);
    }
    if (p->evaluator == CP_SPICE_SIGNALS && (c == '{' || c == '\'')) {
        p->at++;
        return open_level(p, c == '{' ? '}' : '\'', false, NULL);
    }
    /* A function of the model can have no argument. */
    if (c == ')' && p->first && p->levels[p->depth].call
        && p->levels[p->depth].function == NULL
        && p->levels[p->depth].commas == 0U) {
        return close_level(p);
    }
    if (cp_spice_is_digit(c) || c == '.') {
        return take_number(p);
    }
    return cp_spice_is_letter(c) || c == '_' ? take_name(p)
                                             : fail(p, incomplete);
}

/* Operators */

/* The length of the operator at the position, or 0. */
static size_t operator_length(const Parser *p)
{
    static const char *const pairs[] = {"**", "==", "!=", "<>", "<=", ">=",
                                        "&&", "||"};
    const char pair[] = {look(p, 0U), look(p, 1U), '\0'};
    const CpSpiceWord word = {pair, 2U};
    if (cp_spice_word_in(&word, pairs, sizeof pairs / sizeof pairs[0])) {
        return 2U;
    }
    return pair[0] != '\0' && cp_spice_in_list("+-*/^<>?:", pair[0]) ? 1U : 0U;
}

static bool take_comma(Parser *p)
{
    Level *level = &p->levels[p->depth];
    if (!level->call || level->conditions > 0U) {
        return fail(p, "A comma is outside the arguments of a function.");
    }
    level->commas++;
    level->inverted = false;
    level->powered = false;
    p->first = true;
    p->at++;
    return end_part(p);
}

/* The evaluator of the simulation gives == and < one precedence, and the
 * evaluator of parameters does not. A person can read 0==0>1 in two ways. A
 * function can also be a part of an expression of the simulation. */
static bool take_comparison(Parser *p, char first, bool pair)
{
    const Level *level = &p->levels[p->depth];
    const bool equality = (bool)(pair && (first == '=' || first == '!'
                                          || look(p, 1U) == '>'));
    /* ngspice puts a==b in the body of f without parentheses. */
    if (equality && level->call && level->function == NULL) {
        return fail(p, "Put a comparison in an argument of a function in parentheses, as in f((a==b)).");
    }
    if (level->part.compared) {
        return fail(p, "Put a comparison of a comparison in parentheses, as in (a==b)>c.");
    }
    if (equality && p->arguments != NULL
        && p->evaluator == CP_SPICE_PARAMETERS) {
        return fail(p, "A function cannot have the operators == and !=, because ngspice rounds a parameter in the simulation.");
    }
    p->levels[p->depth].part.compared = true;
    return true;
}

/* The operators ? and : */
static bool take_condition(Parser *p, char c)
{
    Level *level = &p->levels[p->depth];
    if (c == ':') {
        if (level->conditions == 0U) {
            return fail(p, incomplete);
        }
        level->conditions--;
        return end_part(p);
    }
    if (level->conditions > 0U && p->evaluator == CP_SPICE_PARAMETERS) {
        return fail(p, "Put a condition between ? and : in parentheses, as in a ? (b ? 1 : 2) : 3.");
    }
    level->conditions++;
    return end_part(p);
}

/* ngspice evaluates 2**3**2 from the left: it is 64. */
static bool take_power(Parser *p, bool power)
{
    Level *level = &p->levels[p->depth];
    if (power && (p->negative || level->inverted)) {
        return fail(p, "Put a value with a sign after an operator in parentheses, as in 2*(-a).");
    }
    if (power && level->powered) {
        return fail(p, "Put a power of a power in parentheses, as in (a**b)**c.");
    }
    level->powered = power;
    level->inverted = false;
    p->negative = false;
    return true;
}

static bool take_operator(Parser *p)
{
    const char c = look(p, 0U);
    if (c == ')' || c == '}' || c == '\'') {
        return close_level(p);
    }
    p->operand = true;
    p->first = false;
    if (c == ',') {
        return take_comma(p);
    }
    const size_t length = operator_length(p);
    const bool pair = (bool)(length == 2U);
    bool taken = (bool)(length > 0U);
    if (!taken) {
        return fail(p, "An operator is absent, or ngspice does not have it.");
    }
    if (!take_power(p, (bool)(c == '^' || (c == '*' && pair)))) {
        return false;
    }
    if (c == '?' || c == ':') {
        taken = take_condition(p, c);
    } else if (cp_spice_in_list("<>=!", c)) {
        taken = take_comparison(p, c, pair);
    } else if (c == '&' || c == '|') {
        taken = end_part(p);
    }
    p->at += length;
    return taken;
}

const char *cp_spice_check_expression(const CpSpiceWord *expression,
                                      CpSpiceEvaluator evaluator,
                                      const CpSpiceWord *arguments)
{
    Parser p = {.text = *expression, .evaluator = evaluator,
                .arguments = arguments, .operand = true, .first = true};
    skip_spaces(&p);
    while (p.fault == NULL && p.at < p.text.count) {
        (void)(p.operand ? take_operand(&p) : take_operator(&p));
        skip_spaces(&p);
    }
    (void)end_part(&p);
    if (p.fault == NULL
        && (p.operand || p.depth > 0U || p.levels[0].conditions > 0U)) {
        return incomplete;
    }
    return p.fault;
}

/* Names */

bool cp_spice_has_signal(const char *text)
{
    static const char *const signals[] = {"time", "temper", "hertz"};
    size_t position = 0U;
    CpSpiceWord word = cp_spice_next_identifier(text, &position);
    while (word.count > 0U) {
        if (cp_spice_word_in(&word, signals, sizeof signals / sizeof signals[0])
            || (text[position] == '(' && word.count == 1U
                && cp_spice_in_list("vi", word.text[0]))) {
            return true;
        }
        word = cp_spice_next_identifier(text, &position);
    }
    return false;
}

/* The position after the parentheses that open at or after a position. */
static size_t skip_nodes(const CpSpiceWord *text, size_t at)
{
    while (at < text->count && text->text[at] != ')') {
        at++;
    }
    return at;
}

bool cp_spice_next_parameter(const CpSpiceWord *expression, size_t *position,
                             CpSpiceWord *name)
{
    size_t at = *position;
    while (at < expression->count) {
        *name = name_at(expression, at);
        if (name->count == 0U) {
            at++;
            continue;
        }
        at += name->count;
        if (!is_call(expression, at) && cp_spice_is_identifier(name)) {
            *position = at;
            return true;
        }
        if (is_call(expression, at) && (cp_spice_word_is(name, "v")
                                        || cp_spice_word_is(name, "i"))) {
            at = skip_nodes(expression, at);
        }
    }
    *position = at;
    return false;
}

bool cp_spice_has_name(const CpSpiceWord *names, const CpSpiceWord *name)
{
    size_t at = 0U;
    while (at < names->count) {
        const CpSpiceWord next = name_at(names, at);
        if (next.count > 0U && cp_spice_same_word(&next, name)) {
            return true;
        }
        at += next.count > 0U ? next.count : 1U;
    }
    return false;
}

/* Words that ngspice finds in an element, or that have a fixed value. A
 * parameter with this name changes the element, or it has no effect. */
static const char *const words[] = {"time", "temper", "hertz", "e", "dc", "ac",
    "distof1", "distof2", "pulse", "pwl", "sffm", "am", "on", "off", "thermal"};

bool cp_spice_reserved_parameter(const CpSpiceWord *name)
{
    const Function *function = find_function(name);
    return (bool)((function != NULL && function->parameters)
                  || cp_spice_word_in(name, words,
                                      sizeof words / sizeof words[0]));
}

bool cp_spice_reserved_function(const CpSpiceWord *name)
{
    return (bool)(find_function(name) != NULL
                  || cp_spice_word_in(name, words,
                                      sizeof words / sizeof words[0]));
}

/* Values */

bool cp_spice_value(CpSpiceCursor *cursor, CpSpiceEvaluator evaluator)
{
    cp_spice_skip_spaces(cursor);
    const char first = cursor->text[cursor->at];
    if (first == '{' || first == '\'') {
        CpSpiceWord inside = {NULL, 0U};
        if (!cp_spice_enclosed(cursor, &inside)) {
            return false;
        }
        const char *defect = cp_spice_check_expression(&inside, evaluator,
                                                       NULL);
        if (defect != NULL) {
            return cp_spice_fault(cursor, defect);
        }
    } else {
        const CpSpiceWord word = cp_spice_item(cursor);
        if (!cp_spice_is_number(&word) && !cp_spice_is_identifier(&word)) {
            return cp_spice_fault(cursor,
                "A value is not one number, one name or an expression in braces.");
        }
        cursor->at += word.count;
    }
    const char next = cursor->text[cursor->at];
    return next == '\0' || cp_spice_in_list(" ,)", next) ? true
        : cp_spice_fault(cursor, "A value has a text directly after it.");
}

bool cp_spice_free_value(CpSpiceCursor *cursor, CpSpiceWord *value)
{
    cp_spice_skip_spaces(cursor);
    const size_t start = cursor->at;
    const char first = cursor->text[start];
    size_t depth = 0U;
    value->text = &cursor->text[start];
    if (first == '{' || first == '\'') {
        const bool taken = cp_spice_value(cursor, CP_SPICE_PARAMETERS);
        value->count = cursor->at - start;
        return taken;
    }
    while (cursor->text[cursor->at] != '\0'
           && (depth > 0U || !cp_spice_in_list(" ,", cursor->text[cursor->at]))) {
        const char c = cursor->text[cursor->at];
        depth += c == '(' ? 1U : 0U;
        depth -= c == ')' && depth > 0U ? 1U : 0U;
        cursor->at++;
    }
    value->count = cursor->at - start;
    const char *defect = cp_spice_check_expression(value, CP_SPICE_PARAMETERS,
                                                   NULL);
    return defect == NULL ? true : cp_spice_fault(cursor, defect);
}
