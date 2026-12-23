/* The layout change of one existing sheet, without files: the places in the
 * text, the blocks, the space in a block, the page and the comparison. The
 * working directory is the repository root. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "schem_harness.h"
#include "../src/relayout.h"
#include "../src/schem_layout_parts.h"
#include "../src/text.h"

enum { SHEET_CAP = 524288, MM = 1000000, GRID = 1270000 };

typedef struct {
    int failures;
    int checks;
} TestState;

/* A sheet that the test writes, and the changed sheet. */
typedef struct {
    char data[SHEET_CAP];
    size_t length;
} Sheet;

static CpRelayout run;
static CpContext context;
static Sheet source;
static Sheet result;
static Sheet again;
static unsigned next_uuid;

static void check_cond(TestState *state, bool condition, const char *label)
{
    state->checks++;
    if (!condition) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s (%s %s)\n", label,
                      run.error.error.reason, run.error.subject);
    }
}

static void check_reason(TestState *state, const char *expected,
                         const char *label)
{
    state->checks++;
    if (strcmp(run.error.error.reason, expected) != 0) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s: %s, expected %s (%s)\n", label,
                      run.error.error.reason, expected, run.error.subject);
    }
}

/* Writer */

static void add(const char *text)
{
    const size_t length = strlen(text);
    if (source.length + length < sizeof source.data) {
        (void)memcpy(&source.data[source.length], text, length + 1U);
        source.length += length;
    }
}

/* A place in grid steps, as KiCad writes it. */
static const char *at(int x, int y, int angle)
{
    static char text[96];
    (void)snprintf(text, sizeof text, "(at %d.%02d %d.%02d %d)", x * 127 / 100,
                   x * 127 % 100, y * 127 / 100, y * 127 % 100, angle);
    return text;
}

static const char *uuid(void)
{
    static char text[64];
    next_uuid++;
    (void)snprintf(text, sizeof text,
                   "(uuid \"00000000-0000-4000-8000-%012u\")", next_uuid);
    return text;
}

/* A resistor with two pins, a device with four pins and a power input, and a
 * definition without graphics. */
static void begin(const char *paper)
{
    source.length = 0U;
    next_uuid = 0U;
    add("(kicad_sch (version 20260306) (generator \"eeschema\") ");
    add(uuid());
    add(paper);
    add(" (lib_symbols (symbol \"T:R\" (property \"Reference\" \"R\" (at 0 0 0))"
        " (symbol \"R_0_1\" (rectangle (start -1.016 -2.54) (end 1.016 2.54)))"
        " (symbol \"R_1_1\" (pin passive line (at 0 3.81 270) (length 1.27)"
        " (name \"\") (number \"1\")) (pin passive line (at 0 -3.81 90)"
        " (length 1.27) (name \"\") (number \"2\"))))");
    add(" (symbol \"T:U\" (property \"Reference\" \"U\" (at 0 0 0))"
        " (symbol \"U_1_1\" (rectangle (start -5.08 5.08) (end 5.08 -5.08))"
        " (pin input line (at -7.62 2.54 0) (length 2.54) (name \"A\") (number \"1\"))"
        " (pin input line (at -7.62 -2.54 0) (length 2.54) (name \"B\") (number \"2\"))"
        " (pin output line (at 7.62 2.54 180) (length 2.54) (name \"Y\") (number \"3\"))"
        " (pin power_in line (at 7.62 -2.54 180) (length 2.54) (name \"V\") (number \"4\")))))");
}

static void finish(void)
{
    add(" (sheet_instances (path \"/\" (page \"1\"))) (embedded_fonts no))\n");
}

/* The fields are at the right of the body. */
static void symbol(const char *kind, const char *reference, const char *value, // NOLINT(bugprone-easily-swappable-parameters)
                   int x, int y)
{
    char text[512];
    const int side = kind[0] == 'U' ? -4 : 1;
    const int up = kind[0] == 'U' ? -6 : -1;
    (void)snprintf(text, sizeof text, " (symbol (lib_id \"T:%s\") ", kind);
    add(text);
    add(at(x, y, 0));
    add(" (unit 1) (body_style 1) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) ");
    add(uuid());
    (void)snprintf(text, sizeof text, " (property \"Reference\" \"%s\" ",
                   reference);
    add(text);
    add(at(x + side, y + up, 0));
    add(" (effects (font (size 1.27 1.27)) (justify left)))");
    (void)snprintf(text, sizeof text, " (property \"Value\" \"%s\" ", value);
    add(text);
    add(at(x + side, y + up + 2, 0));
    add(kind[0] == 'U' ? " (hide yes)" : "");
    add(" (effects (font (size 1.27 1.27)) (justify left)))");
    (void)snprintf(text, sizeof text,
        " (instances (project \"t\" (path \"/00000000-0000-4000-8000-000000000001\""
        " (reference \"%s\") (unit 1)))))", reference);
    add(text);
}

static void wire(int x1, int y1, int x2, int y2)
{
    char text[256];
    (void)snprintf(text, sizeof text,
        " (wire (pts (xy %d.%02d %d.%02d) (xy %d.%02d %d.%02d)) ",
        x1 * 127 / 100, x1 * 127 % 100, y1 * 127 / 100, y1 * 127 % 100,
        x2 * 127 / 100, x2 * 127 % 100, y2 * 127 / 100, y2 * 127 % 100);
    add(text);
    add(uuid());
    add(")");
}

static void label(const char *name, int x, int y, int angle)
{
    char text[256];
    (void)snprintf(text, sizeof text, " (label \"%s\" ", name);
    add(text);
    add(at(x, y, angle));
    add(" (effects (font (size 1.27 1.27)) (justify ");
    add(angle >= 180 ? "right bottom)) " : "left bottom)) ");
    add(uuid());
    add(")");
}

static void mark(const char *word, int x, int y)
{
    char text[128];
    (void)snprintf(text, sizeof text, " (%s (at %d.%02d %d.%02d) ", word,
                   x * 127 / 100, x * 127 % 100, y * 127 / 100, y * 127 % 100);
    add(text);
    add(uuid());
    add(")");
}

