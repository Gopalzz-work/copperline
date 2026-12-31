#include <string.h>
#include "drawings.h"
#include "schem_symbol.h"
#include "text.h"

/* The drawings that KiCad makes, one for each use of a sheet, in black on
 * white. The review adds the draft mark in the margin and nothing else, so the
 * drawing is what KiCad has. */

static const char folder[] = "review";

static bool refuse(CpDrawings *r, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpError *error = &r->check.error;
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_TOOL, "external_tool_failure", reason,
            message,
            "Open the project in the selected KiCad and check that it can plot each sheet. Give each sheet its own name.");
    }
    return false;
}

/* KiCad divides the names with a hyphen, and it changes a backslash. */
static char file_letter(char c)
{
    if (c == '\\') {
        return '_';
    }
    return (char)(c == '/' ? '-' : c);
}

/* KiCad names a drawing after the project and the names of the sheets above. */
static bool drawing_name(const CpDrawings *r, size_t instance,
                         char out[CP_PATH_CAP])
{
    const char *place = cp_drawings_word(r, r->instances[instance].place);
    CpText text;
    cp_text_init(&text, out, CP_PATH_CAP);
    cp_text_add(&text, r->project);
    for (size_t i = 0U; place[i] != '\0'; ++i) {
        if (place[i] == '/' && place[i + 1U] == '\0') {
            break;
        }
        cp_text_char(&text, file_letter(place[i]));
    }
    cp_text_add(&text, ".svg");
    return (bool)!text.failed;
}

bool cp_drawings_read_drawing(CpDrawings *drawings, size_t instance, size_t *length)
{
    CpCheck *c = &drawings->check;
    char root[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    char name[CP_PATH_CAP];
    if (!drawing_name(drawings, instance, name)
        || !cp_kicad_path(&c->kicad, folder, root, &c->error)
        || !cp_path_join(path, root, name)
        || cp_project_read_bounded(root, path, c->text, sizeof c->text - 1U,
                                   length) != CP_READ_OK
        || !cp_kicad_drawing_complete(c->text, *length)) {
        return refuse(drawings, "drawings_partial",
            "KiCad did not write one complete drawing for each sheet.");
    }
    *length = cp_kicad_drawing_settle(c->text, *length);
    return true;
}

static bool hex_digit(char c, unsigned *value)
{
    if (c >= '0' && c <= '9') {
        *value = (unsigned)(c - '0');
    } else if (c >= 'A' && c <= 'F') {
        *value = (unsigned)(c - 'A') + 10U;
    } else if (c >= 'a' && c <= 'f') {
        *value = (unsigned)(c - 'a') + 10U;
    } else {
        return false;
    }
    return true;
}

/* Black, white and each grey have three equal parts. */
static bool is_grey(const char *colour)
{
    unsigned digits[6] = {0U};
    for (size_t i = 0U; i < 6U; ++i) {
        if (!hex_digit(colour[i], &digits[i])) {
            return false;
        }
    }
    return (bool)(digits[0] == digits[2] && digits[2] == digits[4]
                  && digits[1] == digits[3] && digits[3] == digits[5]);
}

static bool all_grey(const char *text, size_t length, const char *mark)
{
    const char *found = strstr(text, mark);
    while (found != NULL) {
        const size_t at = (size_t)(found - text) + strlen(mark);
        if (at + 6U > length || !is_grey(&text[at])) {
            return false;
        }
        found = strstr(&text[at], mark);
    }
    return true;
}

bool cp_drawings_is_monochrome(const char *text, size_t length)
{
    static const char *const marks[] = {"fill:#", "stroke:#"};
    if (strstr(text, "<image") != NULL) {
        return false;
    }
    bool good = true;
    for (size_t i = 0U; i < sizeof marks / sizeof marks[0]; ++i) {
        good = (bool)(good && all_grey(text, length, marks[i]));
    }
    return good;
}

/* The names of two sheets can give one file, also when only the case of a
 * letter is different, because some systems do not see the case. KiCad writes the drawing of
 * the second sheet over the first one then. */
static char lower_letter(char c)
{
    const char letter = file_letter(c);
    return (char)(letter >= 'A' && letter <= 'Z' ? letter - 'A' + 'a'
                                                 : letter);
}

static bool same_drawing(const char *left, const char *right) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (left[i] != '\0' && lower_letter(left[i]) == lower_letter(right[i])) {
        i++;
    }
    return (bool)(left[i] == '\0' && right[i] == '\0');
}

