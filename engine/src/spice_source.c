#include "spice_element.h"

/* The sources: v and i, b, and the controlled ones e, f, g and h. */

static const char no_value[] = "An element has no value, or more than one.";

/* Independent sources */

/* A function of time with its number of values. */
typedef struct {
    const char *name;
    size_t least;
    size_t most;
    bool pairs;
} Shape;

/* Return NULL if the next item is not a function of time. */
static const Shape *take_shape(CpSpiceCursor *c)
{
    static const Shape shapes[] = {{"pulse", 2U, 8U, false},
        {"sin", 2U, 6U, false}, {"sine", 2U, 6U, false}, {"exp", 2U, 6U, false},
        {"sffm", 2U, 7U, false}, {"am", 2U, 6U, false},
        {"pwl", 4U, CP_SPICE_POINT_VALUES, true}};
    for (size_t i = 0U; i < sizeof shapes / sizeof shapes[0]; ++i) {
        if (cp_spice_take_word(c, &shapes[i].name, 1U)) {
            return &shapes[i];
        }
    }
    return NULL;
}

/* The values of a function of time, with or without parentheses. The points of
 * pwl can also have them. */
static bool take_values(CpSpiceCursor *c, const Shape *shape)
{
    size_t depth = cp_spice_take(c, '(') ? 1U : 0U;
    const bool enclosed = (bool)(depth > 0U);
    size_t count = 0U;
    while (c->fault == NULL && (!enclosed || depth > 0U)) {
        if (shape->pairs && depth == 1U && cp_spice_take(c, '(')) {
            depth++;
        } else if (depth > 0U && cp_spice_take(c, ')')) {
            depth--;
        } else if (cp_spice_take(c, ',')) {
            continue;
        } else if (cp_spice_at_number(c)
                   || (enclosed && c->text[c->at] != '\0')) {
            (void)cp_spice_value(c, CP_SPICE_PARAMETERS);
            count++;
        } else {
            break;
        }
    }
    if (c->fault == NULL
        && (count < shape->least || count > shape->most || depth > 0U
            || (shape->pairs && count % 2U != 0U))) {
        return cp_spice_fault(c,
            "A function of time in a source has another number of values.");
    }
    return (bool)(c->fault == NULL);
}

/* The parts of a source that are present. */
typedef struct {
    size_t direct;
    size_t shapes;
    size_t small;
    /* The function of time is pwl. */
    bool points;
} Source;

/* The amplitude and the phase after ac. ngspice uses 1 for no amplitude. The
 * stimuli of a bench state the signal of an AC analysis, and another source with
 * an amplitude adds to the measured value. */
static bool take_small(CpSpiceCursor *c)
{
    double amplitude = 1.0;
    (void)cp_spice_take(c, '=');
    for (size_t i = 0U; i < 2U && cp_spice_at_number(c); ++i) {
        const size_t start = c->at;
        double value = 1.0;
        if (!cp_spice_value(c, CP_SPICE_PARAMETERS)) {
            return false;
        }
        const CpSpiceWord text = {&c->text[start], c->at - start};
        const bool number = cp_spice_read_number(&text, &value);
        amplitude = i == 0U && number ? value : amplitude;
    }
    return amplitude < 0.0 || amplitude > 0.0
        ? cp_spice_fault(c, "A source of a model has an amplitude for an AC analysis. Only the test bench can have one.")
        : true;
}

static bool take_option(CpSpiceCursor *c, char kind, const Source *source)
{
    static const char *const points[] = {"r", "td"};
    CpSpiceWord key = {NULL, 0U};
    if (!cp_spice_at_key(c)) {
        return cp_spice_fault(c, "A source has a text that is not one of its values.");
    }
    if (!cp_spice_take_key(c, &key)) {
        return false;
    }
    if (cp_spice_word_in(&key, points, sizeof points / sizeof points[0])) {
        return kind == 'v' && source->points
            ? cp_spice_value(c, CP_SPICE_PARAMETERS)
            : cp_spice_fault(c, "ngspice uses r= and td= only for the function pwl of a voltage source.");
    }
    if (kind != 'i' || !cp_spice_word_is(&key, "m")) {
        return cp_spice_fault(c, "A source does not have this parameter.");
    }
    return cp_spice_value(c, CP_SPICE_PARAMETERS);
}

