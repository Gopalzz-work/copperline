#include "gerber_macro.h"
#include <math.h>

enum {
    STACK_CAP = 16,
    FIELD_CAP = 4200,
    VARIABLE_CAP = 64,
    /* The rounding of a corner to whole nanometres. */
    CORNER_STEP_NM = 3
};

static const double pi = 3.14159265358979323846;
static const double micro = 1000000.0;

typedef struct {
    double numbers[STACK_CAP];
    size_t number_count;
    char operators[STACK_CAP];
    size_t operator_count;
    bool failed;
} Stack;

typedef struct {
    CpGerberStore *store;
    double variables[VARIABLE_CAP + 1];
    bool inches;
} Macro;

/* The fields of one primitive. Only a field that is used is calculated. */
typedef struct {
    const char *text;
    size_t len;
    size_t pos;
    bool failed;
} Fields;

typedef struct {
    double x;
    double y;
} Pair;

bool cp_gerber_decimal(const char *text, size_t len, int64_t *value)
{
    size_t pos = len > 0U && (text[0] == '-' || text[0] == '+') ? 1U : 0U;
    bool negative = (bool)(pos == 1U && text[0] == '-');
    int64_t result = 0;
    size_t digits = 0U;
    size_t decimals = 0U;
    bool fraction = false;
    for (; pos < len; ++pos) {
        if (text[pos] == '.' && !fraction) {
            fraction = true;
            continue;
        }
        if (text[pos] < '0' || text[pos] > '9' || result > INT64_MAX / 100) {
            return false;
        }
        digits++;
        if (decimals < 6U) {
            result = result * 10 + (text[pos] - '0');
            decimals += fraction ? 1U : 0U;
        }
    }
    for (; decimals < 6U; ++decimals) {
        if (result > INT64_MAX / 100) {
            return false;
        }
        result *= 10;
    }
    *value = negative ? -result : result;
    return (bool)(digits > 0U);
}

bool cp_gerber_to_nm(double value, bool inches, int32_t *nm)
{
    double result = round(inches ? value * 25.4 : value);
    if (!(fabs(result) <= (double)CP_GERBER_MAX_NM)) {
        return false;
    }
    *nm = (int32_t)result;
    return true;
}

static int rank(char operator_name)
{
    if (operator_name == '(') {
        return 0;
    }
    return operator_name == '+' || operator_name == '-' ? 1 : 2;
}

static void push_number(Stack *stack, double value)
{
    if (stack->number_count >= (size_t)STACK_CAP) {
        stack->failed = true;
        return;
    }
    stack->numbers[stack->number_count] = value;
    stack->number_count++;
}

static void reduce(Stack *stack)
{
    if (stack->number_count < 2U || stack->operator_count == 0U) {
        stack->failed = true;
        return;
    }
    stack->operator_count--;
    char name = stack->operators[stack->operator_count];
    double right = stack->numbers[stack->number_count - 1U];
    double *left = &stack->numbers[stack->number_count - 2U];
    stack->number_count--;
    if (name == '+') {
        *left += right;
    } else if (name == '-') {
        *left -= right;
    } else if (name == 'x' || name == 'X') {
        *left *= right;
    } else if (name == '/' && fabs(right) > 0.0) {
        *left /= right;
    } else {
        stack->failed = true;
    }
}

static void push_operator(Stack *stack, char name)
{
    for (size_t i = 0U; i < (size_t)STACK_CAP && name != '('
         && stack->operator_count > 0U
         && rank(stack->operators[stack->operator_count - 1U]) >= rank(name); ++i) {
        reduce(stack);
        if (stack->failed) {
            return;
        }
    }
    if (stack->operator_count >= (size_t)STACK_CAP) {
        stack->failed = true;
        return;
    }
    stack->operators[stack->operator_count] = name;
    stack->operator_count++;
}

static void close_group(Stack *stack)
{
    for (size_t i = 0U; i <= (size_t)STACK_CAP && !stack->failed; ++i) {
        if (stack->operator_count == 0U) {
            stack->failed = true;
        } else if (stack->operators[stack->operator_count - 1U] == '(') {
            stack->operator_count--;
            return;
        } else {
            reduce(stack);
        }
    }
}

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