static void note(const char *words, int x, int y)
{
    char text[256];
    (void)snprintf(text, sizeof text, " (text \"%s\" (exclude_from_sim no) ",
                   words);
    add(text);
    add(at(x, y, 0));
    add(" (effects (font (size 1.27 1.27)) (justify left top)) ");
    add(uuid());
    add(")");
}

/* Steps */

static bool give(void *from, const char *name, char *text, size_t cap,
                 size_t *length)
{
    const Sheet *sheet = from;
    (void)name;
    if (sheet->length >= cap) {
        return false;
    }
    (void)memcpy(text, sheet->data, sheet->length + 1U);
    *length = sheet->length;
    return true;
}

static bool keep(void *to, const char *data, size_t length)
{
    Sheet *sheet = to;
    if (sheet->length + length >= sizeof sheet->data) {
        return false;
    }
    (void)memcpy(&sheet->data[sheet->length], data, length);
    sheet->length += length;
    sheet->data[sheet->length] = '\0';
    return true;
}

static bool load(Sheet *sheet)
{
    const CpReadSource reader = {give, sheet};
    (void)memset(&run.error, 0, sizeof run.error);
    run.context = &context;
    (void)cp_copy(context.project_name, sizeof context.project_name, "t");
    (void)cp_copy(run.sheet, sizeof run.sheet, "t.kicad_sch");
    if (!cp_relayout_read(&run, &reader, &run.before)
        || !cp_move_map_read(&run.map, sheet->data, sheet->length, run.sheet,
                             &run.error)) {
        return false;
    }
    run.blocks.project = &run.project;
    run.blocks.file = &run.project.files[0];
    run.blocks.map = &run.map;
    run.blocks.error = &run.error;
    return cp_blocks_find(&run.blocks);
}

static bool change(void)
{
    return (bool)(cp_blocks_space(&run.blocks) && cp_blocks_place(&run.blocks)
                  && cp_blocks_check(&run.blocks));
}

/* Write the changed sheet, and compare it with the source. */
static bool prove(const Sheet *from, Sheet *to)
{
    const CpReadSource reader = {give, to};
    to->length = 0U;
    return (bool)(cp_relayout_splice(&run.map, from->data, from->length, keep,
                                     to)
                  && cp_relayout_read(&run, &reader, &run.after)
                  && cp_relayout_compare(&run));
}

static bool relayout(void)
{
    return (bool)(load(&source) && change() && prove(&source, &result));
}

/* A second change moves nothing. */
static bool settled(void)
{
    return (bool)(load(&result) && change() && prove(&result, &again)
                  && result.length == again.length
                  && memcmp(result.data, again.data, result.length) == 0);
}

static const CpMoveElement *element(const char *name)
{
    for (size_t i = 0U; i < run.map.element_count; ++i) {
        if (strcmp(cp_block_name(&run.blocks, i), name) == 0) {
            return &run.map.elements[i];
        }
    }
    return NULL;
}

static CpMovePoint place(const char *name)
{
    const CpMoveElement *e = element(name);
    const CpMovePoint none = {-1, -1};
    const CpMovePoint now = {e == NULL ? 0 : e->at[0].x + e->shift[0].x,
                             e == NULL ? 0 : e->at[0].y + e->shift[0].y};
    return e == NULL ? none : now;
}

/* Tests */

/* A resistor with a label at both pins. */
static void divider(const char *reference, const char *value, int x, int y) // NOLINT(bugprone-easily-swappable-parameters)
{
    char name[64];
    symbol("R", reference, value, x, y);
    wire(x, y - 3, x, y - 5);
    wire(x, y + 5, x, y + 3);
    (void)snprintf(name, sizeof name, "%s_A", reference);
    label(name, x, y - 5, 0);
    (void)snprintf(name, sizeof name, "%s_B", reference);
    label(name, x, y + 5, 0);
}

/* The text is less than 20 mm above the place of the part. */
static bool directly_above(const CpMoveElement *text, const CpMoveElement *part)
{
    const int64_t x = part->at[0].x + part->shift[0].x - text->at[0].x
        - text->shift[0].x;
    const int64_t y = part->at[0].y + part->shift[0].y - text->at[0].y
        - text->shift[0].y;
    return (bool)(x > -10 * (int64_t)MM && x < 10 * (int64_t)MM && y > 0
                  && y < 20 * (int64_t)MM);
}

static void test_blocks(TestState *state)
{
    begin(" (paper \"A4\")");
    divider("R2", "10k", 78, 100);
    divider("R1", "10k", 60, 100);
    symbol("U", "U1", "Device", 100, 60);
    wire(94, 58, 90, 58);
    mark("no_connect", 94, 62);
    note("Title", 20, 14);
    note("Filter", 58, 88);
    note("A note", 150, 100);
    finish();
    check_cond(state, relayout(), "blocks: change");
    check_cond(state, run.blocks.block_count == 3U, "blocks: three blocks");
    check_cond(state, place("R1").x < place("R2").x
               && place("R1").y == place("R2").y,
               "blocks: equal blocks are in one row in the order of their names");
    const CpMoveElement *first = element("R1");
    size_t headings = 0U;
    size_t fixed = 0U;
    for (size_t i = 0U; i < run.map.element_count; ++i) {
        const CpMoveElement *e = &run.map.elements[i];
        if (e->kind == CP_MOVE_TEXT) {
            headings += run.blocks.heading[i] && first != NULL
                && directly_above(e, first) ? 1U : 0U;
            fixed += e->shift[0].x == 0 && e->shift[0].y == 0 ? 1U : 0U;
        }
    }
    check_cond(state, headings == 1U && fixed == 2U,
               "blocks: only the heading moves with its block");
    check_cond(state, settled(), "blocks: a second change is equal");
}

/* The text of the sheet with these words. */
static CpMovePoint heading_place(const char *words)
{
    CpMovePoint found = {-1, -1};
    char start[96];
    (void)snprintf(start, sizeof start, "(text \"%s\"", words);
    const char *text = strstr(result.data, start);
    double x = 0.0;
    double y = 0.0;
    text = text == NULL ? NULL : strstr(text, "(at ");
    if (text != NULL && sscanf(text, "(at %lf %lf", &x, &y) == 2) { // NOLINT(cert-err34-c)
        found.x = (int64_t)(x * MM + 0.5);
        found.y = (int64_t)(y * MM + 0.5);
    }
    return found;
}

