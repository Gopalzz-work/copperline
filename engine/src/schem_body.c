#include "requirements_internal.h"
#include "schem_symbol.h"
#include "sexpr_walk.h"
#include "text.h"

/* The area of the graphics of each unit of a symbol, without its pins. The
 * layout uses it to keep wires and texts off the symbol. */

/* A graphic can be higher than the end of a pin by this length, for example the
 * arrows of the light of a LED. */
enum { BODY_STEPS = 1048576, OVERHANG = 2540000, DEGREE = 1000000,
       NO_ANGLE = -1 };

typedef struct {
    CpSexprReader reader;
    CpSchemPart *part;
    CpSchemBox whole[CP_CIRCUIT_MAX_UNITS + 1];
    unsigned unit;
    bool ends;
    CpSchemBox *box;
    bool used;
    int64_t x;
    int64_t y;
} Body;

static void extend(Body *b, int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchemBox point = {x, -y, x, -y};
    if (b->box->left > b->box->right) {
        *b->box = point;
        return;
    }
    b->box->left = x < b->box->left ? x : b->box->left;
    b->box->right = x > b->box->right ? x : b->box->right;
    b->box->top = -y < b->box->top ? -y : b->box->top;
    b->box->bottom = -y > b->box->bottom ? -y : b->box->bottom;
}

static bool is_point(const char *word)
{
    static const char *const words[] = {"xy", "start", "mid", "end", "at",
                                        "center"};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (cp_text_is(word, words[i])) {
            return true;
        }
    }
    return false;
}

static CpKlibStatus take_group(Body *b, const char *word)
{
    if (is_point(word)) {
        CpKlibStatus status = cp_walk_point(&b->reader, &b->x, &b->y);
        if (status == CP_KLIB_OK) {
            extend(b, b->x, b->y);
        }
        return status;
    }
    if (!cp_text_is(word, "radius")) {
        return CP_KLIB_OK;
    }
    int64_t radius = 0;
    CpKlibStatus status = cp_walk_length(&b->reader, &radius);
    if (status == CP_KLIB_OK) {
        extend(b, b->x - radius, b->y - radius);
        extend(b, b->x + radius, b->y + radius);
    }
    return status;
}

/* All points of one graphic. The reader is after its keyword. */
static CpKlibStatus take_graphic(Body *b)
{
    const unsigned depth = b->reader.depth;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)BODY_STEPS && status == CP_KLIB_OK
                        && b->reader.depth >= depth; ++i) {
        CpSexprToken token;
        status = cp_walk_next(&b->reader, &token);
        if (status != CP_KLIB_OK || token.kind != CP_SEXPR_TOKEN_OPEN) {
            continue;
        }
        char word[CP_WALK_WORD_CAP] = {0};
        status = cp_walk_next(&b->reader, &token);
        for (size_t k = 0U; k < token.len && k + 1U < sizeof word; ++k) {
            word[k] = b->reader.text[token.start + k];
        }
        status = status == CP_KLIB_OK ? take_group(b, word) : status;
    }
    return status;
}

static int64_t least(int64_t a, int64_t b) // NOLINT(bugprone-easily-swappable-parameters)
{
    return a < b ? a : b;
}

static int64_t most(int64_t a, int64_t b) // NOLINT(bugprone-easily-swappable-parameters)
{
    return a > b ? a : b;
}

/* The end of the pin is inside the area. A wire comes to it from the outside, so
 * the area stops there. whole is the area before all cuts. */
static void cut(CpSchemBox *box, const CpSchemBox *whole, int64_t angle,
                int64_t x, int64_t y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t reach = (int64_t)OVERHANG;
    if (box->left > box->right) {
        return;
    }
    if (angle == 0 && x - whole->left <= reach) {
        box->left = least(most(x, box->left), box->right);
    } else if (angle == 180 * (int64_t)DEGREE && whole->right - x <= reach) {
        box->right = most(least(x, box->right), box->left);
    } else if (angle == 90 * (int64_t)DEGREE && whole->bottom - y <= reach) {
        box->bottom = most(least(y, box->bottom), box->top);
    } else if (angle == 270 * (int64_t)DEGREE && y - whole->top <= reach) {
        box->top = least(most(y, box->top), box->bottom);
    } else {
        return;
    }
}