/* Read a number or a variable at *pos. */
static double operand(const Macro *macro, const char *text, size_t len,
                      size_t *pos, bool *ok)
{
    size_t start = *pos;
    bool variable = (bool)(text[start] == '$');
    size_t at = variable ? start + 1U : start;
    size_t first = at;
    while (at < len && (is_digit(text[at]) || (!variable && text[at] == '.'))) {
        at++;
    }
    *pos = at;
    int64_t value = 0;
    if (!cp_gerber_decimal(text + first, at - first, &value)) {
        *ok = false;
        return 0.0;
    }
    if (!variable) {
        return (double)value;
    }
    value /= 1000000;
    if (value < 1 || value > VARIABLE_CAP) {
        *ok = false;
        return 0.0;
    }
    return macro->variables[value];
}

/* Calculate one expression. Values are in 10^-6 units, so a product and a
 * quotient need a correction. KiCad writes line breaks between the fields. */
static bool calculate(const Macro *macro, const char *text, size_t len,
                      double *value)
{
    Stack stack = {{0.0}, 0U, {0}, 0U, false};
    bool need = true;
    size_t pos = 0U;
    bool ok = (bool)(len > 0U);
    while (pos < len && ok && !stack.failed) {
        char c = text[pos];
        bool sign = (bool)(c == '+' || c == '-');
        bool times = (bool)(c == 'x' || c == 'X' || c == '/');
        if (c == '\n' || c == '\r') {
            pos++;
            continue;
        }
        if (need && (c == '$' || c == '.' || is_digit(c))) {
            push_number(&stack, operand(macro, text, len, &pos, &ok) / micro);
            need = false;
            continue;
        }
        pos++;
        if (need && sign) {
            push_number(&stack, 0.0);
            push_operator(&stack, c);
        } else if (need && c == '(') {
            push_operator(&stack, c);
        } else if (!need && c == ')') {
            close_group(&stack);
        } else if (!need && (sign || times)) {
            push_operator(&stack, c);
            need = true;
        } else {
            ok = false;
        }
    }
    for (size_t i = 0U; i < (size_t)STACK_CAP && stack.operator_count > 0U
         && !stack.failed; ++i) {
        reduce(&stack);
    }
    if (!ok || need || stack.failed || stack.number_count != 1U) {
        return false;
    }
    *value = stack.numbers[0] * micro;
    return true;
}

/* The next field of a primitive. It is an error if there is none. */
static double next_field(const Macro *macro, Fields *fields)
{
    size_t start = fields->pos;
    double value = 0.0;
    if (start > fields->len) {
        fields->failed = true;
        return 0.0;
    }
    size_t end = start;
    while (end < fields->len && fields->text[end] != ',') {
        end++;
    }
    fields->pos = end + 1U;
    if (!calculate(macro, fields->text + start, end - start, &value)) {
        fields->failed = true;
    }
    return value;
}

static Pair next_pair(const Macro *macro, Fields *fields)
{
    Pair pair;
    pair.x = next_field(macro, fields);
    pair.y = next_field(macro, fields);
    return pair;
}

/* Turn a point around the origin and add it. angle is in 10^-6 degrees. */
static bool add_turned(const Macro *macro, Pair pair, double angle)
{
    double turn = angle / micro * pi / 180.0;
    CpGerberPoint point = {0, 0};
    double x = pair.x;
    double y = pair.y;
    if (fabs(angle) > 0.0) {
        x = pair.x * cos(turn) - pair.y * sin(turn);
        y = pair.x * sin(turn) + pair.y * cos(turn);
    }
    return (bool)(cp_gerber_to_nm(x, macro->inches, &point.x)
        && cp_gerber_to_nm(y, macro->inches, &point.y)
        && cp_gerber_add_point(macro->store, point));
}

static CpGerberStatus result_of(const Macro *macro, const Fields *fields, bool ok)
{
    if (fields->failed) {
        return CP_GERBER_MALFORMED;
    }
    if (macro->store->full) {
        return CP_GERBER_LIMIT;
    }
    return ok ? CP_GERBER_OK : CP_GERBER_MALFORMED;
}

static CpGerberStatus circle(const Macro *macro, Fields *fields)
{
    int32_t radius = 0;
    double diameter = next_field(macro, fields);
    Pair center = next_pair(macro, fields);
    double angle = fields->pos <= fields->len ? next_field(macro, fields) : 0.0;
    bool ok = (bool)(!fields->failed && diameter >= 0.0
        && cp_gerber_to_nm(diameter / 2.0, macro->inches, &radius)
        && cp_gerber_add_shape(macro->store, false, radius)
        && add_turned(macro, center, angle));
    return result_of(macro, fields, ok);
}

