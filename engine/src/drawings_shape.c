#include "drawings_map.h"
#include "text.h"

/* The areas of texts as KiCad 10 draws them in its own font. The widths and the
 * heights come from the drawings of KiCad 10.0.8. An error of a few tenths of a
 * millimetre is possible for accents and for text with markup. */

enum {
    FONT_UNITS = 21,
    WIDE_ADVANCE = 21,
    FIRST_CHARACTER = 32,
    LAST_CHARACTER = 126,
    /* Thousandths of the size of the text. */
    TOP_OF_TOP = 160,
    TOP_OF_MIDDLE = -740,
    TOP_OF_BOTTOM = -1320,
    FIELD_SHIFT = 200,
    CAPITAL = 1000,
    DESCENT = 330,
    LINE_STEP = 1610,
    LABEL_SHIFT = -80,
    PORT_START = 1300,
    GLOBAL_START = 1000,
    SHAPE_HALF = 900,
    SHAPE_END = 700,
    THOUSAND = 1000
};

/* The step to the next character, in parts of 1/21 of the size. */
static const unsigned char advances[LAST_CHARACTER - FIRST_CHARACTER + 1] = {
    16, 10, 16, 21, 20, 24, 26, 10, 14, 14, 16, 26, 10, 26, 10, 22,
    20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 10, 10, 26, 26, 26, 18,
    27, 18, 21, 21, 21, 19, 18, 21, 22, 10, 16, 21, 17, 24, 22, 22,
    21, 22, 21, 20, 16, 22, 18, 24, 20, 18, 20, 14, 14, 14, 12, 16,
    8, 19, 19, 18, 19, 18, 12, 19, 19, 10, 10, 17, 11, 28, 19, 19,
    19, 19, 13, 17, 12, 19, 16, 22, 17, 16, 17, 14, 20, 14, 15};

static bool markup(const char *text)
{
    return (bool)((text[0] == '~' || text[0] == '_' || text[0] == '^')
                  && text[1] == '{');
}

/* KiCad draws {slash} as one character. */
static bool is_slash(const char *text)
{
    static const char token[] = "{slash}";
    size_t i = 0U;
    while (token[i] != '\0' && text[i] == token[i]) {
        i++;
    }
    return (bool)(token[i] == '\0');
}

/* The characters ~{ } _{ } and ^{ } are markup and have no width. */
int64_t cp_rv_line_width(const char *text, int64_t size)
{
    int64_t units = 0;
    size_t open = 0U;
    for (size_t i = 0U; text != NULL && text[i] != '\0' && text[i] != '\n';
         ++i) {
        const unsigned char byte = (unsigned char)text[i];
        if (is_slash(&text[i])) {
            units += advances['/' - FIRST_CHARACTER];
            i += 6U;
        } else if (markup(&text[i])) {
            open++;
            i++;
        } else if (byte == (unsigned char)'}' && open > 0U) {
            open--;
        } else if (byte >= (unsigned char)FIRST_CHARACTER
                   && byte <= (unsigned char)LAST_CHARACTER) {
            units += advances[byte - (unsigned char)FIRST_CHARACTER];
        } else if ((byte & 0xC0U) != 0x80U) {
            units += WIDE_ADVANCE;
        }
    }
    return units * size / FONT_UNITS;
}

static bool descends(const char *text)
{
    static const char letters[] = "gjpqy,;()[]{}|Q@_$";
    bool found = false;
    for (size_t i = 0U; text[i] != '\0' && !found; ++i) {
        for (size_t k = 0U; k + 1U < sizeof letters; ++k) {
            found = (bool)(found || text[i] == letters[k]);
        }
    }
    return found;
}

void cp_rv_turn(unsigned angle, char mirror, int64_t *x, int64_t *y) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int64_t left = *x;
    const int64_t down = *y;
    if (angle == 90U) {
        *x = down;
        *y = -left;
    } else if (angle == 180U) {
        *x = -left;
        *y = -down;
    } else if (angle == 270U) {
        *x = -down;
        *y = left;
    }
    *y = mirror == 'x' ? -*y : *y;
    *x = mirror == 'y' ? -*x : *x;
}

CpSchemBox cp_rv_box_of(int64_t x1, int64_t y1, int64_t x2, int64_t y2) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpSchemBox box = {x1 < x2 ? x1 : x2, y1 < y2 ? y1 : y2,
                            x1 < x2 ? x2 : x1, y1 < y2 ? y2 : y1};
    return box;
}

bool cp_rv_box_empty(const CpSchemBox *box)
{
    return (bool)(box->right < box->left || box->bottom < box->top);
}

bool cp_rv_boxes_meet(const CpSchemBox *a, const CpSchemBox *b)
{
    return (bool)(!cp_rv_box_empty(a) && !cp_rv_box_empty(b)
                  && a->left <= b->right && b->left <= a->right
                  && a->top <= b->bottom && b->top <= a->bottom);
}

