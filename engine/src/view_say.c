#include "view_say.h"
#include "text.h"
#include "view_text.h"

enum {
    /* Start a new line for the next item after this length. */
    WRAP_BYTES = 160,
    MM_DECIMALS = 6
};

/* A letter of a UTF-8 text and its number of bytes. */
typedef struct {
    uint32_t code;
    size_t bytes;
} Letter;

typedef struct {
    uint32_t low;
    uint32_t high;
} Range;

void cp_say(CpViewWriter *w, const char *text)
{
    cp_text_add(&w->line, text);
}

void cp_say_count(CpViewWriter *w, uint64_t count, const char *one)
{
    cp_text_uint(&w->line, (unsigned long long)count);
    cp_say(w, " ");
    cp_say(w, one);
    cp_say(w, count == 1U ? "" : "s");
}

void cp_say_mm(CpViewWriter *w, int64_t nm)
{
    uint64_t value = nm < 0 ? (uint64_t)(-nm) : (uint64_t)nm;
    uint64_t rest = value % 1000000U;
    cp_say(w, nm < 0 ? "-" : "");
    cp_text_uint(&w->line, (unsigned long long)(value / 1000000U));
    if (rest > 0U) {
        cp_text_char(&w->line, '.');
    }
    uint64_t unit = 100000U;
    for (unsigned int i = 0U; i < (unsigned int)MM_DECIMALS && rest > 0U; ++i) {
        cp_text_char(&w->line, (char)('0' + (int)(rest / unit)));
        rest %= unit;
        unit /= 10U;
    }
}

void cp_say_point(CpViewWriter *w, CpBoardPoint point)
{
    cp_say(w, "(");
    cp_say_mm(w, point.x);
    cp_say(w, ", ");
    cp_say_mm(w, point.y);
    cp_say(w, ")");
}

void cp_say_box(CpViewWriter *w, CpBoardBox box)
{
    cp_say_point(w, box.min);
    cp_say(w, " to ");
    cp_say_point(w, box.max);
}

void cp_say_size(CpViewWriter *w, CpBoardPoint size)
{
    cp_say_mm(w, size.x);
    cp_say(w, " x ");
    cp_say_mm(w, size.y);
}

void cp_say_angle(CpViewWriter *w, double angle)
{
    double thousandths = angle * 1000.0;
    double rounded = thousandths + 0.5;
    cp_say(w, ", angle ");
    cp_say_mm(w, angle >= 0.0 && angle < 360.0 ? (int64_t)rounded * 1000 : 0);
}

/* Read a letter of a valid UTF-8 text. */
static Letter letter_at(const char *text)
{
    static const uint32_t masks[4] = {0x7FU, 0x1FU, 0x0FU, 0x07U};
    uint32_t first = (uint32_t)(unsigned char)text[0];
    size_t more = first < 0x80U ? 0U : first < 0xE0U ? 1U : first < 0xF0U ? 2U : 3U;
    Letter letter = {first & masks[more], more + 1U};
    for (size_t i = 1U; i <= more; ++i) {
        letter.code = (letter.code << 6U) | ((uint32_t)(unsigned char)text[i] & 0x3FU);
    }
    return letter;
}

/* Control characters, line ends, marks for the direction of the text, and
 * letters without a width. */
static bool is_unsafe(uint32_t code)
{
    static const Range ranges[8] = {
        {0U, 0x1FU}, {0x7FU, 0x9FU}, {0xADU, 0xADU}, {0x61CU, 0x61CU},
        {0x200BU, 0x200FU}, {0x2028U, 0x202EU}, {0x2060U, 0x206FU}, {0xFEFFU, 0xFEFFU}
    };
    for (size_t i = 0U; i < sizeof ranges / sizeof ranges[0]; ++i) {
        if (code >= ranges[i].low && code <= ranges[i].high) {
            return true;
        }
    }
    return false;
}

static void say_letter(CpViewWriter *w, const char *text, size_t bytes)
{
    for (size_t i = 0U; i < bytes; ++i) {
        cp_text_char(&w->line, text[i]);
    }
}