/* Two groups with headings, and values of different widths. Each heading stays
 * above all blocks of its group, and equal channels are at equal distances. */
static void test_groups(TestState *state)
{
    begin(" (paper \"A3\")");
    note("Low side", 30, 40);
    divider("R4", "10k", 32, 52);
    divider("R9", "10k", 52, 52);
    divider("R7", "100k 0.1% 25ppm", 72, 52);
    divider("R5", "10k", 102, 52);
    note("High side", 130, 40);
    divider("R1", "10k", 132, 52);
    divider("R8", "4.7k", 146, 52);
    divider("R2", "10k", 32, 100);
    symbol("U", "U1", "Device", 180, 120);
    finish();
    check_cond(state, relayout(), "groups: change");
    const CpMovePoint low = heading_place("Low side");
    const CpMovePoint high = heading_place("High side");
    const CpMovePoint parts[] = {place("R4"), place("R5"), place("R7"),
                                 place("R9")};
    check_cond(state, high.x < place("R1").x && high.y < place("R1").y
               && place("R1").x < place("R8").x
               && place("R1").y == place("R8").y,
               "groups: the high side has its two channels");
    check_cond(state, low.y < parts[0].y && low.x < parts[0].x
               && (place("R1").x < low.x || place("R1").y < low.y),
               "groups: the low side comes after the high side");
    const int64_t pitch = parts[1].x - parts[0].x;
    check_cond(state, pitch > 0 && parts[2].x - parts[1].x == pitch
               && parts[3].x - parts[2].x == pitch
               && parts[0].y == parts[3].y,
               "groups: equal channels are at equal distances");
    check_cond(state, place("R2").y > parts[0].y
               || place("R2").x > parts[3].x || place("R2").x < low.x,
               "groups: a distant part is not below a heading");
    check_cond(state, settled(), "groups: a second change is equal");
}

/* A note above one part stays with this part, also when the names give another
 * order. A part at the left of the note is not in the group. */
static void test_note(TestState *state)
{
    begin(" (paper \"A4\")");
    divider("R1", "10k", 84, 60);
    divider("R2", "10k", 40, 60);
    divider("R3", "10k", 65, 60);
    note("Trim", 64, 48);
    finish();
    check_cond(state, relayout(), "note: change");
    const CpMovePoint trim = heading_place("Trim");
    const CpMovePoint part = place("R3");
    check_cond(state, part.x > trim.x && part.x - trim.x < 8 * (int64_t)MM
               && part.y > trim.y && part.x < place("R1").x,
               "note: it stays above R3");
    check_cond(state, settled(), "note: a second change is equal");
}

/* The names give the order of the ports, not the identifiers. */
static void test_ports(TestState *state)
{
    static const char *const names[] = {"IN10", "VREF", "IN2", "GND"};
    begin(" (paper \"A4\")");
    for (int i = 0; i < 4; ++i) {
        wire(40, 40 + i * 12, 46, 40 + i * 12);
        label(names[i], 46, 40 + i * 12, 0);
    }
    finish();
    check_cond(state, relayout(), "ports: change");
    check_cond(state, place("GND").x < place("IN2").x
               && place("IN2").x < place("IN10").x
               && place("IN10").x < place("VREF").x, "ports: order");
    const int64_t pitch = place("IN2").x - place("GND").x;
    check_cond(state, place("VREF").x - place("IN10").x == pitch,
               "ports: equal distances");
    check_cond(state, settled(), "ports: a second change is equal");
}

/* No block gets directly below a text that is not a heading. */
static void test_free_text(TestState *state)
{
    begin(" (paper \"A4\")");
    note("A free note", 12, 26);
    divider("R1", "10k", 100, 100);
    divider("R2", "10k", 130, 100);
    finish();
    check_cond(state, relayout(), "free text: change");
    const CpMovePoint words = heading_place("A free note");
    check_cond(state, words.x == 15240000 && words.y == 33020000,
               "free text: it stays");
    check_cond(state, place("R1").x > words.x + 14 * (int64_t)MM
               || place("R1").y > words.y + 20 * (int64_t)MM,
               "free text: no block is directly below");
    check_cond(state, settled(), "free text: a second change is equal");
}

/* The block below each text, by its name. */
enum { MAX_NOTES = 32, NOTE_NAME = 32 };

static size_t list_owners(char names[MAX_NOTES][NOTE_NAME])
{
    size_t count = 0U;
    for (size_t i = 0U; i < run.map.element_count; ++i) {
        if (run.map.elements[i].kind == CP_MOVE_TEXT
            && count < (size_t)MAX_NOTES) {
            const bool owned = run.blocks.heading[i];
            const char *name = "";
            for (size_t k = 0U; k < run.map.element_count && owned; ++k) {
                if (run.map.elements[k].kind == CP_MOVE_SYMBOL
                    && run.blocks.block[k] == run.blocks.block[i]) {
                    name = cp_block_name(&run.blocks, k);
                }
            }
            (void)snprintf(names[count], NOTE_NAME, "%s", name);
            count++;
        }
    }
    return count;
}

/* Each text is above the same block before and after the change. */
static void check_owners(TestState *state, const char *name)
{
    static char before[MAX_NOTES][NOTE_NAME];
    static char after[MAX_NOTES][NOTE_NAME];
    char text[96];
    check_cond(state, load(&source), name);
    const size_t count = list_owners(before);
    (void)snprintf(text, sizeof text, "%s: change", name);
    check_cond(state, relayout(), text);
    (void)snprintf(text, sizeof text, "%s: each text is above its block", name);
    bool same = (bool)(load(&result) && list_owners(after) == count);
    for (size_t i = 0U; i < count && same; ++i) {
        same = (bool)(strcmp(before[i], after[i]) == 0);
    }
    check_cond(state, same, text);
    (void)snprintf(text, sizeof text, "%s: a second change is equal", name);
    check_cond(state, settled(), text);
}

