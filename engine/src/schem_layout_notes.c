#include "schem_layout_notes.h"
#include "text.h"

enum {
    CHARACTER = 1300000,
    LINE = 2070000,          /* The step between two lines of one text. */
    HEADING_SIZE = 1778000,
    HEADING_SPACE = 3 * CP_LAYOUT_GRID,
    NOTE_GAP = 2 * CP_LAYOUT_PITCH
};

_Static_assert((int)CP_PLAN_NOTE_CAP + (int)CP_PLAN_NOTE_SOURCE_CAP + 32
                   <= (int)CP_LAYOUT_TEXT_CAP,
               "a layout text has the space for a note, its number and its source");

static bool complete_text(const CpPlanNote *note, size_t number,
                          char out[CP_LAYOUT_TEXT_CAP])
{
    CpText text;
    cp_text_init(&text, out, (size_t)CP_LAYOUT_TEXT_CAP);
    cp_text_uint(&text, (unsigned long long)number);
    cp_text_add(&text, ". ");
    cp_text_add(&text, note->text);
    cp_text_add(&text, " [");
    cp_text_add(&text, note->source[0] != '\0' ? note->source
                                               : "no source stated");
    cp_text_char(&text, ']');
    return (bool)!text.failed;
}

/* Change spaces to line feeds, so that each line has at most limit characters.
 * False if one word is longer. */
static bool wrap(char *text, size_t limit, size_t *lines)
{
    size_t columns = 0U;
    size_t word = 0U; /* The characters after the last space. */
    size_t space = 0U;
    *lines = 1U;
    for (size_t i = 0U; text[i] != '\0'; ++i) {
        const size_t step =
            ((unsigned char)text[i] & 0xC0U) != 0x80U ? 1U : 0U;
        columns += step;
        word += step;
        if (text[i] == ' ') {
            space = i;
            word = 0U;
        } else if (word > limit) {
            return false;
        } else if (columns > limit) {
            text[space] = '\n';
            columns = word;
            *lines += 1U;
        }
    }
    return true;
}

static size_t columns_of(const CpLayoutFrame *f)
{
    return (size_t)((f->notes.right - f->notes.left) / CHARACTER);
}

bool cp_notes_fit(const CpSchematic *design, size_t sheet, CpLayout *layout)
{
    if (design == NULL || layout == NULL || sheet >= design->sheet_count) {
        return false;
    }
    const CpSchemSheet *own = &design->sheets[sheet];
    CpLayoutFrame *f = &layout->frame;
    const int64_t step = CP_LAYOUT_PITCH;
    int64_t height = HEADING_SPACE;
    for (size_t i = 0U; i < own->note_count; ++i) {
        char text[CP_LAYOUT_TEXT_CAP];
        size_t lines = 0U;
        if (!complete_text(&design->notes[own->note_start + i], i + 1U, text)
            || !wrap(text, columns_of(f), &lines)) {
            return false;
        }
        height += (int64_t)lines * LINE;
    }
    if (height > f->notes.bottom - f->notes.top) {
        f->notes.top = f->notes.bottom - (height + step - 1) / step * step;
        f->body.bottom = f->notes.top - NOTE_GAP;
    }
    return (bool)(f->body.bottom > f->body.top);
}

/* The number of a note is its key, because a reader calls the note by it. */
bool cp_notes_draw(const CpSchematic *design, size_t sheet, CpLayout *layout)
{
    if (design == NULL || layout == NULL || sheet >= design->sheet_count) {
        return false;
    }
    const CpSchemSheet *own = &design->sheets[sheet];
    const CpLayoutFrame *f = &layout->frame;
    CpLayoutText out = {CP_TEXT_HEADING, "notes", "Notes", 0, 0, HEADING_SIZE,
                        true};
    out.x = f->notes.left;
    out.y = f->notes.top;
    if (own->note_count > 0U && !cp_layout_add_text(layout, &out)) {
        return false;
    }
    out.role = CP_TEXT_NOTE;
    out.size = CP_LAYOUT_TEXT_SIZE;
    out.bold = false;
    out.y += HEADING_SPACE;
    for (size_t i = 0U; i < own->note_count; ++i) {
        CpText key;
        size_t lines = 0U;
        cp_text_init(&key, out.key, sizeof out.key);
        cp_text_uint(&key, (unsigned long long)i + 1ULL);
        if (!complete_text(&design->notes[own->note_start + i], i + 1U,
                           out.text)
            || !wrap(out.text, columns_of(f), &lines)
            || !cp_layout_add_text(layout, &out)) {
            return false;
        }
        out.y += (int64_t)lines * LINE;
    }
    return true;
}
