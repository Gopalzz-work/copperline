#include "view_text.h"
#include "text.h"

enum {
    /* A capital letter is 8 steps high. Letters with a tail use 2 more. */
    CAPITAL_STEPS = 8,
    SPACE_STEPS = 3,
    GAP_STEPS = 2,
    FIRST_LETTER = 32,
    LETTERS = 95,
    EXTRA_LETTERS = 4
};

/* One letter: its width in steps, and its lines. Each pair of characters is a
 * point, first x and then y, with A for 10. "|" starts a new line. y is 0 at the
 * top of a capital letter and 8 at its foot. */
typedef struct {
    int32_t width;
    const char *lines;
} Glyph;

/* The next part of a text. glyph is NULL for "~{" and "}". */
typedef struct {
    const Glyph *glyph;
    size_t used;
    bool known;
    bool bar;
} Letter;

static const Glyph missing = {4, "00 40 48 08 00"};

/* Letters 32 to 126 of ASCII. */
static const Glyph glyphs[LETTERS] = {
    {SPACE_STEPS, ""},
    {0, "00 05|08 08"},
    {2, "00 02|20 22"},
    {5, "11 18|41 48|03 53|06 56"},
    {5, "51 40 10 01 03 14 44 55 57 48 18 07|30 38"},
    {5, "50 08|11 11|47 47"},
    {5, "58 02 01 10 20 31 32 04 07 18 38 55"},
    {0, "00 02"},
    {2, "20 02 06 28"},
    {2, "00 22 26 08"},
    {4, "21 27|02 46|42 06"},
    {4, "05 45|23 27"},
    {1, "18 0A"},
    {3, "05 35"},
    {0, "08 08"},
    {4, "08 40"},
    {5, "10 40 51 57 48 18 07 01 10|42 16"},
    {4, "02 20 28|08 48"},
    {5, "01 10 40 51 53 08 58"},
    {5, "01 10 40 51 53 44 24|44 55 57 48 18 07"},
    {5, "48 40 06 56"},
    {5, "50 00 03 43 54 57 48 18 07"},
    {5, "40 20 02 07 18 48 57 54 43 13 04"},
    {5, "00 50 28"},
    {5, "14 03 01 10 40 51 53 44 14 05 07 18 48 57 55 44"},
    {5, "18 38 56 51 40 10 01 04 15 45 54"},
    {0, "04 04|08 08"},
    {1, "14 14|18 0A"},
    {4, "42 05 48"},
    {4, "04 44|06 46"},
    {4, "02 45 08"},
    {4, "01 10 30 41 43 24 25|28 28"},
    {8, "65 56 36 25 23 32 52 63 65 76 85 82 60 20 02 06 28 68"},
    {6, "08 30 68|15 55"},
    {5, "04 34 43 41 30 00 08 48 57 55 44 34"},
    {5, "51 40 10 01 07 18 48 57"},
    {5, "00 08 38 56 52 30 00"},
    {5, "50 00 08 58|04 44"},
    {5, "50 00 08|04 44"},
    {5, "51 40 10 01 07 18 48 57 54 34"},
    {5, "00 08|50 58|04 54"},
    {4, "00 40|20 28|08 48"},
    {4, "40 47 38 18 07"},
    {5, "00 08|50 05|23 58"},
    {5, "00 08 58"},
    {6, "08 00 34 60 68"},
    {5, "08 00 58 50"},
    {5, "10 40 51 57 48 18 07 01 10"},
    {5, "08 00 40 51 53 44 04"},
    {5, "10 40 51 57 48 18 07 01 10|36 59"},
    {5, "08 00 40 51 53 44 04|24 58"},
    {5, "51 40 10 01 03 14 44 55 57 48 18 07"},
    {6, "00 60|30 38"},
    {5, "00 07 18 48 57 50"},
    {6, "00 38 60"},
    {8, "00 28 42 68 80"},
    {5, "00 58|50 08"},
    {6, "00 34 60|34 38"},
    {5, "00 50 08 58"},
    {2, "20 00 08 28"},
    {4, "00 48"},
    {2, "00 20 28 08"},
    {4, "02 20 42"},
    {4, "09 49"},
    {1, "00 12"},
    {4, "13 33 44 48|45 15 06 07 18 38 47"},
    {4, "00 08|04 13 33 44 47 38 18 07"},
    {4, "44 33 13 04 07 18 38 47"},
    {4, "40 48|44 33 13 04 07 18 38 47"},
    {4, "06 46 44 33 13 04 07 18 38 47"},
    {3, "30 20 11 18|03 33"},
    {4, "43 49 3A 1A 09|44 33 13 04 07 18 38 47"},
    {4, "00 08|04 13 33 44 48"},
    {2, "03 13 18|08 28|10 10"},
    {2, "23 29 1A 0A|20 20"},
    {4, "00 08|43 06|15 48"},
    {2, "00 10 17 28"},
    {6, "03 08|04 13 23 34 38|34 43 53 64 68"},
    {4, "03 08|04 13 33 44 48"},
    {4, "13 33 44 47 38 18 07 04 13"},
    {4, "03 0A|04 13 33 44 47 38 18 07"},
    {4, "43 4A|44 33 13 04 07 18 38 47"},
    {3, "03 08|05 23 33"},
    {4, "44 33 13 04 15 35 46 47 38 18 07"},
    {3, "10 17 28 38|03 33"},
    {4, "03 07 18 38 47|43 48"},
    {4, "03 28 43"},
    {6, "03 18 34 58 63"},
    {4, "03 48|43 08"},
    {4, "03 28|43 1A 0A"},
    {4, "03 43 08 48"},
    {4, "40 31 33 04 35 37 48"},
    {0, "00 0A"},
    {4, "00 11 13 44 15 17 08"},
    {5, "05 14 24 35 45 54"}
};