/* A device of the group is much higher than the part below the note. */
static void test_heights(TestState *state)
{
    static const char *const notes[] = {"Note", "A note with many characters"};
    for (size_t i = 0U; i < 2U; ++i) {
        begin(" (paper \"A3\")");
        note(notes[i], 40, 40);
        symbol("R", "R1", "10k", 42, 50);
        wire(42, 47, 42, 45);
        symbol("U", "U1", "Device", 66, 60);
        wire(60, 58, 60, 43);
        finish();
        check_owners(state, notes[i]);
        const CpMovePoint words = heading_place(notes[i]);
        check_cond(state, place("R1").x - words.x < 10 * (int64_t)MM
                   && place("U1").x > place("R1").x, "heights: R1 is first");
    }
}

/* Two texts above one part: side by side, and one above the other. */
static void test_two_texts(TestState *state)
{
    begin(" (paper \"A4\")");
    note("Channel", 36, 40);
    note("Note about R1", 46, 40);
    divider("R1", "10k", 42, 50);
    divider("R2", "10k", 60, 50);
    finish();
    check_owners(state, "texts side by side");
    begin(" (paper \"A4\")");
    note("Title", 42, 37);
    note("Line two", 42, 42);
    divider("R1", "10k", 42, 52);
    divider("R2", "10k", 60, 52);
    finish();
    check_owners(state, "texts in two lines");
    begin(" (paper \"A3\")");
    note("Gain is 10", 75, 46);
    symbol("U", "U1", "Device", 60, 60);
    wire(66, 58, 72, 58);
    label("OUTPUT", 72, 58, 0);
    divider("R5", "10k", 94, 58);
    divider("R6", "10k", 110, 58);
    finish();
    check_owners(state, "text over the right half");
    begin(" (paper \"A3\")");
    note("A long note that starts at the left", 30, 46);
    divider("R4", "10k", 50, 58);
    divider("R5", "10k", 66, 58);
    note("Next", 96, 46);
    divider("R6", "10k", 98, 58);
    finish();
    check_owners(state, "text from the left");
}

/* Two wide groups in two rows, and a narrow one that has space next to the
 * first. It goes to the second row, because its heading comes later. */
static void test_rows(TestState *state)
{
    static const int counts[] = {9, 11, 2};
    char name[16];
    int number = 1;
    begin(" (paper \"A4\")");
    for (int k = 0; k < 3; ++k) {
        (void)snprintf(name, sizeof name, "Group %d", k + 1);
        note(name, 12, 26 + k * 28);
        for (int i = 0; i < counts[k]; ++i) {
            (void)snprintf(name, sizeof name, "R%d", number);
            number++;
            divider(name, "10k", 14 + i * 15, 37 + k * 28);
        }
    }
    finish();
    check_owners(state, "rows");
    check_cond(state, heading_place("Group 1").y < heading_place("Group 2").y
               && heading_place("Group 2").y == heading_place("Group 3").y,
               "rows: no group is in the space of an earlier row");
}

/* A row has a low group and then a high one. The next row starts below the high
 * one, also at the place below the low one. */
static void test_high_row(TestState *state)
{
    begin(" (paper \"A4\")");
    note("Low", 12, 26);
    for (int i = 0; i < 5; ++i) {
        char name[16];
        (void)snprintf(name, sizeof name, "R%d", i + 1);
        divider(name, "10k", 14 + i * 15, 37);
    }
    note("High", 110, 26);
    wire(112, 42, 112, 70);
    for (int i = 0; i < 9; ++i) {
        char name[16];
        (void)snprintf(name, sizeof name, "R%d", i + 6);
        divider(name, "10k", i < 6 ? 112 + i * 15 : 14 + (i - 6) * 15,
                i < 6 ? 37 : 101);
    }
    note("Next", 12, 90);
    finish();
    check_owners(state, "high row");
    check_cond(state, heading_place("Low").y == heading_place("High").y
               && heading_place("Next").y
                   > place("R6").y + 38 * (int64_t)MM,
               "high row: the next row is below the high group");
}

/* The last parts of a lower group are below the heading of another group with
 * the same function. */
static void test_three_groups(TestState *state)
{
    char name[16];
    begin(" (paper \"A4\")");
    note("Input dividers", 20, 40);
    note("Output dividers", 110, 40);
    note("Amplifier", 20, 90);
    for (int i = 0; i < 8; ++i) {
        (void)snprintf(name, sizeof name, "R%d", i + 1);
        divider(name, "10k", (i < 4 ? 21 : 47) + i * 16, 51);
    }
    symbol("U", "U1", "Device", 30, 102);
    for (int i = 0; i < 6; ++i) {
        (void)snprintf(name, sizeof name, "R%d", i + 9);
        divider(name, "10k", 46 + i * 16, 101);
    }
    finish();
    check_owners(state, "three groups");
    const CpMovePoint words = heading_place("Amplifier");
    bool below = true;
    for (int i = 9; i <= 14; ++i) {
        (void)snprintf(name, sizeof name, "R%d", i);
        below = (bool)(below && place(name).y > words.y
                       && place(name).y == place("R9").y);
    }
    check_cond(state, below && place("R8").y < words.y,
               "three groups: the amplifier keeps its parts");
}

/* Equal parts on both sides of the zero line of the page. */
static void test_left_of_page(TestState *state)
{
    begin(" (paper \"A4\")");
    divider("R1", "10k", 0, 60);
    divider("R2", "10k", 18, 60);
    divider("R3", "100k 0.1% 25ppm", 36, 60);
    divider("R4", "10k", 60, 60);
    finish();
    check_cond(state, relayout(), "zero line: change");
    const int64_t pitch = place("R2").x - place("R1").x;
    check_cond(state, pitch > 0 && place("R3").x - place("R2").x == pitch
               && place("R4").x - place("R3").x == pitch,
               "zero line: distances");
    check_cond(state, settled(), "zero line: a second change is equal");
}