/* The pin with its end at the point of b, for one unit. */
static void cut_unit(Body *b, unsigned unit, int64_t angle) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchemBox *own = &b->whole[unit];
    const CpSchemBox *common = &b->whole[0];
    CpSchemBox whole = common->left > common->right ? *own : *common;
    if (whole.left > whole.right) {
        return;
    }
    if (own->left <= own->right) {
        whole.left = least(whole.left, own->left);
        whole.top = least(whole.top, own->top);
        whole.right = most(whole.right, own->right);
        whole.bottom = most(whole.bottom, own->bottom);
    }
    if (b->x > whole.left && b->x < whole.right && -b->y > whole.top
        && -b->y < whole.bottom) {
        cut(&b->part->bodies[0], &whole, angle, b->x, -b->y);
        cut(&b->part->bodies[unit], &whole, angle, b->x, -b->y);
    }
}

/* The point and the angle of a pin. Without an angle, the group is closed. */
static CpKlibStatus take_end(Body *b, int64_t *angle)
{
    CpKlibStatus status = cp_walk_point(&b->reader, &b->x, &b->y);
    if (status != CP_KLIB_OK) {
        return status;
    }
    CpSexprToken token;
    status = cp_walk_next(&b->reader, &token);
    if (status != CP_KLIB_OK || token.kind == CP_SEXPR_TOKEN_CLOSE) {
        return status;
    }
    if (token.kind != CP_SEXPR_TOKEN_ATOM
        || !cp_json_number_micro(&b->reader.text[token.start], token.len,
                                 angle)) {
        return CP_KLIB_MALFORMED;
    }
    return cp_walk_skip(&b->reader, b->reader.depth);
}

/* The word after hide is yes, or there is no word. */
static CpKlibStatus take_hide(Body *b, bool *hidden)
{
    CpSexprToken token;
    CpKlibStatus status = cp_walk_next(&b->reader, &token);
    if (status != CP_KLIB_OK || token.kind == CP_SEXPR_TOKEN_CLOSE) {
        *hidden = true;
        return status;
    }
    *hidden = cp_sexpr_token_is(&b->reader, &token, "yes");
    return cp_walk_skip(&b->reader, b->reader.depth);
}

/* The reader is after the word pin. A pin of unit 0 belongs to all units. No
 * wire comes to a hidden pin of the type no_connect, so it does not cut the
 * body. Another hidden pin can have a net, for example a passive pin. */
