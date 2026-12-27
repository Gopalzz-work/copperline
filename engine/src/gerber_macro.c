#include "gerber_macro.h"
#include <math.h>

/* The aperture macros of KiCad 10.0.9, from gbr_plotter_aperture_macros.h and
 * APER_MACRO_FREEPOLY::Format in GERBER_plotter.cpp. Each of them is one filled shape, so
 * no expression is calculated: another text is another macro, and the reader refuses it. */

enum {
    /* KiCad draws a free shape with more corners as a region. */
    FREE_CORNERS = 4991,
    /* The rounding of the corners of a turned rectangle. */
    SQUARE_STEP_NM = 4
};

static const double pi = 3.14159265358979323846;

typedef struct {
    const char *name;
    CpGerberMacroKind kind;
    size_t corners;
    size_t params;
    /* The statements without the comments. */
    const char *body;
} Form;

static const Form forms[] = {
    {"RoundRect", CP_GERBER_MACRO_ROUND_RECT, 4U, 10U,
     "4,1,4,$2,$3,$4,$5,$6,$7,$8,$9,$2,$3,0*1,1,$1+$1,$2,$3*1,1,$1+$1,$4,$5*1,1,$1+$1,$6,$7*"
     "1,1,$1+$1,$8,$9*20,1,$1+$1,$2,$3,$4,$5,0*20,1,$1+$1,$4,$5,$6,$7,0*"
     "20,1,$1+$1,$6,$7,$8,$9,0*20,1,$1+$1,$8,$9,$2,$3,0*"},
    {"RotRect", CP_GERBER_MACRO_TURNED_RECT, 4U, 3U, "21,1,$1,$2,0,0,$3*"},
    {"HorizOval", CP_GERBER_MACRO_OVAL, 2U, 6U,
     "20,1,$1,$2,$3,$4,$5,0*1,1,$1,$2,$3*1,1,$1,$4,$5*"},
    {"Outline4P", CP_GERBER_MACRO_OUTLINE, 4U, 9U, "4,1,4,$1,$2,$3,$4,$5,$6,$7,$8,$1,$2,$9*"},
    {"Outline5P", CP_GERBER_MACRO_OUTLINE, 5U, 11U,
     "4,1,5,$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$1,$2,$11*"},
    {"Outline6P", CP_GERBER_MACRO_OUTLINE, 6U, 13U,
     "4,1,6,$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$1,$2,$13*"},
    {"Outline7P", CP_GERBER_MACRO_OUTLINE, 7U, 15U,
     "4,1,7,$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$1,$2,$15*"},
    {"Outline8P", CP_GERBER_MACRO_OUTLINE, 8U, 17U,
     "4,1,8,$1,$2,$3,$4,$5,$6,$7,$8,$9,$10,$11,$12,$13,$14,$15,$16,$1,$2,$17*"}};

static const char free_name[] = "FreePoly";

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

static bool is_digit(char c)
{
    return (bool)(c >= '0' && c <= '9');
}

bool cp_gerber_number(const char *text, size_t len, int64_t *value)
{
    size_t first = len > 0U && text[0] == '-' ? 1U : 0U;
    bool ends = (bool)(len > first && is_digit(text[first]) && is_digit(text[len - 1U]));
    return (bool)(ends && cp_gerber_decimal(text, len, value));
}

static bool is_break(char c)
{
    return (bool)(c == '\n' || c == '\r');
}

/* Compare the statement text[first, end) with the next one of a form, which starts at *at.
 * end is the place of its star. A comment starts with "0 " and is not in the form. */
static bool same_statement(const char *text, size_t first, size_t end, const char *form, size_t *at)
{
    if (first + 1U < end && text[first] == '0' && text[first + 1U] == ' ') {
        return true;
    }
    for (size_t pos = first; pos <= end; ++pos) {
        /* A byte 0 in the file is not the end of the form. */
        if (form[*at] == '\0' || form[*at] != text[pos]) {
            return false;
        }
        (*at)++;
    }
    return true;
}

/* Compare the statements with those of a form. */
static bool same_body(const char *text, size_t len, const char *form)
{
    size_t first = 0U;
    size_t at = 0U;
    for (size_t pos = 0U; pos < len; ++pos) {
        bool skip = (bool)(first == pos && is_break(text[pos]));
        bool star = (bool)(text[pos] == '*');
        if (star && !same_statement(text, first, pos, form, &at)) {
            return false;
        }
        first = skip || star ? pos + 1U : first;
    }
    return (bool)(first == len && form[at] == '\0');
}