/* One of four equal channels is one grid step beside the full steps. */
static void test_odd_channel(TestState *state)
{
    for (int k = 0; k < 4; ++k) {
        const int right = k == 1 || k == 3 ? 1 : 0;
        const int down = k >= 2 ? 1 : 0;
        begin(" (paper \"A4\")");
        divider("R1", "10k", 40, 60);
        divider("R2", "10k", 58 + right, 60 + down);
        divider("R3", "10k", 76, 60);
        divider("R4", "10k", 94, 60);
        finish();
        check_cond(state, relayout(), "odd channel: change");
        const CpMovePoint at[] = {place("R1"), place("R2"), place("R3"),
                                  place("R4")};
        const int64_t pitch = at[1].x - at[0].x;
        check_cond(state, pitch > 0 && at[2].x - at[1].x == pitch
                   && at[3].x - at[2].x == pitch, "odd channel: distances");
        check_cond(state, at[0].y == at[1].y && at[1].y == at[2].y
                   && at[2].y == at[3].y, "odd channel: heights");
        check_cond(state, settled(), "odd channel: a second change is equal");
    }
}

static void test_many_headings(TestState *state)
{
    begin(" (paper \"A0\")");
    for (int i = 0; i < 260; ++i) {
        const int x = 20 + (i % 52) * 16;
        const int y = 30 + (i / 52) * 40;
        char name[16];
        (void)snprintf(name, sizeof name, "R%d", i + 1);
        divider(name, "1k", x, y);
        note("N", x, y - 12);
    }
    finish();
    check_cond(state, !relayout(), "headings: more than the limit");
    check_reason(state, "limit_exceeded", "headings: more than the limit");
}

/* The value covers the next resistor. The wire between them gets longer. */
static void test_space(TestState *state)
{
    begin(" (paper \"A4\")");
    symbol("R", "R1", "10k 0.1% 25ppm", 60, 100);
    symbol("R", "R2", "10k", 66, 100);
    wire(60, 97, 66, 97);
    wire(60, 103, 66, 103);
    finish();
    check_cond(state, relayout(), "space: change");
    check_cond(state, run.blocks.blocks[0].stretched, "space: stretched");
    const int64_t distance = place("R2").x - place("R1").x;
    check_cond(state, distance > 6 * (int64_t)GRID && distance % GRID == 0,
               "space: grid steps");
    check_cond(state, place("R2").y == place("R1").y, "space: one axis");
    check_cond(state, settled(), "space: a second change is equal");
    /* The label is between two pins of a device. The device is rigid. */
    begin(" (paper \"A4\")");
    symbol("U", "U1", "Device", 100, 60);
    symbol("R", "R1", "Long value of R1", 86, 61);
    wire(94, 58, 86, 58);
    wire(94, 62, 90, 62);
    wire(90, 62, 90, 64);
    wire(90, 64, 86, 64);
    finish();
    check_cond(state, relayout(), "space: next to a device");
    check_cond(state, settled(), "space: device, second change");
}

/* The area of a label, as KiCad 10.0.9 draws it: the justification gives the
 * direction, and the angle gives only the axis. */
static void test_labels(TestState *state)
{
    static const struct {
        int angle;
        const char *side;
        int x;
        int y;
    } cases[] = {{0, "left", 1, 0}, {180, "right", -1, 0}, {180, "left", 1, 0},
        {0, "right", -1, 0}, {90, "left", 0, -1}, {270, "right", 0, 1},
        {270, "left", 0, -1}, {90, "right", 0, 1}};
    static const char *const kinds[] = {"label", "hierarchical_label",
                                        "global_label"};
    for (size_t i = 0U; i < 24U; ++i) {
        const size_t k = i % 8U;
        char text[256];
        begin(" (paper \"A4\")");
        (void)snprintf(text, sizeof text,
            " (%s \"NAME\" (at 100 100 %d) (effects (font (size 1.27 1.27)) (justify %s)) (uuid \"a\"))",
            kinds[i / 8U], cases[k].angle, cases[k].side);
        add(text);
        finish();
        check_cond(state, load(&source) && run.blocks.area_count == 1U,
                   "labels: load");
        const CpSchemBox box = run.blocks.areas[0].box;
        const int64_t middle_x = (box.left + box.right) / 2 - 100 * (int64_t)MM;
        const int64_t middle_y = (box.top + box.bottom) / 2 - 100 * (int64_t)MM;
        (void)snprintf(text, sizeof text, "labels: %s %d %s", kinds[i / 8U],
                       cases[k].angle, cases[k].side);
        check_cond(state, cases[k].x == 0
                   || middle_x * cases[k].x > 2 * (int64_t)MM, text);
        check_cond(state, cases[k].y == 0
                   || middle_y * cases[k].y > 2 * (int64_t)MM, text);
    }
}

static void test_locks(TestState *state)
{
    begin(" (paper \"A4\")");
    divider("R1", "10k", 100, 100);
    divider("R2", "10k", 140, 100);
    finish();
    char id[CP_UUID_CAP];
    check_cond(state, load(&source), "locks: load");
    (void)cp_copy(id, sizeof id, run.map.elements[2].uuid);
    check_cond(state, cp_blocks_lock(&run.blocks, id) && change()
               && prove(&source, &result), "locks: change");
    const CpMoveElement *kept = element("R1");
    const CpMoveElement *moved = element("R2");
    check_cond(state, kept != NULL && kept->shift[0].x == 0
               && kept->shift[0].y == 0, "locks: R1 stays");
    check_cond(state, moved != NULL
               && (moved->shift[0].x != 0 || moved->shift[0].y != 0),
               "locks: R2 moves");
    check_cond(state, load(&source) && cp_blocks_lock(&run.blocks, id)
               && cp_blocks_lock(&run.blocks, run.map.elements[7].uuid)
               && !change(), "locks: all");
    check_reason(state, "nothing_to_move", "locks: all");
    /* Two elements with one identifier. */
    const char *const wanted = "000000000002\")";
    char *other = strstr(source.data, "000000000009\")");
    check_cond(state, other != NULL && strstr(source.data, wanted) != NULL,
               "locks: identifiers");
    if (other != NULL) {
        (void)memcpy(other, wanted, strlen(wanted));
    }
    check_cond(state, load(&source)
               && !cp_blocks_lock(&run.blocks,
                                  "00000000-0000-4000-8000-000000000002"),
               "locks: two elements");
    check_reason(state, "repeated_lock", "locks: two elements");
    check_cond(state, load(&source) && !cp_blocks_lock(&run.blocks, "x"),
               "locks: unknown");
    check_reason(state, "unknown_lock", "locks: unknown");
}