/* The rotation is the last field of an outline, so read it first. */
static CpGerberStatus outline(const Macro *macro, Fields *fields)
{
    double steps = next_field(macro, fields) / micro;
    if (fields->failed || !(steps >= 2.0 && steps <= (double)FIELD_CAP)) {
        return CP_GERBER_MALFORMED;
    }
    size_t count = (size_t)steps;
    size_t start = fields->pos;
    Pair first = next_pair(macro, fields);
    Pair last = first;
    for (size_t i = 0U; i < count; ++i) {
        last = next_pair(macro, fields);
    }
    double angle = next_field(macro, fields);
    size_t end = fields->pos;
    /* The last point repeats the first one. */
    bool closed = (bool)(fabs(last.x - first.x) <= 1.0 && fabs(last.y - first.y) <= 1.0);
    bool ok = (bool)(!fields->failed && closed && cp_gerber_add_shape(macro->store, true, 0));
    fields->pos = start;
    for (size_t i = 0U; i < count && ok; ++i) {
        ok = add_turned(macro, next_pair(macro, fields), angle);
    }
    fields->pos = end;
    return result_of(macro, fields, ok);
}

static CpGerberStatus polygon(const Macro *macro, Fields *fields)
{
    double corners = next_field(macro, fields) / micro;
    Pair center = next_pair(macro, fields);
    double radius = next_field(macro, fields) / 2.0;
    double angle = next_field(macro, fields);
    if (fields->failed || !(corners >= 3.0 && corners <= 12.0)) {
        return CP_GERBER_MALFORMED;
    }
    size_t count = (size_t)corners;
    bool ok = cp_gerber_add_shape(macro->store, true, 0);
    for (size_t i = 0U; i < count && ok; ++i) {
        double turn = 2.0 * pi * (double)i / (double)count;
        Pair corner = {center.x + radius * cos(turn), center.y + radius * sin(turn)};
        ok = add_turned(macro, corner, angle);
    }
    return result_of(macro, fields, ok);
}

/* A rectangle around the line between two points. */
static CpGerberStatus rectangle(const Macro *macro, Fields *fields, bool center)
{
    double width = next_field(macro, fields);
    Pair from = {0.0, 0.0};
    Pair to = {0.0, 0.0};
    if (center) {
        double height = next_field(macro, fields);
        Pair middle = next_pair(macro, fields);
        from.x = middle.x - width / 2.0;
        to.x = middle.x + width / 2.0;
        from.y = middle.y;
        to.y = middle.y;
        width = height;
    } else {
        from = next_pair(macro, fields);
        to = next_pair(macro, fields);
    }
    double angle = next_field(macro, fields);
    double length = hypot(to.x - from.x, to.y - from.y);
    bool ok = (bool)(!fields->failed && width >= 0.0);
    if (!ok || !(length > 0.0)) {
        return result_of(macro, fields, ok);
    }
    double side_x = -(to.y - from.y) / length * width / 2.0;
    double side_y = (to.x - from.x) / length * width / 2.0;
    const Pair corners[4] = {{from.x + side_x, from.y + side_y},
                             {to.x + side_x, to.y + side_y},
                             {to.x - side_x, to.y - side_y},
                             {from.x - side_x, from.y - side_y}};
    ok = cp_gerber_add_shape(macro->store, true, 0);
    for (size_t i = 0U; i < 4U && ok; ++i) {
        ok = add_turned(macro, corners[i], angle);
    }
    return result_of(macro, fields, ok);
}

static CpGerberStatus primitive(const Macro *macro, Fields *fields)
{
    double code = next_field(macro, fields) / micro;
    double exposure = next_field(macro, fields);
    if (fields->failed) {
        return CP_GERBER_MALFORMED;
    }
    int kind = code >= 1.0 && code <= 30.0 && code == floor(code) ? (int)code : 0;
    if (!(exposure > 0.0)) {
        return CP_GERBER_UNSUPPORTED;
    }
    switch (kind) {
    case 1:
        return circle(macro, fields);
    case 4:
        return outline(macro, fields);
    case 5:
        return polygon(macro, fields);
    case 20:
        return rectangle(macro, fields, false);
    case 21:
        return rectangle(macro, fields, true);
    default:
        return CP_GERBER_UNSUPPORTED;
    }
}

/* Read a definition such as $4=$1x0.75. */
static CpGerberStatus define(Macro *macro, const char *text, size_t len)
{
    size_t split = 0U;
    int64_t index = 0;
    double value = 0.0;
    while (split < len && text[split] != '=') {
        split++;
    }
    if (split >= len || !cp_gerber_decimal(text + 1U, split - 1U, &index)
        || index < 1000000 || index / 1000000 > VARIABLE_CAP
        || !calculate(macro, text + split + 1U, len - split - 1U, &value)) {
        return CP_GERBER_MALFORMED;
    }
    macro->variables[index / 1000000] = value;
    return CP_GERBER_OK;
}