static bool shares_drawing(const CpDrawings *r, size_t instance)
{
    const char *own = cp_drawings_word(r, r->instances[instance].place);
    for (size_t i = 0U; i < r->instance_count; ++i) {
        if (i != instance
            && same_drawing(own, cp_drawings_word(r, r->instances[i].place))) {
            return true;
        }
    }
    return false;
}

bool cp_drawings_draw(CpDrawings *drawings)
{
    CpCheck *c = &drawings->check;
    drawings->drawn = 0U;
    drawings->drawn_monochrome = true;
    for (size_t i = 0U; i < drawings->instance_count; ++i) {
        drawings->instances[i].drawn = false;
        drawings->instances[i].monochrome = false;
    }
    if (!cp_kicad_draw_review(&c->kicad, c->sides[0].schematic, folder,
                              &c->error)) {
        return false;
    }
    bool good = true;
    for (size_t i = 0U; i < drawings->instance_count; ++i) {
        CpRvInstance *instance = &drawings->instances[i];
        size_t length = 0U;
        /* KiCad draws an empty page for a sheet without a file. The broken
         * link is an error already. */
        if (drawings->files[instance->file].missing) {
            continue;
        }
        if (shares_drawing(drawings, i)) {
            good = refuse(drawings, "drawing_name_shared",
                "KiCad writes one file for two sheets, because their names are too similar. Copperline cannot show which one is drawn.");
            continue;
        }
        if (!cp_drawings_read_drawing(drawings, i, &length)) {
            good = false;
            continue;
        }
        instance->monochrome = cp_drawings_is_monochrome(c->text, length);
        drawings->drawn_monochrome = (bool)(drawings->drawn_monochrome
                                            && instance->monochrome);
        cp_symbol_hash(c->text, length, instance->hash);
        instance->drawn = true;
        drawings->drawn++;
    }
    return good;
}

/* The draft mark is in the top margin and the digest is in the bottom one. */
void cp_drawings_drawing(const CpDrawings *drawings, size_t instance,
                         const char *text, size_t length, CpSink *sink)
{
    static const char tail[] = "</svg>";
    const CpRvFile *file = &drawings->files[drawings->instances[instance].file];
    size_t end = length;
    while (end >= sizeof tail - 1U
           && strncmp(&text[end - (sizeof tail - 1U)], tail, sizeof tail - 1U)
               != 0) {
        end--;
    }
    end = end >= sizeof tail - 1U ? end - (sizeof tail - 1U) : length;
    char bottom[24];
    CpText number;
    cp_text_init(&number, bottom, sizeof bottom);
    cp_text_uint(&number, (unsigned long long)(file->height / 1000000));
    cp_sink_bytes(sink, text, end);
    cp_sink_text(sink, "<g id=\"copperline-draft\" font-family=\"sans-serif\" "
                       "font-size=\"3\" fill=\"#000000\">\n"
                       "<text x=\"12\" y=\"7\">DRAFT, NOT APPROVED</text>\n"
                       "<text x=\"12\" y=\"");
    cp_sink_text(sink, bottom);
    cp_sink_text(sink, "\" dy=\"-4\">Copperline review of ");
    cp_sink_text(sink, drawings->digest);
    cp_sink_text(sink, "</text>\n</g>\n</svg>\n");
}