static CpKlibStatus take_pin(Body *b)
{
    CpSexprToken type;
    CpKlibStatus status = cp_walk_next(&b->reader, &type);
    if (status != CP_KLIB_OK || type.kind == CP_SEXPR_TOKEN_CLOSE) {
        return status;
    }
    if (type.kind != CP_SEXPR_TOKEN_ATOM) {
        return CP_KLIB_MALFORMED;
    }
    const bool unused = cp_sexpr_token_is(&b->reader, &type, "no_connect");
    const unsigned last = b->unit == 0U ? (unsigned)CP_CIRCUIT_MAX_UNITS
                                        : b->unit;
    int64_t angle = NO_ANGLE;
    bool hidden = false;
    for (size_t i = 0U; i < (size_t)BODY_STEPS && status == CP_KLIB_OK; ++i) {
        char word[CP_WALK_WORD_CAP];
        status = cp_walk_child(&b->reader, word);
        if (status != CP_KLIB_OK) {
            break;
        }
        status = cp_text_is(word, "at") ? take_end(b, &angle)
            : cp_text_is(word, "hide") ? take_hide(b, &hidden)
            : cp_walk_skip(&b->reader, b->reader.depth);
    }
    const bool cuts = (bool)(angle >= 0 && !(hidden && unused));
    for (unsigned i = b->unit; cuts && i <= last; ++i) {
        cut_unit(b, i, angle);
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : status;
}

/* The unit and the style are the two last numbers of the name: NAME_2_1. */
static bool split_name(const char *name, unsigned *unit, unsigned *style)
{
    size_t end = 0U;
    unsigned *const out[] = {style, unit};
    while (name[end] != '\0') {
        end++;
    }
    for (size_t i = 0U; i < 2U; ++i) {
        unsigned scale = 1U;
        *out[i] = 0U;
        while (end > 0U && name[end - 1U] >= '0' && name[end - 1U] <= '9'
               && scale <= 1000U) {
            *out[i] += (unsigned)(name[end - 1U] - '0') * scale;
            scale *= 10U;
            end--;
        }
        if (scale == 1U || end == 0U || name[end - 1U] != '_') {
            return false;
        }
        end--;
    }
    return true;
}

static CpKlibStatus take_shape(Body *b, bool pin)
{
    if (pin == b->ends) {
        return pin ? take_pin(b) : take_graphic(b);
    }
    return cp_walk_skip(&b->reader, b->reader.depth);
}

static CpKlibStatus take_unit(Body *b)
{
    char name[CP_LIB_ID_CAP];
    char word[CP_WALK_WORD_CAP];
    unsigned unit = 0U;
    unsigned style = 0U;
    CpKlibStatus status = cp_walk_text(&b->reader, name, sizeof name);
    if (status != CP_KLIB_OK || !split_name(name, &unit, &style)
        || unit > (unsigned)CP_CIRCUIT_MAX_UNITS) {
        return status == CP_KLIB_OK ? CP_KLIB_MALFORMED : status;
    }
    b->box = &b->part->bodies[unit];
    b->unit = unit;
    for (size_t i = 0U; i < (size_t)BODY_STEPS; ++i) {
        const unsigned depth = b->reader.depth;
        status = cp_walk_child(&b->reader, word);
        if (status != CP_KLIB_OK) {
            return status == CP_KLIB_END ? CP_KLIB_OK : status;
        }
        status = style > 1U ? cp_walk_skip(&b->reader, depth + 1U)
                            : take_shape(b, cp_text_is(word, "pin"));
        if (status != CP_KLIB_OK) {
            return status;
        }
    }
    return CP_KLIB_LIMIT;
}

/* Read the graphics of all units, or the ends of all pins. */
static bool take_symbol(Body *b, const char *text, size_t length, bool ends)
{
    b->ends = ends;
    CpKlibStatus status = cp_walk_open(&b->reader, text, length, "symbol");
    for (size_t i = 0U; i < (size_t)BODY_STEPS && status == CP_KLIB_OK; ++i) {
        char word[CP_WALK_WORD_CAP];
        const unsigned depth = b->reader.depth;
        status = cp_walk_child(&b->reader, word);
        if (status != CP_KLIB_OK) {
            break;
        }
        status = cp_text_is(word, "symbol") ? take_unit(b)
                                            : cp_walk_skip(&b->reader, depth + 1U);
    }
    return (bool)(status == CP_KLIB_END);
}

bool cp_symbol_bodies(const char *text, size_t length, CpSchemPart *part)
{
    if (text == NULL || part == NULL) {
        return false;
    }
    const CpSchemBox empty = {1, 1, 0, 0};
    for (size_t i = 0U; i <= (size_t)CP_CIRCUIT_MAX_UNITS; ++i) {
        part->bodies[i] = empty;
    }
    Body b;
    cp_zero_bytes(&b, sizeof b);
    b.part = part;
    if (!take_symbol(&b, text, length, false)) {
        return false;
    }
    for (size_t i = 0U; i <= (size_t)CP_CIRCUIT_MAX_UNITS; ++i) {
        b.whole[i] = part->bodies[i];
    }
    return take_symbol(&b, text, length, true);
}