static bool take_part(CpSpiceCursor *c, char kind, Source *source)
{
    static const char *const direct[] = {"dc"};
    static const char *const small[] = {"ac"};
    static const char *const unused[] = {"distof1", "distof2"};
    if (cp_spice_take_word(c, direct, 1U)) {
        (void)cp_spice_take(c, '=');
        source->direct++;
        return cp_spice_value(c, CP_SPICE_PARAMETERS);
    }
    if (cp_spice_take_word(c, small, sizeof small / sizeof small[0])) {
        source->small++;
        return take_small(c);
    }
    if (cp_spice_take_word(c, unused, sizeof unused / sizeof unused[0])) {
        return cp_spice_fault(c, "Copperline has no analysis that uses distof1 or distof2.");
    }
    const Shape *shape = take_shape(c);
    if (shape != NULL) {
        source->shapes++;
        source->points = shape->pairs;
        return take_values(c, shape);
    }
    /* A value without dc comes before each other part. */
    if (source->direct + source->shapes + source->small == 0U
        && !cp_spice_at_key(c)) {
        source->direct++;
        return cp_spice_value(c, CP_SPICE_PARAMETERS);
    }
    return take_option(c, kind, source);
}

bool cp_spice_check_source(CpSpiceCursor *cursor, char kind)
{
    Source source = {0U, 0U, 0U, false};
    while (cursor->fault == NULL && !cp_spice_at(cursor, '\0')) {
        (void)take_part(cursor, kind, &source);
    }
    if (source.direct > 1U || source.shapes > 1U
        || (kind == 'i' && source.direct + source.shapes + source.small == 0U)) {
        return cp_spice_fault(cursor, no_value);
    }
    return (bool)(cursor->fault == NULL);
}

/* Expressions of the simulation */

/* The position of the next key outside brackets, or of the end. */
static size_t find_key(const char *text, size_t from)
{
    size_t depth = 0U;
    size_t start = from;
    size_t i = from;
    for (; text[i] != '\0'; ++i) {
        const char c = text[i];
        if (depth == 0U && cp_spice_is_assignment(text, i)) {
            return start;
        }
        depth += c == '(' || c == '{' ? 1U : 0U;
        depth -= (c == ')' || c == '}') && depth > 0U ? 1U : 0U;
        /* A key is a word after a space, also with a space before its =. */
        if (c == ' ' && text[i + 1U] != '=') {
            start = i + 1U;
        }
    }
    return i;
}

/* ngspice evaluates only the braces of b1 a b v=pwl(...) as parameters. */
static bool has_points(const char *text)
{
    static const char points[] = "=pwl(";
    size_t matched = 0U;
    for (size_t i = 0U; text[i] != '\0' && matched + 1U < sizeof points; ++i) {
        if (text[i] == points[matched]) {
            matched++;
        } else if (text[i] != ' ') {
            matched = text[i] == '=' ? 1U : 0U;
        }
    }
    return (bool)(matched + 1U == sizeof points);
}

static bool check_braces(CpSpiceCursor *c, size_t end)
{
    CpSpiceCursor part = *c;
    while (part.at < end) {
        if (part.text[part.at] != '{') {
            part.at++;
            continue;
        }
        CpSpiceWord inside = {NULL, 0U};
        if (!cp_spice_enclosed(&part, &inside)) {
            return cp_spice_fault(c, part.fault);
        }
        const char *defect = cp_spice_check_expression(&inside,
            CP_SPICE_PARAMETERS, NULL);
        if (defect != NULL) {
            return cp_spice_fault(c, defect);
        }
    }
    return true;
}

/* An expression up to the end or the first of the parameters after it. ngspice
 * multiplies also the voltage of a source by m, but equal sources in parallel
 * have one voltage. */
static bool take_signal(CpSpiceCursor *c, bool voltage)
{
    static const char *const keys[] = {"tc1", "tc2", "temp", "dtemp",
                                       "reciproctc", "m", "reciprocm"};
    const size_t count = sizeof keys / sizeof keys[0] - (voltage ? 2U : 0U);
    cp_spice_skip_spaces(c);
    const size_t end = find_key(c->text, c->at);
    const CpSpiceWord expression = {&c->text[c->at], end - c->at};
    const char *defect = cp_spice_check_expression(&expression,
        CP_SPICE_SIGNALS, NULL);
    if (defect != NULL) {
        return cp_spice_fault(c, defect);
    }
    if (has_points(c->text) && !check_braces(c, end)) {
        return false;
    }
    c->at = end;
    while (!cp_spice_at(c, '\0')) {
        CpSpiceWord key = {NULL, 0U};
        if (!cp_spice_take_key(c, &key)) {
            return false;
        }
        if (!cp_spice_word_in(&key, keys, count)) {
            return cp_spice_fault(c, "A source does not have this parameter.");
        }
        if (!cp_spice_value(c, CP_SPICE_PARAMETERS)) {
            return false;
        }
    }
    return true;
}