static bool same_name(const char *text, size_t len, const char *name, size_t *end)
{
    size_t i = 0U;
    while (i < len && name[i] != '\0' && text[i] == name[i]) {
        i++;
    }
    *end = i;
    return (bool)(name[i] == '\0');
}

/* The next number of a free shape. KiCad starts a new line after some corners. */
static bool next_number(const char *text, size_t len, size_t *pos, int64_t *value)
{
    while (*pos < len && is_break(text[*pos])) {
        (*pos)++;
    }
    size_t start = *pos;
    while (*pos < len && text[*pos] != ',') {
        (*pos)++;
    }
    bool ok = (bool)(*pos < len && cp_gerber_number(text + start, *pos - start, value));
    *pos += ok ? 1U : 0U;
    return ok;
}

static bool add_pair(CpGerberStore *store, Pair pair)
{
    CpGerberPoint point = {0, 0};
    return (bool)(cp_gerber_to_nm(pair.x, false, &point.x)
                  && cp_gerber_to_nm(pair.y, false, &point.y)
                  && cp_gerber_add_point(store, point));
}

/* Turn a point around the origin. angle is in 10^-6 degrees. */
static Pair turned(Pair pair, int64_t angle)
{
    double turn = (double)angle / 1000000.0 * pi / 180.0;
    Pair result = {pair.x * cos(turn) - pair.y * sin(turn), pair.x * sin(turn) + pair.y * cos(turn)};
    return angle == 0 ? pair : result;
}

/* The text of a free shape: 4,1,<corners>, then each corner and the first one again, and
 * then the parameter for the rotation. Without a store the text is only examined. */
static bool free_shape(const char *text, size_t len, CpGerberStore *store, int64_t angle)
{
    int64_t head[3] = {0, 0, 0};
    int64_t first[2] = {0, 0};
    int64_t value[2] = {0, 0};
    size_t pos = 0U;
    bool ok = true;
    for (size_t i = 0U; i < 3U && ok; ++i) {
        ok = next_number(text, len, &pos, &head[i]);
    }
    int64_t corners = head[2] / 1000000;
    ok = (bool)(ok && head[0] == 4000000 && head[1] == 1000000 && head[2] % 1000000 == 0
                && corners >= 1 && corners <= (int64_t)FREE_CORNERS);
    for (int64_t i = 0; i <= corners && ok; ++i) {
        ok = (bool)(next_number(text, len, &pos, &value[0])
                    && next_number(text, len, &pos, &value[1]));
        first[0] = i == 0 ? value[0] : first[0];
        first[1] = i == 0 ? value[1] : first[1];
        const Pair pair = {(double)value[0], (double)value[1]};
        if (ok && store != NULL && i < corners) {
            ok = add_pair(store, turned(pair, angle));
        }
    }
    while (pos < len && is_break(text[pos])) {
        pos++;
    }
    return (bool)(ok && value[0] == first[0] && value[1] == first[1] && len - pos == 3U
                  && text[pos] == '$' && text[pos + 1U] == '1' && text[pos + 2U] == '*');
}