/* One group with this number of parts, and one part far from it. */
static void write_group(int count)
{
    begin(" (paper \"A1\")");
    note("Filter", 30, 40);
    for (int i = 0; i < count; ++i) {
        char name[32];
        (void)snprintf(name, sizeof name, "R%d", i + 1);
        divider(name, "10k", 32 + i * 20, 52);
    }
    divider("R90", "10k", 60, 200);
    finish();
}

static bool stays(const char *name)
{
    const CpMoveElement *e = element(name);
    return (bool)(e != NULL && e->shift[0].x == 0 && e->shift[0].y == 0
                  && e->shift[1].x == 0 && e->shift[1].y == 0);
}

/* Only the group of the named part gets a new place. */
static void test_only(TestState *state)
{
    write_group(3);
    check_cond(state, load(&source) && cp_blocks_only(&run.blocks, "R2")
               && change() && prove(&source, &result), "only: group");
    check_cond(state, stays("R90") && !stays("R1") && !stays("R3"),
               "only: the other part stays");
    check_cond(state, load(&source) && cp_blocks_only(&run.blocks, "R90")
               && change() && prove(&source, &result), "only: part");
    check_cond(state, !stays("R90") && stays("R1") && stays("R2")
               && stays("R3"), "only: the group stays");
    check_cond(state, load(&source) && !cp_blocks_only(&run.blocks, "R4"),
               "only: unknown part");
    check_reason(state, "unknown_reference", "only: unknown part");
    write_group(25);
    check_cond(state, load(&source) && cp_blocks_only(&run.blocks, "R25")
               && change() && prove(&source, &result), "only: 25 parts");
    check_cond(state, stays("R90"), "only: 25 parts and another one");
    write_group(26);
    check_cond(state, load(&source) && !cp_blocks_only(&run.blocks, "R1"),
               "only: 26 parts");
    check_reason(state, "block_too_large", "only: 26 parts");
    begin(" (paper \"A4\")");
    divider("R1", "10k", 40, 60);
    divider("R1", "10k", 100, 100);
    finish();
    check_cond(state, load(&source) && !cp_blocks_only(&run.blocks, "R1"),
               "only: two places");
    check_reason(state, "divided_part", "only: two places");
}

static void check_refused(TestState *state, const char *reason,
                          const char *name)
{
    finish();
    check_cond(state, !relayout(), name);
    check_reason(state, reason, name);
}

static void test_refusals(TestState *state)
{
    begin(" (paper \"A4\")");
    symbol("R", "R1", "10k", 60, 100);
    symbol("R", "R2", "10k", 60, 100);
    check_refused(state, "layout_overlap", "refusal: bodies at one place");
    begin(" (paper \"A4\")");
    wire(50, 50, 60, 50);
    wire(60, 50, 70, 50);
    wire(60, 40, 60, 50);
    wire(60, 50, 60, 60);
    mark("junction", 60, 50);
    check_refused(state, "layout_crossing", "refusal: four arms");
    begin(" (paper \"A4\")");
    wire(50, 50, 70, 50);
    wire(60, 40, 60, 60);
    mark("junction", 60, 50);
    check_refused(state, "layout_crossing", "refusal: junction on a crossing");
    begin(" (paper \"A0\")");
    add(" (wire (pts (xy 100 100) (xy 101 100)) (uuid \"a\"))");
    add(" (wire (pts (xy 100 100) (xy 100 120)) (uuid \"b\"))");
    add(" (wire (pts (xy 100 120) (xy 100.5 120)) (uuid \"c\"))");
    add(" (wire (pts (xy 100.5 120) (xy 100.5 90)) (uuid \"d\"))");
    check_refused(state, "layout_crossing", "refusal: crossing at a wire end");
    begin(" (paper \"A4\")");
    for (int i = 0; i < 40; ++i) {
        char name[16];
        (void)snprintf(name, sizeof name, "R%d", i + 1);
        divider(name, "A value of forty characters in one field", 20 + i, 60);
    }
    check_refused(state, "layout_page_full", "refusal: full page");
    begin(" (paper \"A5\")");
    divider("R1", "10k", 60, 60);
    check_refused(state, "unsupported_paper", "refusal: other paper");
    begin(" (paper \"A4\" portrait)");
    divider("R1", "10k", 60, 60);
    check_refused(state, "unsupported_paper", "refusal: portrait");
    begin(" (paper \"A4\")");
    note("Only a text", 60, 60);
    check_refused(state, "nothing_to_move", "refusal: no block");
}

/* A wire crosses another one of its block, with something else less than one
 * grid step away. The last case has nothing there and is clear. */
static void test_crossings(TestState *state)
{
    static const char *const names[] = {"label", "no-connect mark", "junction",
                                        "clear"};
    for (int k = 0; k < 4; ++k) {
        begin(" (paper \"A4\")");
        divider("R1", "10k", 100, 60);
        wire(40, 60, 60, 60);
        wire(60, 60, 60, 70);
        wire(60, 70, 50, 70);
        wire(50, 50, 50, 70);
        label("A", 40, 60, 180);
        label("B", 50, 50, 0);
        if (k == 0) {
            label("A", 50, 60, 0);
        } else if (k == 1) {
            add(" (no_connect (at 63.5 76.835) ");
            add(uuid());
            add(")");
        } else if (k == 2) {
            add(" (junction (at 62.865 76.2) (diameter 0) (color 0 0 0 0) ");
            add(uuid());
            add(")");
            add(" (wire (pts (xy 62.865 76.2) (xy 62.865 88.9)) ");
            add(uuid());
            add(")");
        }
        if (k < 3) {
            check_refused(state, "layout_crossing", names[k]);
        } else {
            finish();
            check_cond(state, relayout(), names[k]);
        }
    }
}