bool cp_spice_check_behaviour(CpSpiceCursor *cursor)
{
    CpSpiceWord key = {NULL, 0U};
    if (!cp_spice_at_key(cursor)) {
        return cp_spice_fault(cursor, no_value);
    }
    if (!cp_spice_take_key(cursor, &key)) {
        return false;
    }
    const bool voltage = cp_spice_word_is(&key, "v");
    return voltage || cp_spice_word_is(&key, "i")
        ? take_signal(cursor, voltage)
        : cp_spice_fault(cursor, "A source with an expression needs v= or i=.");
}

/* Controlled sources */

/* The two nodes that control e or g: a b, or (a,b). */
static bool take_control(CpSpiceCursor *c)
{
    const bool enclosed = cp_spice_take(c, '(');
    for (size_t i = 0U; i < 2U; ++i) {
        cp_spice_skip_spaces(c);
        const CpSpiceWord node = cp_spice_item(c);
        if (node.count == 0U || cp_spice_at_key(c)) {
            return cp_spice_fault(c, no_value);
        }
        c->at += node.count;
        if (i == 0U) {
            (void)cp_spice_take(c, ',');
        }
    }
    return !enclosed || cp_spice_take(c, ')') ? true
        : cp_spice_fault(c, "An element has too many nodes.");
}

/* gain, or gain=gain, and then only the multiplier of f and g. */
static bool take_gain(CpSpiceCursor *c, bool multiplier)
{
    CpSpiceWord key = {NULL, 0U};
    if (cp_spice_at_key(c)) {
        if (!cp_spice_take_key(c, &key)) {
            return false;
        }
        if (!cp_spice_word_is(&key, "gain")) {
            return cp_spice_fault(c, no_value);
        }
    }
    if (!cp_spice_value(c, CP_SPICE_PARAMETERS)) {
        return false;
    }
    if (multiplier && cp_spice_at_key(c)) {
        if (!cp_spice_take_key(c, &key)) {
            return false;
        }
        if (!cp_spice_word_is(&key, "m")) {
            return cp_spice_fault(c, "A source does not have this parameter.");
        }
        if (!cp_spice_value(c, CP_SPICE_PARAMETERS)) {
            return false;
        }
    }
    return cp_spice_at(c, '\0') ? true : cp_spice_fault(c, no_value);
}

/* value={...}, and vol= for e or cur= for g. */
static bool at_expression(CpSpiceCursor *c, char kind)
{
    cp_spice_skip_spaces(c);
    const CpSpiceWord item = cp_spice_item(c);
    if (!cp_spice_word_is(&item, "value")
        && !cp_spice_word_is(&item, kind == 'e' ? "vol" : "cur")) {
        return false;
    }
    CpSpiceCursor next = {c->text, c->at + item.count, NULL};
    if (!cp_spice_at(&next, '=') && !cp_spice_at(&next, '{')
        && !cp_spice_at(&next, '\'')) {
        return false;
    }
    (void)cp_spice_take(&next, '=');
    c->at = next.at;
    return true;
}

bool cp_spice_check_controlled(CpSpiceCursor *cursor, char kind)
{
    static const char *const names[] = {"vcvs", "vccs", "cccs", "ccvs"};
    const bool nodes = (bool)(kind == 'e' || kind == 'g');
    if (nodes && at_expression(cursor, kind)) {
        return take_signal(cursor, (bool)(kind == 'e'));
    }
    (void)cp_spice_take_word(cursor, names, sizeof names / sizeof names[0]);
    if (nodes) {
        if (!take_control(cursor)) {
            return false;
        }
    } else {
        cp_spice_skip_spaces(cursor);
        cursor->at += cp_spice_item(cursor).count;
    }
    return take_gain(cursor, (bool)(kind == 'f' || kind == 'g'));
}