bool cp_gerber_macro_known(const char *text, CpGerberMacro *macro)
{
    const char *name = text + macro->name;
    size_t end = 0U;
    for (size_t i = 0U; i < sizeof forms / sizeof forms[0]; ++i) {
        if (same_name(name, macro->name_len, forms[i].name, &end) && end == macro->name_len) {
            macro->kind = forms[i].kind;
            macro->corners = forms[i].corners;
            macro->params = forms[i].params;
            return same_body(text + macro->body, macro->body_len, forms[i].body);
        }
    }
    if (!same_name(name, macro->name_len, free_name, &end) || end == macro->name_len) {
        return false;
    }
    for (size_t i = end; i < macro->name_len; ++i) {
        if (!is_digit(name[i])) {
            return false;
        }
    }
    macro->kind = CP_GERBER_MACRO_FREE;
    macro->corners = 0U;
    macro->params = 1U;
    return free_shape(text + macro->body, macro->body_len, NULL, 0);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static bool add_corners(CpGerberStore *store, const Pair *corners, size_t count, int64_t angle)
{
    bool ok = cp_gerber_add_shape(store, true, 0);
    for (size_t i = 0U; i < count && ok; ++i) {
        ok = add_pair(store, turned(corners[i], angle));
    }
    return ok;
}

/* The four corners are those of a rectangle: opposite sides are equal, and so are the
 * two diagonals. */
static bool is_square(const int64_t v[8])
{
    double skew = fmax(fabs((double)(v[0] + v[4] - v[2] - v[6])), fabs((double)(v[1] + v[5] - v[3] - v[7])));
    double across = hypot((double)(v[4] - v[0]), (double)(v[5] - v[1]));
    double other = hypot((double)(v[6] - v[2]), (double)(v[7] - v[3]));
    return (bool)(skew <= (double)SQUARE_STEP_NM && fabs(across - other) <= (double)SQUARE_STEP_NM);
}

/* A rectangle with a radius around it. */
static bool round_rect(CpGerberStore *store, const CpGerberParams *params)
{
    const int64_t *v = params->values;
    int32_t radius = 0;
    bool ok = (bool)(v[0] >= 0 && v[9] == 0 && is_square(&v[1])
                     && cp_gerber_to_nm((double)v[0], false, &radius)
                     && cp_gerber_add_shape(store, true, radius));
    for (size_t i = 0U; i < 4U && ok; ++i) {
        const Pair pair = {(double)v[2U * i + 1U], (double)v[2U * i + 2U]};
        ok = add_pair(store, pair);
    }
    return ok;
}

/* A thick line, or a circle when both ends are at one point. */
static bool oval(CpGerberStore *store, const CpGerberParams *params)
{
    const int64_t *v = params->values;
    const Pair from = {(double)v[1], (double)v[2]};
    const Pair to = {(double)v[3], (double)v[4]};
    int32_t radius = 0;
    bool line = (bool)(v[1] != v[3] || v[2] != v[4]);
    return (bool)(v[0] >= 0 && v[5] == 0 && cp_gerber_to_nm((double)v[0] / 2.0, false, &radius)
                  && cp_gerber_add_shape(store, false, radius) && add_pair(store, from)
                  && (!line || add_pair(store, to)));
}

static bool turned_rect(CpGerberStore *store, const CpGerberParams *params)
{
    double x = (double)params->values[0] / 2.0;
    double y = (double)params->values[1] / 2.0;
    const Pair corners[4] = {{-x, -y}, {x, -y}, {x, y}, {-x, y}};
    return (bool)(x >= 0.0 && y >= 0.0 && add_corners(store, corners, 4U, params->values[2]));
}

static bool outline(CpGerberStore *store, const CpGerberParams *params, size_t count)
{
    Pair corners[8];
    for (size_t i = 0U; i < count && i < 8U; ++i) {
        corners[i].x = (double)params->values[2U * i];
        corners[i].y = (double)params->values[2U * i + 1U];
    }
    return add_corners(store, corners, count, params->values[2U * count]);
}

CpGerberStatus cp_gerber_macro_shapes(CpGerberStore *store, const char *text,
                                      const CpGerberMacro *macro, const CpGerberParams *params)
{
    bool ok = false;
    if (params->count != macro->params) {
        return CP_GERBER_MALFORMED;
    }
    if (macro->body_len > (size_t)CP_GERBER_MACRO_BYTES - store->macro_bytes) {
        store->full = true;
        return CP_GERBER_LIMIT;
    }
    store->macro_bytes += macro->body_len;
    switch (macro->kind) {
    case CP_GERBER_MACRO_ROUND_RECT:
        ok = round_rect(store, params);
        break;
    case CP_GERBER_MACRO_OVAL:
        ok = oval(store, params);
        break;
    case CP_GERBER_MACRO_TURNED_RECT:
        ok = turned_rect(store, params);
        break;
    case CP_GERBER_MACRO_OUTLINE:
        ok = outline(store, params, macro->corners);
        break;
    default:
        ok = (bool)(cp_gerber_add_shape(store, true, 0)
                    && free_shape(text + macro->body, macro->body_len, store, params->values[0]));
        break;
    }
    if (store->full) {
        return CP_GERBER_LIMIT;
    }
    return ok ? CP_GERBER_OK : CP_GERBER_MALFORMED;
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