/* Read one UTF-8 letter of two bytes. The other letters in this table are the
 * units and signs that part values use. */
static const Glyph *extra_glyph(unsigned int code)
{
    static const Glyph extra[EXTRA_LETTERS] = {
        {4, "03 0A|07 18 38 47|43 48"},
        {6, "08 28 26 04 02 20 40 62 64 46 48 68"},
        {2, "10 21 12 01 10"},
        {4, "03 43|21 25|08 48"}
    };
    if (code == 0xB5U || code == 0x3BCU) {
        return &extra[0];
    }
    if (code == 0x3A9U) {
        return &extra[1];
    }
    if (code == 0xB0U) {
        return &extra[2];
    }
    return code == 0xB1U ? &extra[3] : NULL;
}

/* The number of bytes in the UTF-8 letter at the start of the text, or 1 for a
 * byte that is not valid. */
static size_t letter_bytes(const char *text, size_t len)
{
    for (size_t count = 1U; count <= 4U && count <= len; ++count) {
        if (cp_utf8_valid(text, count)) {
            return count;
        }
    }
    return 1U;
}

static Letter next_letter(const char *text, size_t len, bool in_bar)
{
    Letter letter = {NULL, 1U, true, in_bar};
    unsigned int first = (unsigned int)(unsigned char)text[0];
    if (!in_bar && len > 1U && text[0] == '~' && text[1] == '{') {
        letter.used = 2U;
        letter.bar = true;
    } else if (in_bar && text[0] == '}') {
        letter.bar = false;
    } else if (first >= (unsigned int)FIRST_LETTER
               && first < (unsigned int)(FIRST_LETTER + LETTERS)) {
        letter.glyph = &glyphs[first - (unsigned int)FIRST_LETTER];
    } else {
        letter.used = letter_bytes(text, len);
        if (letter.used == 2U) {
            letter.glyph = extra_glyph(((first & 0x1FU) << 6U)
                                       | ((unsigned int)(unsigned char)text[1] & 0x3FU));
        }
        if (letter.glyph == NULL) {
            letter.glyph = &missing;
            letter.known = false;
        }
    }
    return letter;
}

/* A number of steps in units. */
static int64_t scaled(int64_t steps, int32_t height)
{
    return ((steps * height) + (CAPITAL_STEPS / 2)) / CAPITAL_STEPS;
}