/* A comment has the code 0. The number 01 is the circle and not a comment. */
static bool is_comment(const char *text, size_t len)
{
    char next = ' ';
    if (len > 1U) {
        next = text[1];
    }
    bool letter = (bool)((next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z'));
    return (bool)(text[0] == '0' && (letter || next == ' ' || next == ',' || next == '\r'
                                     || next == '\n'));
}

static CpGerberStatus statement(Macro *macro, const char *text, size_t len)
{
    if (len == 0U || is_comment(text, len)) {
        return CP_GERBER_OK;
    }
    if (text[0] == '$') {
        return define(macro, text, len);
    }
    Fields fields = {text, len, 0U, false};
    return primitive(macro, &fields);
}

static double point_gap(CpGerberPoint left, CpGerberPoint right)
{
    return hypot((double)left.x - (double)right.x, (double)left.y - (double)right.y);
}

/* The two ends of a rectangle that is along one edge are at the corners of the
 * edge, and its width is two times the radius. */
static bool along_edge(const CpGerberStore *store, const CpGerberShape *side,
                       CpGerberPoint from, CpGerberPoint to, double radius) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (!side->area || side->count != 4U) {
        return false;
    }
    const CpGerberPoint *p = &store->points[side->first];
    const CpGerberPoint ends[4] = {from, to, to, from};
    double off = 0.0;
    for (size_t i = 0U; i < 4U; ++i) {
        off = fmax(off, fabs(point_gap(p[i], ends[i]) - radius));
    }
    off = fmax(off, fabs(point_gap(p[0], p[3]) - 2.0 * radius));
    off = fmax(off, fabs(point_gap(p[1], p[2]) - 2.0 * radius));
    /* Only a rectangle has two diagonals with this length. */
    double across = hypot(point_gap(from, to), 2.0 * radius);
    off = fmax(off, fabs(point_gap(p[0], p[2]) - across));
    off = fmax(off, fabs(point_gap(p[1], p[3]) - across));
    return (bool)(off <= (double)CORNER_STEP_NM);
}

static bool one_circle(const CpGerberShape *shape, int32_t radius)
{
    return (bool)(!shape->area && shape->count == 1U && shape->radius == radius);
}

/* The shapes after the outline are one circle for each corner, and then one
 * rectangle for each edge with a length, all in the order of the outline. */
static bool round_corners(const CpGerberStore *store, size_t first, int32_t radius)
{
    const CpGerberShape *body = &store->shapes[first];
    const CpGerberPoint *corners = &store->points[body->first];
    size_t next = first + 1U + body->count;
    bool ok = true;
    for (uint32_t i = 0U; i < body->count && ok; ++i) {
        const CpGerberShape *round = &store->shapes[first + 1U + i];
        ok = (bool)(one_circle(round, radius)
                    && point_gap(store->points[round->first], corners[i]) <= (double)CORNER_STEP_NM);
    }
    for (uint32_t i = 0U; i < body->count && ok; ++i) {
        CpGerberPoint from = corners[i];
        CpGerberPoint to = corners[(i + 1U) % body->count];
        if (point_gap(from, to) > 0.0) {
            ok = (bool)(next < store->shape_count
                        && along_edge(store, &store->shapes[next], from, to, (double)radius));
            next++;
        }
    }
    return (bool)(ok && next == store->shape_count);
}

/* KiCad writes a turned oval as a rectangle and a circle at each end. Together
 * they are one thick line. */
static void join_oval(CpGerberStore *store, size_t first)
{
    if (store->shape_count - first == 2U) {
        /* A turned oval that is a circle has no rectangle. */
        const CpGerberShape *a = &store->shapes[first];
        const CpGerberShape *b = &store->shapes[first + 1U];
        if (one_circle(a, a->radius) && one_circle(b, a->radius)
            && !(point_gap(store->points[a->first], store->points[b->first]) > 0.0)) {
            store->shape_count--;
            store->point_count = b->first;
        }
        return;
    }
    if (store->shape_count - first != 3U) {
        return;
    }
    CpGerberShape *body = &store->shapes[first];
    const CpGerberShape *start = &store->shapes[first + 1U];
    const CpGerberShape *stop = &store->shapes[first + 2U];
    int32_t radius = start->radius;
    if (!one_circle(start, radius) || !one_circle(stop, radius)) {
        return;
    }
    CpGerberPoint from = store->points[start->first];
    CpGerberPoint to = store->points[stop->first];
    if (!along_edge(store, body, from, to, (double)radius)) {
        return;
    }
    store->shape_count = first;
    store->point_count = body->first;
    /* The two points use the place of the rectangle, so there is room. */
    (void)(cp_gerber_add_shape(store, false, radius) && cp_gerber_add_point(store, from)
        && cp_gerber_add_point(store, to));
}

/* KiCad writes a pad with round corners as an outline, a circle on each corner
 * and a rectangle along each edge. Together they are the outline with a
 * radius. That one shape gives the exact edge of the pad. */
static void join_round_corners(CpGerberStore *store, size_t first)
{
    size_t count = store->shape_count - first;
    const CpGerberShape *body = &store->shapes[first];
    if (count < 4U || !body->area || count <= (size_t)body->count) {
        return;
    }
    int32_t radius = store->shapes[first + 1U].radius;
    if (!round_corners(store, first, radius)) {
        return;
    }
    store->shape_count = first + 1U;
    store->point_count = (size_t)body->first + body->count;
    store->shapes[first].radius = radius;
}

CpGerberStatus cp_gerber_macro_shapes(CpGerberStore *store, const char *body,
                                      size_t len, const CpGerberParams *params,
                                      bool inches)
{
    Macro macro;
    size_t first = store->shape_count;
    size_t start = 0U;
    if (len > (size_t)CP_GERBER_MACRO_BYTES - store->macro_bytes) {
        store->full = true;
        return CP_GERBER_LIMIT;
    }
    store->macro_bytes += len;
    macro.store = store;
    macro.inches = inches;
    for (size_t i = 0U; i <= (size_t)VARIABLE_CAP; ++i) {
        macro.variables[i] = i > 0U && i <= params->count
            ? (double)params->values[i - 1U] : 0.0;
    }
    for (size_t i = 0U; i <= len; ++i) {
        if (i < len && body[i] != '*') {
            continue;
        }
        while (start < i && (body[start] == '\n' || body[start] == '\r'
                             || body[start] == ' ')) {
            start++;
        }
        CpGerberStatus status = statement(&macro, body + start, i - start);
        if (status != CP_GERBER_OK) {
            return status;
        }
        start = i + 1U;
    }
    join_round_corners(store, first);
    join_oval(store, first);
    return CP_GERBER_OK;
}

bool cp_gerber_add_arc(CpGerberStore *store, const CpGerberArc *arc)
{
    double from_x = (double)arc->start.x - arc->center_x;
    double from_y = (double)arc->start.y - arc->center_y;
    double radius = hypot(from_x, from_y);
    if (!(radius > 0.0) || !(radius <= 2.0 * CP_GERBER_MAX_RADIUS)) {
        return false;
    }
    double to_x = (double)arc->end.x - arc->center_x;
    double to_y = (double)arc->end.y - arc->center_y;
    double begin = atan2(from_y, from_x);
    double end = atan2(to_y, to_x);
    double sweep = arc->clockwise ? begin - end : end - begin;
    if (arc->full) {
        sweep = 2.0 * pi;
    } else if (sweep <= 0.0) {
        sweep += 2.0 * pi;
    }
    double error = (double)CP_GERBER_ARC_ERROR_NM;
    double step = radius > error ? 2.0 * acos(1.0 - error / radius) : pi / 4.0;
    double wanted = ceil(sweep / step);
    if (wanted > (double)CP_GERBER_ARC_POINTS) {
        wanted = (double)CP_GERBER_ARC_POINTS;
    }
    size_t count = (size_t)wanted;
    bool ok = true;
    for (size_t i = 1U; i < count && ok; ++i) {
        double part = (double)i / (double)count;
        double angle = arc->clockwise ? begin - sweep * part : begin + sweep * part;
        /* The ends can have different distances from a rounded middle. This
         * arc is the same in both directions. */
        double reach = radius + (hypot(to_x, to_y) - radius) * part;
        CpGerberPoint point = {0, 0};
        ok = (bool)(cp_gerber_to_nm(arc->center_x + reach * cos(angle), false, &point.x)
            && cp_gerber_to_nm(arc->center_y + reach * sin(angle), false, &point.y)
            && cp_gerber_add_point(store, point));
    }
    return (bool)(ok && cp_gerber_add_point(store, arc->end));
}