void cp_say_clean(CpViewWriter *w, const char *text)
{
    size_t len = 0U;
    while (len < (size_t)CP_VIEW_NAME_CAP && text[len] != '\0') {
        len++;
    }
    bool valid = cp_utf8_valid(text, len);
    for (size_t at = 0U; at < len;) {
        Letter letter = {(uint32_t)(unsigned char)text[at], 1U};
        if (valid) {
            letter = letter_at(text + at);
        }
        bool unsafe = (bool)(is_unsafe(letter.code) || (!valid && letter.code >= 0x80U));
        say_letter(w, unsafe ? "?" : text + at, unsafe ? 1U : letter.bytes);
        at += letter.bytes;
    }
}

void cp_say_text(CpViewWriter *w, CpBoardText text)
{
    char name[CP_VIEW_NAME_CAP];
    bool complete = cp_board_text_copy(w->index, text, name, sizeof name);
    if (!complete) {
        (void)cp_canvas_text_trim(name, sizeof name - 1U);
    }
    cp_say_clean(w, name);
    cp_say(w, complete ? "" : "...");
}

void cp_say_net(CpViewWriter *w, uint32_t net)
{
    if (net == CP_BOARD_NONE) {
        cp_say(w, "no net");
    } else {
        cp_say_text(w, w->index->nets[net].name);
    }
}

void cp_say_layer(CpViewWriter *w, CpBoardLayer layer)
{
    if ((uint32_t)layer < w->index->layer_count) {
        cp_say_text(w, w->index->layers[layer].name);
    } else {
        cp_say(w, "an unknown layer");
    }
}

void cp_say_layers(CpViewWriter *w, CpBoardLayerSet layers)
{
    bool first = true;
    for (uint32_t i = 0U; i < w->index->copper_count; ++i) {
        if (cp_board_layer_has(layers, (CpBoardLayer)i)
            && cp_board_layer_has(w->scene->copper, (CpBoardLayer)i)) {
            cp_say(w, first ? "" : ", ");
            cp_say_layer(w, (CpBoardLayer)i);
            first = false;
        }
    }
    cp_say(w, first ? "no layer of the picture" : "");
}

/* The report has at most 3,000 bytes. All but the paths and the lines needs less
 * than 400. */
void cp_view_facts_room(CpViewFacts *facts, size_t paths)
{
    const size_t most = 2600U;
    facts->room = paths < most ? most - paths : 0U;
    if (facts->room < (size_t)CP_VIEW_PAGE_MIN) {
        facts->room = (size_t)CP_VIEW_PAGE_MIN;
    }
    if (facts->room > (size_t)CP_VIEW_PAGE_BYTES) {
        facts->room = (size_t)CP_VIEW_PAGE_BYTES;
    }
}

/* Add a complete line to the page, or remember that the next page starts with
 * it. */
static void add_line(CpViewFacts *facts, const char *line, size_t len)
{
    size_t weight = len + 2U;
    for (size_t i = 0U; i < len; ++i) {
        weight += (unsigned char)line[i] > 127U || line[i] == '"' || line[i] == '\\' ? 1U : 0U;
    }
    if (facts->len + len > (size_t)CP_VIEW_PAGE_BYTES
        || (facts->len > 0U && facts->weight + weight > facts->room)) {
        facts->next = facts->total;
        return;
    }
    facts->weight += weight;
    for (size_t i = 0U; i < len; ++i) {
        facts->text[facts->len + i] = line[i];
    }
    facts->len += len;
    facts->text[facts->len] = '\0';
}

/* A line with too many letters loses its last ones. */
void cp_say_end(CpViewWriter *w)
{
    static const char cut[] = "...\n";
    cp_say(w, "\n");
    if (w->line.failed) {
        w->line.failed = false;
        w->line.len = cp_canvas_text_trim(w->buffer, sizeof w->buffer - sizeof cut);
        cp_say(w, cut);
    }
    w->facts->total++;
    if (w->facts->total >= w->facts->first && w->facts->next == 0U) {
        add_line(w->facts, w->buffer, w->line.len);
    }
    cp_text_init(&w->line, w->buffer, sizeof w->buffer);
}

bool cp_say_wrap(CpViewWriter *w, const char *start)
{
    if (w->line.len <= (size_t)WRAP_BYTES) {
        return false;
    }
    cp_say_end(w);
    cp_say(w, start);
    return true;
}

bool cp_say_on_page(const CpViewWriter *w)
{
    return (bool)(w->facts->total + 1U >= w->facts->first && w->facts->next == 0U);
}