/* The area before a rotation, from the place of the text. */
static CpSchemBox flat_area(const char *text, const CpRvLook *look)
{
    int64_t width = 0;
    int64_t steps = 0;
    const char *line = text;
    for (size_t i = 0U; ; ++i) {
        if (i == 0U || text[i - 1U] == '\n') {
            const int64_t own = cp_rv_line_width(line, look->width);
            width = own > width ? own : width;
        }
        if (text[i] == '\0') {
            break;
        }
        if (text[i] == '\n') {
            steps++;
            line = &text[i + 1U];
        }
    }
    const int64_t lines = steps * (int64_t)LINE_STEP;
    int64_t top = look->vertical < 0 ? (int64_t)TOP_OF_TOP
        : (int64_t)TOP_OF_BOTTOM - lines;
    if (look->vertical == 0) {
        top = (int64_t)TOP_OF_MIDDLE - (lines / 2);
    }
    const int64_t bottom = top + lines + (int64_t)CAPITAL
        + (descends(line) ? (int64_t)DESCENT : 0);
    int64_t left = look->horizontal < 0 ? 0 : -width;
    left = look->horizontal == 0 ? -width / 2 : left;
    const CpSchemBox box = {left, top * look->size / THOUSAND, left + width,
                            bottom * look->size / THOUSAND};
    return box;
}

/* A text is never upside down: 180 degrees reads as 0, and 270 as 90. */
static CpSchemBox place_area(const CpSchemBox *flat, const CpRvLook *look,
                             const CpRvItem *owner)
{
    int64_t x1 = flat->left;
    int64_t y1 = flat->top;
    int64_t x2 = flat->right;
    int64_t y2 = flat->bottom;
    const unsigned angle = look->angle % 180U == 90U ? 90U : 0U;
    cp_rv_turn(angle, '\0', &x1, &y1);
    cp_rv_turn(angle, '\0', &x2, &y2);
    if (owner != NULL) {
        cp_rv_turn(owner->angle, owner->mirror, &x1, &y1);
        cp_rv_turn(owner->angle, owner->mirror, &x2, &y2);
    }
    return cp_rv_box_of(look->x + x1, look->y + y1, look->x + x2,
                        look->y + y2);
}

CpSchemBox cp_rv_text_area(const char *text, const CpRvLook *look,
                           const CpRvItem *owner)
{
    CpSchemBox flat = flat_area(text, look);
    if (owner != NULL) {
        const int64_t shift = (int64_t)FIELD_SHIFT * look->size / THOUSAND;
        flat.top += shift;
        flat.bottom += shift;
    }
    return place_area(&flat, look, owner);
}

CpSchemBox cp_rv_label_area(const char *text, const CpRvLook *look,
                            CpRvKind kind)
{
    CpSchemBox flat = flat_area(text, look);
    const int64_t size = look->size;
    if (kind == CP_RV_LABEL) {
        flat.top += (int64_t)LABEL_SHIFT * size / THOUSAND;
        flat.bottom += (int64_t)LABEL_SHIFT * size / THOUSAND;
        return place_area(&flat, look, NULL);
    }
    /* The outline starts at the place, and the text is inside or after it. */
    const int64_t start = kind == CP_RV_GLOBAL ? (int64_t)GLOBAL_START
                                               : (int64_t)PORT_START;
    const int64_t length = flat.right - flat.left
        + (start + (kind == CP_RV_GLOBAL ? (int64_t)SHAPE_END : 0)) * size
            / THOUSAND;
    const int64_t half = (int64_t)SHAPE_HALF * size / THOUSAND;
    flat.left = look->horizontal > 0 ? -length : 0;
    flat.right = flat.left + length;
    flat.top = -half;
    flat.bottom = half;
    return place_area(&flat, look, NULL);
}

/* Paper */

typedef struct {
    const char *name;
    int64_t width;
    int64_t height;
} Paper;

bool cp_rv_paper(const char *name, int64_t *width, int64_t *height) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const Paper papers[] = {{"A5", 210000000, 148000000},
        {"A4", 297000000, 210000000}, {"A3", 420000000, 297000000},
        {"A2", 594000000, 420000000}, {"A1", 841000000, 594000000},
        {"A0", 1189000000, 841000000}, {"A", 279400000, 215900000},
        {"B", 431800000, 279400000}, {"C", 558800000, 431800000},
        {"D", 863600000, 558800000}, {"E", 1117600000, 863600000},
        {"USLetter", 279400000, 215900000},
        {"USLegal", 355600000, 215900000},
        {"USLedger", 431800000, 279400000}};
    for (size_t i = 0U; i < sizeof papers / sizeof papers[0]; ++i) {
        if (cp_text_is(name, papers[i].name)) {
            *width = papers[i].width;
            *height = papers[i].height;
            return true;
        }
    }
    return false;
}