int32_t cp_canvas_text_width(const CpCanvasText *text)
{
    int64_t steps = 0;
    bool bar = false;
    for (size_t at = 0U; at < text->len;) {
        Letter letter = next_letter(text->text + at, text->len - at, bar);
        if (letter.glyph != NULL) {
            steps += (int64_t)letter.glyph->width + GAP_STEPS;
        }
        bar = letter.bar;
        at += letter.used;
        if (steps > CP_CANVAS_MAX_COORD) {
            return CP_CANVAS_MAX_COORD;
        }
    }
    int64_t width = steps > 0 ? scaled(steps - GAP_STEPS, text->height) : 0;
    return width > CP_CANVAS_MAX_COORD ? CP_CANVAS_MAX_COORD : (int32_t)width;
}

bool cp_canvas_text_known(const char *text, size_t len)
{
    bool bar = false;
    for (size_t at = 0U; at < len;) {
        Letter letter = next_letter(text + at, len - at, bar);
        if (!letter.known) {
            return false;
        }
        bar = letter.bar;
        at += letter.used;
    }
    return true;
}

size_t cp_canvas_text_trim(char *text, size_t len)
{
    size_t end = 0U;
    while (end < len && text[end] != '\0') {
        end++;
    }
    size_t start = end;
    for (size_t back = 1U; back <= 4U && back <= end; ++back) {
        unsigned int byte = (unsigned int)(unsigned char)text[end - back];
        if ((byte & 0xC0U) != 0x80U) {
            start = end - back;
            break;
        }
    }
    if (!cp_utf8_valid(text + start, end - start)) {
        end = start;
    }
    text[end] = '\0';
    return end;
}

static int64_t step_value(char c)
{
    return c == 'A' ? 10 : (int64_t)(c - '0');
}

typedef struct {
    CpCanvasPoint origin;
    int32_t height;
    int32_t radius;
} Pen;

static CpCanvasPoint pen_point(const Pen *pen, int64_t x, int64_t y)
{
    CpCanvasPoint point = {(int32_t)(pen->origin.x + scaled(x, pen->height)),
                           (int32_t)(pen->origin.y + scaled(y, pen->height))};
    return point;
}

/* Each point has three characters: x, y and a separator. */
static void draw_glyph(CpCanvas *canvas, const Glyph *glyph, const Pen *pen)
{
    CpCanvasPoint last = {0, 0};
    bool connected = false;
    for (size_t at = 0U; glyph->lines[at] != '\0'; at += 3U) {
        CpCanvasPoint point = pen_point(pen, step_value(glyph->lines[at]),
                                        step_value(glyph->lines[at + 1U]));
        if (connected) {
            (void)cp_canvas_line(canvas, last, point, pen->radius);
        }
        last = point;
        if (glyph->lines[at + 2U] == '\0') {
            break;
        }
        connected = (bool)(glyph->lines[at + 2U] == ' ');
    }
}

static void draw_bar(CpCanvas *canvas, const Pen *pen, int32_t width)
{
    CpCanvasPoint from = pen_point(pen, 0, 0);
    int64_t above = scaled(2, pen->height);
    from.y = (int32_t)(from.y - above);
    CpCanvasPoint to = {from.x + width, from.y};
    (void)cp_canvas_line(canvas, from, to, pen->radius);
}

bool cp_canvas_text(CpCanvas *canvas, const CpCanvasText *text, int32_t extra)
{
    const int32_t limit = CP_CANVAS_MAX_COORD / 2;
    int32_t width = cp_canvas_text_width(text);
    if (text->height < 0 || text->height > CP_CANVAS_MAX_SIDE * CP_CANVAS_UNIT
        || extra < 0 || extra > text->height || width > limit
        || text->at.x < -limit || text->at.x > limit - width
        || text->at.y < -limit || text->at.y > limit) {
        return false;
    }
    bool bar = false;
    int64_t steps = 0;
    for (size_t at = 0U; at < text->len;) {
        Letter letter = next_letter(text->text + at, text->len - at, bar);
        Pen pen = {text->at, text->height, (text->height / 14) + extra};
        pen.origin.x += (int32_t)scaled(steps, text->height);
        if (letter.glyph != NULL) {
            draw_glyph(canvas, letter.glyph, &pen);
            steps += (int64_t)letter.glyph->width + GAP_STEPS;
        }
        if (letter.glyph != NULL && bar) {
            draw_bar(canvas, &pen, (int32_t)scaled((int64_t)letter.glyph->width
                                                   + GAP_STEPS, text->height));
        }
        bar = letter.bar;
        at += letter.used;
    }
    return true;
}