static void test_objects(TestState *state)
{
    static const char *const objects[] = {"polyline", "rectangle", "arc",
        "circle", "bezier", "image", "table", "text_box", "unknown_word"};
    for (size_t i = 0U; i < sizeof objects / sizeof objects[0]; ++i) {
        char text[64];
        begin(" (paper \"A4\")");
        divider("R1", "10k", 60, 60);
        (void)snprintf(text, sizeof text, " (%s (uuid \"x\"))", objects[i]);
        add(text);
        check_refused(state, "unsupported_object", objects[i]);
    }
    begin(" (paper \"A4\")");
    divider("R1", "10k", 60, 60);
    add(" (text \"Turned\" (at 10 10 45) (effects (font (size 1.27 1.27))) (uuid \"x\"))");
    check_refused(state, "unsupported_object", "text at 45 degrees");
    begin(" (paper \"A4\")");
    divider("R1", "10k", 60, 60);
    add(" (text \"");
    add(cp_layout_overview_legend);
    add("\" (at 10 10 0) (effects (font (size 1.27 1.27))) (uuid \"x\"))");
    check_refused(state, "generated_overview", "generated overview");
    begin(" (paper \"A4\")");
    divider("R1", "10k", 60, 60);
    add(" (symbol (lib_id \"T:R\") (unit 1) (uuid \"x\"))");
    check_refused(state, "sheet_malformed", "symbol without a place");
}

/* The comparison finds a defect in the copy. */
static void test_compare(TestState *state)
{
    static const struct {
        const char *from;
        const char *to;
        const char *subject;
    } edits[] = {
        {"(label \"R1_A\"", "(label \"R2_A\"", "nets"},
        {"(property \"Value\" \"10k\"", "(property \"Value\" \"11k\"", "symbols"},
        {"(dnp no)", "(dnp yes)", "symbols"},
        {"(label \"R1_A\"", "(label \"R9_A\"", "names"},
        {"8000-000000000003", "8000-000000000999", "identifiers"}};
    begin(" (paper \"A4\")");
    divider("R1", "10k", 100, 100);
    divider("R2", "22k", 140, 100);
    finish();
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        const CpReadSource reader = {give, &result};
        check_cond(state, relayout(), "compare: change");
        check_cond(state, harness_edit(result.data, sizeof result.data,
                                       edits[i].from, edits[i].to),
                   "compare: edit");
        result.length = strlen(result.data);
        check_cond(state, cp_relayout_read(&run, &reader, &run.after)
                   && !cp_relayout_compare(&run), edits[i].subject);
        check_reason(state, "readback_mismatch", edits[i].subject);
        check_cond(state, strcmp(run.error.subject, edits[i].subject) == 0,
                   edits[i].subject);
    }
    check_cond(state, relayout(), "compare: places");
    const CpReadSource unchanged = {give, &source};
    check_cond(state, cp_relayout_read(&run, &unchanged, &run.after)
               && !cp_relayout_compare(&run), "compare: old places");
}

/* Each damaged text gives a result and no fault. */
static void test_damage(TestState *state)
{
    begin(" (paper \"A4\")");
    divider("R1", "10k", 60, 60);
    note("A note", 80, 60);
    finish();
    const size_t length = source.length;
    size_t accepted = 0U;
    for (size_t i = 0U; i + 2U < length; ++i) {
        (void)memset(&run.error, 0, sizeof run.error);
        accepted += cp_move_map_read(&run.map, source.data, i, "t.kicad_sch",
                                     &run.error) ? 1U : 0U;
    }
    check_cond(state, accepted == 0U, "damage: a cut text is a refusal");
    for (size_t i = 0U; i < length; ++i) {
        const char before = source.data[i];
        source.data[i] = ')';
        (void)memset(&run.error, 0, sizeof run.error);
        const bool good = cp_move_map_read(&run.map, source.data, length,
                                           "t.kicad_sch", &run.error);
        source.data[i] = before;
        if (good == (run.error.error.status != CP_STATUS_OK)) {
            check_cond(state, false, "damage: a refusal has a reason");
        }
    }
}

/* Random ladders of resistors with long values. */
static unsigned next_random(unsigned *seed)
{
    *seed = *seed * 1103515245U + 12345U;
    return (*seed >> 16U) & 0x7FFFU;
}

static void ladder(unsigned *seed, unsigned *number, int top)
{
    static const char *const values[] = {"10k", "4.7k 1%", "22k 0.1% 25ppm",
                                         "A long value"};
    const unsigned count = 1U + next_random(seed) % 4U;
    int x = 20 + (int)(next_random(seed) % 20U);
    for (unsigned i = 0U; i < count; ++i) {
        const int next = x + 4 + (int)(next_random(seed) % 12U);
        char name[16];
        (void)snprintf(name, sizeof name, "%s%u",
                       next_random(seed) % 3U == 0U ? "C" : "R", *number);
        (*number)++;
        symbol("R", name, values[next_random(seed) % 4U], x, top);
        if (i + 1U < count) {
            wire(x, top - 3, next, top - 3);
        } else {
            wire(x, top - 5, x, top - 3);
            label("NET_WITH_A_NAME", x, top - 5,
                  next_random(seed) % 2U == 0U ? 0 : 180);
        }
        if (next_random(seed) % 3U == 0U) {
            mark("no_connect", x, top + 3);
        }
        x = next;
    }
}

static void test_random(TestState *state)
{
    enum { DESIGNS = 60 };
    size_t stretched = 0U;
    for (unsigned design = 0U; design < (unsigned)DESIGNS; ++design) {
        unsigned seed = design + 1U;
        unsigned number = 1U;
        begin(" (paper \"A3\")");
        for (int row = 0; row < 6; ++row) {
            ladder(&seed, &number, 40 + row * 14);
            if (next_random(&seed) % 3U == 0U) {
                note("Row", 30, 40 + row * 14 - 9);
            }
        }
        finish();
        char name[64];
        (void)snprintf(name, sizeof name, "random %u", design);
        check_cond(state, relayout(), name);
        for (size_t i = 0U; i < run.blocks.block_count; ++i) {
            stretched += run.blocks.blocks[i].stretched ? 1U : 0U;
        }
        check_cond(state, settled(), name);
    }
    check_cond(state, stretched > 10U, "random: some blocks need more space");
}

/* Groups in three columns, with blocks of different heights and widths at odd
 * and even grid steps. */
static void random_cell(unsigned *seed, unsigned *number, int x, int y) // NOLINT(bugprone-easily-swappable-parameters)
{
    static const char *const values[] = {"1k", "100k 0.1% 25ppm", "4.7k"};
    char name[32];
    if (next_random(seed) % 3U != 0U) {
        (void)snprintf(name, sizeof name, "%s %u",
                       next_random(seed) % 2U == 0U ? "Note" : "A longer note",
                       *number);
        note(name, x - (int)(next_random(seed) % 3U) * 4, y - 11);
        if (next_random(seed) % 3U == 0U) {
            note("Line", x + (int)(next_random(seed) % 5U), y - 14);
        }
        if (next_random(seed) % 4U == 0U) {
            note("More", x + 18 + (int)(next_random(seed) % 20U), y - 11);
        }
    }
    if (next_random(seed) % 6U == 0U) {
        wire(x + 1, y - 5, x + 1, y + 9);
        return;
    }
    const unsigned count = 1U + next_random(seed) % 4U;
    int at = x + 1;
    for (unsigned i = 0U; i < count; ++i) {
        const bool device = (bool)(next_random(seed) % 4U == 0U);
        const int odd = (int)(next_random(seed) % 2U);
        (void)snprintf(name, sizeof name, "%s%u", device ? "U"
                       : (next_random(seed) % 4U == 0U ? "C" : "R"), *number);
        (*number)++;
        if (device) {
            const int height = 4 + (int)(next_random(seed) % 12U);
            symbol("U", name, "Device", at + 8, y + height + 2);
            wire(at + 2, y + height, at + 2, y);
        } else {
            const int up = next_random(seed) % 4U == 0U ? 90 : 0;
            const char *const net = next_random(seed) % 2U == 0U ? "VERY_LONG"
                                                                 : "N";
            symbol("R", name, values[next_random(seed) % 3U], at, y + odd);
            wire(at, y + odd - 3, at, y + odd - 5);
            wire(at, y + odd + 5, at, y + odd + 3);
            label(net, at, y + odd - 5, up);
            label("LOW", at, y + odd + 5, 0);
        }
        at += device ? 22 : 18;
    }
}

static void test_groups_random(TestState *state)
{
    enum { DESIGNS = 60 };
    for (unsigned design = 0U; design < (unsigned)DESIGNS; ++design) {
        unsigned seed = design + 1000U;
        unsigned number = 1U;
        begin(" (paper \"A1\")");
        for (int cell = 0; cell < 9; ++cell) {
            random_cell(&seed, &number,
                        8 + (int)(design % 3U) * 10 + (cell % 3) * 110,
                        60 + (cell / 3) * 60
                            + (int)(next_random(&seed) % 6U));
        }
        finish();
        char name[64];
        (void)snprintf(name, sizeof name, "groups %u", design);
        check_owners(state, name);
    }
}

/* Each sheet of a generated project, also one with two instances. */
static bool give_stored(void *from, const char *name, char *text, size_t cap,
                        size_t *length)
{
    const HarnessFile *file = harness_file(name);
    const Sheet *changed = from;
    if (changed != NULL && strcmp(name, run.sheet) == 0) {
        return give(from, name, text, cap, length);
    }
    if (file == NULL || file->length >= cap) {
        return false;
    }
    (void)memcpy(text, &harness.store[file->start], file->length);
    text[file->length] = '\0';
    *length = file->length;
    return true;
}

static bool change_stored(const HarnessFile *file)
{
    const CpReadSource before = {give_stored, NULL};
    const CpReadSource after = {give_stored, &result};
    (void)memset(&run.error, 0, sizeof run.error);
    (void)cp_copy(run.sheet, sizeof run.sheet, file->name);
    if (!cp_relayout_read(&run, &before, &run.before)
        || !cp_move_map_read(&run.map, &harness.store[file->start],
                             file->length, file->name, &run.error)) {
        return false;
    }
    size_t index = 0U;
    while (index < run.project.file_count
           && strcmp(run.project.files[index].name, file->name) != 0) {
        index++;
    }
    run.blocks.file = &run.project.files[index];
    result.length = 0U;
    return (bool)(index < run.project.file_count
        && cp_blocks_find(&run.blocks) && change()
        && cp_relayout_splice(&run.map, &harness.store[file->start],
                              file->length, keep, &result)
        && cp_relayout_read(&run, &after, &run.after)
        && cp_relayout_compare(&run));
}

static void test_generated(TestState *state)
{
    static const char *const names[] = {"dual-switch", "dual-follower"};
    for (size_t i = 0U; i < 2U; ++i) {
        char plan[64];
        char circuit[64];
        (void)snprintf(plan, sizeof plan, "%s.plan.json", names[i]);
        (void)snprintf(circuit, sizeof circuit, "%s.json", names[i]);
        const bool ready = (bool)(harness_fixture(plan, circuit)
                                  && harness_run()[0] == '\0');
        check_cond(state, ready, names[i]);
        (void)cp_copy(context.project_name, sizeof context.project_name,
                      names[i]);
        size_t sheets = 0U;
        for (size_t k = 0U; k < harness.file_count && ready; ++k) {
            if (strstr(harness.files[k].name, ".kicad_sch") != NULL) {
                check_cond(state, change_stored(&harness.files[k]),
                           harness.files[k].name);
                sheets++;
            }
        }
        check_cond(state, sheets >= 2U, "generated: sheets");
    }
}

int main(void)
{
    TestState state = {0, 0};
    test_blocks(&state);
    test_groups(&state);
    test_note(&state);
    test_ports(&state);
    test_free_text(&state);
    test_many_headings(&state);
    test_heights(&state);
    test_two_texts(&state);
    test_three_groups(&state);
    test_rows(&state);
    test_high_row(&state);
    test_left_of_page(&state);
    test_odd_channel(&state);
    test_crossings(&state);
    test_groups_random(&state);
    test_space(&state);
    test_labels(&state);
    test_locks(&state);
    test_only(&state);
    test_refusals(&state);
    test_objects(&state);
    test_compare(&state);
    test_damage(&state);
    test_random(&state);
    test_generated(&state);
    if (state.failures != 0) {
        (void)fprintf(stderr, "%d of %d checks failed\n", state.failures,
                      state.checks);
        return 1;
    }
    (void)printf("PASS relayout: %d checks\n", state.checks);
    return 0;
}
