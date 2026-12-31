/* The drawing checks of a review, without KiCad: the reader of the sheets, the
 * links, the references, the contacts, the areas of the texts, the pin index
 * and the facts file. The argument is an empty directory for the test files. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "../src/drawings.h"
#include "../src/text.h"

enum { TEXT_CAP = 524288, LINE_CAP = 1024, WORDS = 8 };

typedef struct {
    const char *label;
    const char *body;
    /* The findings in the order of the rules, for example "near_miss 2". */
    const char *found;
} Case;

static int failures;
static int checks;
static const char *folder;
static CpContext context;
static CpDrawings drawings;
static char text[TEXT_CAP];
static size_t used;
static unsigned next_uuid;
static const char *paper = "A4";

static void check_text(const char *actual, const char *expected,
                       const char *label)
{
    checks++;
    if (strcmp(actual, expected) != 0) {
        failures++;
        (void)fprintf(stderr, "FAIL %s: \"%s\", expected \"%s\"\n", label,
                      actual, expected);
    }
}

static void check_count(size_t actual, size_t expected, const char *label)
{
    checks++;
    if (actual != expected) {
        failures++;
        (void)fprintf(stderr, "FAIL %s: %zu, expected %zu\n", label, actual,
                      expected);
    }
}

/* Sheet files. A body has one object on each line. The first letter is its
 * kind, and the places are in millimetres. */

static void put(const char *part)
{
    const size_t length = strlen(part);
    if (used + length < sizeof text) {
        (void)memcpy(&text[used], part, length + 1U);
        used += length;
    }
}

static void put_all(const char *const *parts)
{
    for (size_t i = 0U; parts[i] != NULL; ++i) {
        put(parts[i]);
    }
}

static void put_uuid(void)
{
    char id[64];
    next_uuid++;
    (void)snprintf(id, sizeof id, "(uuid \"u%u\")", next_uuid);
    put(id);
}

static const char effects[] =
    "(effects (font (size 1.27 1.27)) (justify left bottom))";

static void put_property(const char *name, const char *value, const char *x,
                         const char *y)
{
    put_all((const char *const[]){"(property \"", name, "\" \"", value,
        "\" (at ", x, " ", y, " 0) ", effects, ")", NULL});
}

/* R reference x y path: a resistor with the pins 1 above and 2 below. */
static void put_symbol(char words[WORDS][LINE_CAP])
{
    put_all((const char *const[]){"(symbol (lib_id \"T:R\") (at ", words[2],
        " ", words[3], " 0) (unit 1) (in_bom yes) (on_board yes) (dnp no) ",
        NULL});
    put_uuid();
    put_property("Reference", words[1], words[5], words[3]);
    put_all((const char *const[]){"(instances (project \"t\" (path \"",
        words[4], "\" (reference \"", words[1], "\") (unit 1)))))\n", NULL});
}

/* S name file x y: a child sheet of 20.32 mm x 20.32 mm. */
static void put_sheet(char words[WORDS][LINE_CAP])
{
    put_all((const char *const[]){"(sheet (at ", words[3], " ", words[4],
        ") (size 20.32 20.32) (uuid \"", words[1], "\")", NULL});
    put_property("Sheetname", words[1], words[3], words[4]);
    put_all((const char *const[]){"(property \"Sheetfile\" \"", words[2],
        "\" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))", NULL});
}

static void put_object(char words[WORDS][LINE_CAP])
{
    const char kind = words[0][0];
    if (kind == 'W' || kind == 'B') {
        put_all((const char *const[]){kind == 'W' ? "(wire" : "(bus",
            " (pts (xy ", words[1], " ", words[2], ") (xy ", words[3], " ",
            words[4], ")) (stroke (width 0) (type default)) ", NULL});
        put_uuid();
        put(")\n");
    } else if (kind == 'J' || kind == 'N') {
        put_all((const char *const[]){kind == 'J' ? "(junction" : "(no_connect",
            " (at ", words[1], " ", words[2], ") ", NULL});
        put_uuid();
        put(")\n");
    } else if (kind == 'L' || kind == 'P') {
        put_all((const char *const[]){kind == 'L' ? "(label \""
            : "(hierarchical_label \"", words[1], "\" (at ", words[2], " ",
            words[3], " 0) ", effects, NULL});
        put_uuid();
        put(")\n");
    } else if (kind == 'I') {
        put_all((const char *const[]){"(pin \"", words[1], "\" input (at ",
            words[2], " ", words[3], " 180) (effects (font (size 1.27 1.27)) (justify left)) ",
            NULL});
        put_uuid();
        put(")");
    } else if (kind == 'E') {
        put_all((const char *const[]){"(instances (project \"t\" (path \"",
            words[1], "\" (page \"", words[2], "\")))))\n", NULL});
    } else if (kind == 'Y') {
        put_all((const char *const[]){"(bus_entry (at ", words[1], " ",
            words[2], ") (size ", words[3], " ", words[4],
            ") (stroke (width 0) (type default)) ", NULL});
        put_uuid();
        put(")\n");
    } else if (kind == 'R') {
        put_symbol(words);
    } else if (kind == 'S') {
        put_sheet(words);
    }
}

/* T x y size text, or H x y page text with a link to a page. */
static void put_note(const char *line)
{
    char words[4][LINE_CAP];
    int start = 0;
    if (sscanf(line, "%1023s %1023s %1023s %1023s %n", words[0], words[1],
               words[2], words[3], &start) != 4) {
        failures++;
        return;
    }
    const bool link = line[0] == 'H';
    put_all((const char *const[]){"(text \"", &line[start],
        "\" (exclude_from_sim no) (at ", words[1], " ", words[2],
        " 0) (effects (font (size ", link ? "1.27" : words[3], " ",
        link ? "1.27" : words[3], ")) (justify left bottom)", NULL});
    if (link) {
        put_all((const char *const[]){" (href \"#", words[3], "\")", NULL});
    }
    put(") ");
    put_uuid();
    put(")\n");
}

static void put_line(const char *line)
{
    char words[WORDS][LINE_CAP];
    (void)memset(words, 0, sizeof words);
    /* X: the text of an object as it is in the file */
    if (line[0] == 'X') {
        put(&line[1]);
        put("\n");
        return;
    }
    if (line[0] == 'T' || line[0] == 'H') {
        put_note(line);
        return;
    }
    (void)sscanf(line, "%1023s %1023s %1023s %1023s %1023s %1023s", words[0],
                 words[1], words[2], words[3], words[4], words[5]);
    put_object(words);
}

static const char library[] =
    "(lib_symbols (symbol \"T:R\" (in_bom yes) (on_board yes)"
    " (property \"Reference\" \"R\" (at 2 0 0) (effects (font (size 1.27 1.27))))"
    " (symbol \"R_0_1\" (rectangle (start -1.016 -2.54) (end 1.016 2.54)"
    " (stroke (width 0) (type default)) (fill (type none))))"
    " (symbol \"R_1_1\""
    " (pin passive line (at 0 3.81 270) (length 1.27)"
    " (name \"\" (effects (font (size 1.27 1.27))))"
    " (number \"1\" (effects (font (size 1.27 1.27)))))"
    " (pin passive line (at 0 -3.81 90) (length 1.27)"
    " (name \"\" (effects (font (size 1.27 1.27))))"
    " (number \"2\" (effects (font (size 1.27 1.27)))))))"
    /* The changed copy of a symbol, with its pin 6.35 mm above the centre. */
    " (symbol \"R_1\" (symbol \"R_1_1_1\""
    " (pin passive line (at 0 6.35 270) (length 1.27)"
    " (name \"\" (effects (font (size 1.27 1.27))))"
    " (number \"1\" (effects (font (size 1.27 1.27)))))))"
    /* Two units, with their pins at the left and the right side. */
    " (symbol \"T:U\" (symbol \"U_1_1\""
    " (pin passive line (at -5.08 0 0) (length 1.27)"
    " (name \"\" (effects (font (size 1.27 1.27))))"
    " (number \"1\" (effects (font (size 1.27 1.27))))))"
    " (symbol \"U_2_1\""
    " (pin passive line (at 5.08 0 180) (length 1.27)"
    " (name \"\" (effects (font (size 1.27 1.27))))"
    " (number \"2\" (effects (font (size 1.27 1.27)))))))"
    " (symbol \"T:P\" (power) (symbol \"P_1_1\""
    " (pin power_in line (at 0 0 90) (length 0) (hide yes)"
    " (name \"\" (effects (font (size 1.27 1.27))))"
    " (number \"1\" (effects (font (size 1.27 1.27)))))))"
    /* A power symbol for one sheet only. */
    " (symbol \"T:Q\" (power local) (symbol \"Q_1_1\""
    " (pin power_in line (at 0 0 90) (length 0) (hide yes)"
    " (name \"\" (effects (font (size 1.27 1.27))))"
    " (number \"1\" (effects (font (size 1.27 1.27)))))))"
    /* A power flag. */
    " (symbol \"T:F\" (power) (symbol \"F_1_1\""
    " (pin power_out line (at 0 0 90) (length 0) (hide yes)"
    " (name \"\" (effects (font (size 1.27 1.27))))"
    " (number \"1\" (effects (font (size 1.27 1.27)))))))"
    /* Two pins at one place, and a hidden pin. */
    " (symbol \"T:H\" (symbol \"H_1_1\""
    " (pin passive line (at 0 3.81 270) (length 1.27)"
    " (name \"\" (effects (font (size 1.27 1.27))))"
    " (number \"1\" (effects (font (size 1.27 1.27)))))"
    " (pin passive line (at 0 3.81 270) (length 1.27)"
    " (name \"\" (effects (font (size 1.27 1.27))))"
    " (number \"2\" (effects (font (size 1.27 1.27)))))"
    " (pin passive line (at 0 -3.81 90) (length 1.27) (hide yes)"
    " (name \"\" (effects (font (size 1.27 1.27))))"
    " (number \"3\" (effects (font (size 1.27 1.27))))))))\n";

static bool write_file(const char *name, const char *content, size_t length)
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, folder, name)) {
        return false;
    }
    FILE *out = fopen(path, "wb");
    if (out == NULL) {
        return false;
    }
    const bool good = fwrite(content, 1U, length, out) == length;
    return fclose(out) == 0 && good;
}

/* Write one sheet file with the UUID "root" or the name of the file. */
static void write_sheet(const char *name, const char *uuid, const char *body)
{
    char line[LINE_CAP];
    used = 0U;
    put_all((const char *const[]){"(kicad_sch (version 20260306)"
        " (generator \"eeschema\") (generator_version \"10.0\") (uuid \"",
        uuid, "\") (paper \"", paper, "\")\n", library, NULL});
    for (const char *at = body; at[0] != '\0';) {
        const size_t length = strcspn(at, "\n");
        if (length < sizeof line) {
            (void)memcpy(line, at, length);
            line[length] = '\0';
            put_line(line);
        }
        at += length + (at[length] == '\n' ? 1U : 0U);
    }
    put("(sheet_instances (path \"/\" (page \"1\"))))\n");
    if (!write_file(name, text, used)) {
        failures++;
        (void)fprintf(stderr, "FAIL cannot write %s\n", name);
    }
}

/* Running */

static void start(void)
{
    drawings.context = &context;
    drawings.file_count = 0U;
    drawings.link_count = 0U;
    drawings.reference_count = 0U;
    drawings.instance_count = 0U;
    drawings.finding_count = 0U;
    drawings.error_total = 0U;
    drawings.warning_total = 0U;
    drawings.listed_warnings = 0U;
    drawings.word_used = 1U;
    drawings.words[0] = '\0';
    drawings.subject[0] = '\0';
    cp_error_clear(&drawings.error);
    if (!cp_copy(drawings.root_dir, sizeof drawings.root_dir, folder)
        || !cp_copy(drawings.project, sizeof drawings.project, "t")) {
        failures++;
    }
}

static const char *found(void)
{
    static char out[LINE_CAP];
    CpText list;
    cp_text_init(&list, out, sizeof out);
    for (size_t rule = 0U; rule < (size_t)CP_RULE_COUNT; ++rule) {
        size_t count = 0U;
        for (size_t i = 0U; i < drawings.finding_count; ++i) {
            count += (size_t)drawings.findings[i].rule == rule ? 1U : 0U;
        }
        if (count > 0U) {
            cp_text_add(&list, list.len == 0U ? "" : ", ");
            cp_text_add(&list, cp_drawings_rule((CpRvRule)rule)->code);
            cp_text_char(&list, ' ');
            cp_text_uint(&list, (unsigned long long)count);
        }
    }
    return out;
}

static const char *scan(void)
{
    start();
    if (!cp_drawings_scan(&drawings)) {
        return drawings.error.reason;
    }
    cp_drawings_links(&drawings);
    cp_drawings_references(&drawings);
    return found();
}

static const char *scan_body(const char *body)
{
    next_uuid = 0U;
    write_sheet("t.kicad_sch", "root", body);
    return scan();
}

/* Contacts. The grid is 1.27 mm. */
#define SYMBOL_REST(name, place, unit) "(lib_id \"" name "\") (at " place \
    ") (unit " unit ") (in_bom yes) (on_board yes) (dnp no) (uuid \"x\")" \
    " (property \"Reference\" \"X1\" (at 90 90 0) (effects (font (size 1.27 1.27))))" \
    " (instances (project \"t\" (path \"/root\" (reference \"X1\") (unit " unit ")))))"
#define SYMBOL(name, place, unit) "(symbol " SYMBOL_REST(name, place, unit)

#define POWER(net, place) SUPPLY("T:P", net, place)
#define SUPPLY(name, net, place) "(symbol (lib_id \"" name "\") (at " place \
    ") (unit 1) (in_bom yes) (on_board yes) (dnp no) (uuid \"p\")" \
    " (property \"Reference\" \"#PWR1\" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))" \
    " (property \"Value\" \"" net "\" (at 0 0 0) (effects (font (size 1.27 1.27))))" \
    " (instances (project \"t\" (path \"/root\" (reference \"#PWR1\") (unit 1)))))"
#define DIRECTIVE "X(netclass_flag \"\" (length 2.54) (shape round) (at 38.1 25.4 0) (uuid \"f\"))"

static const Case contacts[] = {
    {"nothing", "", ""},
    {"one line of two wires", "W 25.4 25.4 38.1 25.4\nW 38.1 25.4 50.8 25.4", ""},
    {"corner", "W 25.4 25.4 38.1 25.4\nW 38.1 25.4 38.1 38.1", ""},
    {"branch with a dot",
     "W 25.4 25.4 38.1 25.4\nW 38.1 25.4 50.8 25.4\nW 38.1 25.4 38.1 38.1\nJ 38.1 25.4", ""},
    {"dot on a whole wire and an end",
     "W 25.4 25.4 50.8 25.4\nW 38.1 25.4 38.1 38.1\nJ 38.1 25.4", ""},
    {"crossing without a dot",
     "W 25.4 25.4 50.8 25.4\nW 38.1 12.7 38.1 38.1", ""},
    {"crossing with a dot",
     "W 25.4 25.4 50.8 25.4\nW 38.1 12.7 38.1 38.1\nJ 38.1 25.4", "four_way_junction 1"},
    {"dot on a wire", "W 25.4 25.4 50.8 25.4\nJ 38.1 25.4", "false_junction 1"},
    {"dot on nothing", "J 38.1 25.4", "false_junction 1"},
    {"dot on a corner",
     "W 25.4 25.4 38.1 25.4\nW 38.1 25.4 38.1 38.1\nJ 38.1 25.4", "false_junction 1"},
    {"end on a wire", "W 25.4 25.4 50.8 25.4\nW 38.1 25.4 38.1 38.1",
     "looks_connected 1"},
    {"pin on a wire", "R R1 38.1 29.21 /root 45\nW 25.4 25.4 50.8 25.4",
     "looks_connected 1"},
    {"pin at an end", "R R1 38.1 29.21 /root 45\nW 25.4 25.4 38.1 25.4", ""},
    {"label on a wire", "W 25.4 25.4 50.8 25.4\nL NET 38.1 25.4", ""},
    {"three ends", "W 25.4 25.4 38.1 25.4\nW 38.1 25.4 50.8 25.4\nW 38.1 25.4 38.1 38.1",
     "missing_dot 1"},
    {"gap", "W 25.4 25.4 38.1 25.4\nW 38.6 25.4 50.8 25.4",
     "near_miss 2, off_grid 1"},
    {"gap to the side of a wire", "W 25.4 25.4 50.8 25.4\nW 38.1 26.67 38.1 38.1",
     "near_miss 1"},
    {"gap to a pin", "R R1 38.1 29.21 /root 45\nW 25.4 25.4 37.6 25.4",
     "near_miss 1, off_grid 1"},
    {"two grid steps", "W 25.4 25.4 38.1 25.4\nW 40.64 25.4 50.8 25.4", ""},
    {"long distance", "W -1200 25.4 -1100 25.4\nW 1100 1200 1200 1200",
     "off_grid 2, off_page 2"},
    {"wire not on the grid", "W 25.4 26 50.8 26", "off_grid 1"},
    {"symbol not on the grid", "R R1 38.1 30 /root 45", "off_grid 1"},
    {"slanted wire", "W 25.4 25.4 50.8 38.1", "slanted_wire 1"},
    {"no-connect mark on a pin", "R R1 38.1 29.21 /root 45\nN 38.1 25.4", ""},
    {"no-connect mark near a pin", "R R1 38.1 29.21 /root 45\nN 38.1 24.13",
     "near_miss 1"},
    /* The dot is one connection of the pins at one place. */
    {"two pins at one place", "X" SYMBOL("T:H", "38.1 29.21 0", "1") "\nW 25.4 25.4 38.1 25.4", ""},
    {"wire to a hidden pin", "X" SYMBOL("T:H", "38.1 21.59 0", "1") "\nW 25.4 25.4 38.1 25.4\nW 38.1 25.4 50.8 25.4\nJ 38.1 25.4", ""},
    {"hidden pin on a wire", "X" SYMBOL("T:H", "38.1 21.59 0", "1") "\nW 25.4 25.4 50.8 25.4", ""},
    {"turned symbol on a wire", "X" SYMBOL("T:R", "41.91 25.4 90", "1") "\nW 38.1 12.7 38.1 38.1", "looks_connected 1"},
    {"turned symbol at an end", "X" SYMBOL("T:R", "41.91 25.4 90", "1") "\nW 25.4 25.4 38.1 25.4", ""},
    {"mirrored unit on a wire", "X" SYMBOL("T:U", "38.1 25.4 0) (mirror y", "1") "\nW 43.18 12.7 43.18 38.1", "looks_connected 1"},
    {"unit on a wire", "X" SYMBOL("T:U", "38.1 25.4 0", "1") "\nW 43.18 12.7 43.18 38.1", ""},
    {"second unit on a wire", "X" SYMBOL("T:U", "38.1 25.4 0", "2") "\nW 43.18 12.7 43.18 38.1", "looks_connected 1"},
    {"changed copy of a symbol", "X" SYMBOL("T:R\") (lib_name \"R_1", "38.1 31.75 0", "1") "\nW 25.4 25.4 50.8 25.4", "looks_connected 1"},
    {"name of the copy before its library", "X(symbol (lib_name \"R_1\") " SYMBOL_REST("T:R", "38.1 31.75 0", "1") "\nW 25.4 25.4 50.8 25.4", "looks_connected 1"},
    {"library symbol beside its copy", "R R1 38.1 31.75 /root 45\nW 25.4 25.4 50.8 25.4", ""},
    /* KiCad connects these. The netlists are in the case with KiCad. */
    {"sheet pin on a wire", "S A c.kicad_sch 38.1 25.4\nI IN 38.1 38.1\nE /root 2\nW 38.1 30.48 38.1 45.72", ""},
    {"label on a crossing", "W 25.4 25.4 50.8 25.4\nW 38.1 12.7 38.1 38.1\nL X 38.1 25.4", "looks_separate 1"},
    {"label and dot on a crossing", "W 25.4 25.4 50.8 25.4\nW 38.1 12.7 38.1 38.1\nL X 38.1 25.4\nJ 38.1 25.4", "four_way_junction 1"},
    {"label and wire end on a wire", "W 25.4 25.4 50.8 25.4\nW 38.1 25.4 38.1 38.1\nL X 38.1 25.4", "missing_dot 1"},
    {"label and pin on a wire", "R R1 38.1 29.21 /root 45\nW 25.4 25.4 50.8 25.4\nL X 38.1 25.4", "looks_connected 1"},
    {"label and bus entry on a wire", "B 25.4 25.4 50.8 25.4\nY 38.1 25.4 2.54 2.54\nW 40.64 12.7 40.64 38.1\nL D0 40.64 27.94", "missing_dot 1"},
    {"directive on a wire", "W 25.4 25.4 50.8 25.4\n" DIRECTIVE, ""},
    {"directive on a crossing", "W 25.4 25.4 50.8 25.4\nW 38.1 12.7 38.1 38.1\n" DIRECTIVE, "looks_separate 1"},
    {"directive and wire end on a wire", "W 25.4 25.4 50.8 25.4\nW 38.1 25.4 38.1 38.1\n" DIRECTIVE, "missing_dot 1"},
    {"directive and pin on a wire", "R R1 38.1 29.21 /root 45\nW 25.4 25.4 50.8 25.4\n" DIRECTIVE, "looks_connected 1"},
    {"sheet pin and wire end on a wire", "S A c.kicad_sch 38.1 25.4\nI IN 38.1 38.1\nE /root 2\nW 38.1 30.48 38.1 45.72\nW 25.4 38.1 38.1 38.1", "looks_connected 1"},
    {"wire end before a sheet pin on a wire", "W 25.4 38.1 38.1 38.1\nW 38.1 30.48 38.1 45.72\nS A c.kicad_sch 38.1 25.4\nI IN 38.1 38.1\nE /root 2", "looks_connected 1"},
    {"sheet pin and pin on a wire", "S A c.kicad_sch 38.1 25.4\nI IN 38.1 38.1\nE /root 2\nW 38.1 30.48 38.1 45.72\nX" SYMBOL("T:R", "34.29 38.1 270", "1"), "looks_connected 1"},
    {"sheet pin on a crossing", "S A c.kicad_sch 38.1 25.4\nI IN 38.1 38.1\nE /root 2\nW 38.1 30.48 38.1 45.72\nW 25.4 38.1 45.72 38.1", "looks_connected 1, wire_through_text 1"},
    {"power symbol with a hidden pin on a wire", "X" SYMBOL("T:P", "38.1 25.4 0", "1") "\nW 25.4 25.4 50.8 25.4", "looks_connected 1"},
    {"wire end on a bus", "B 25.4 25.4 50.8 25.4\nW 38.1 25.4 38.1 38.1",
     "looks_connected 1"},
    {"wire end at the end of a bus", "B 25.4 25.4 38.1 25.4\nW 38.1 25.4 50.8 25.4",
     "looks_connected 1"},
    {"pin on a bus", "R R1 38.1 29.21 /root 45\nB 25.4 25.4 50.8 25.4",
     "looks_connected 1"},
    {"bus entry", "B 25.4 25.4 50.8 25.4\nY 38.1 25.4 2.54 2.54\nW 40.64 27.94 40.64 38.1", ""},
    {"bus entry at the end of a bus", "B 25.4 25.4 38.1 25.4\nY 38.1 25.4 2.54 2.54\nW 40.64 27.94 40.64 38.1", ""},
    {"bus entry and a corner of a bus", "B 25.4 25.4 38.1 25.4\nB 38.1 25.4 38.1 12.7\nY 38.1 25.4 2.54 2.54\nW 40.64 27.94 40.64 38.1", ""},
    {"bus entry on the middle of a wire", "B 25.4 25.4 50.8 25.4\nY 38.1 25.4 2.54 2.54\nW 40.64 12.7 40.64 38.1", "looks_connected 1"},
    {"bus end on a bus", "B 25.4 25.4 50.8 25.4\nB 38.1 25.4 38.1 38.1",
     "looks_connected 1"},
    {"bus end on a bus with a dot", "B 25.4 25.4 50.8 25.4\nB 38.1 25.4 38.1 38.1\nJ 38.1 25.4", ""},
    {"bus end and label on a bus", "B 25.4 25.4 50.8 25.4\nB 38.1 25.4 38.1 38.1\nL D[0..7] 38.1 25.4", "missing_dot 1"},
    {"buses that cross", "B 25.4 25.4 50.8 25.4\nB 38.1 12.7 38.1 38.1", ""},
    {"label on a crossing of buses", "B 25.4 25.4 50.8 25.4\nB 38.1 12.7 38.1 38.1\nL D[0..7] 38.1 25.4", "looks_separate 1"},
    {"directive on a crossing of buses", "B 25.4 25.4 50.8 25.4\nB 38.1 12.7 38.1 38.1\n" DIRECTIVE, "looks_separate 1"},
    {"sheet pin on a bus", "S A c.kicad_sch 38.1 25.4\nI IN 38.1 38.1\nE /root 2\nB 38.1 30.48 38.1 45.72", ""},
    {"sheet pin on a crossing of buses", "S A c.kicad_sch 38.1 25.4\nI IN 38.1 38.1\nE /root 2\nB 38.1 30.48 38.1 45.72\nB 25.4 38.1 45.72 38.1", "looks_connected 1, wire_through_text 1"},
    {"label on a bus", "B 25.4 25.4 50.8 25.4\nL D[0..7] 38.1 25.4", ""},
    {"gap to a bus", "B 25.4 25.4 50.8 25.4\nW 38.1 26.67 38.1 38.1",
     "near_miss 1"},
    {"gap between buses", "B 25.4 25.4 38.1 25.4\nB 39.37 25.4 50.8 25.4",
     "near_miss 2"},
};

/* Texts have a height of 1.27 mm, and a letter is about 1.1 mm wide. */
static const Case areas[] = {
    {"two notes", "T 25.4 25.4 1.27 Alpha\nT 25.4 30.48 1.27 Beta", ""},
    {"notes at one place", "T 25.4 25.4 1.27 Alpha\nT 26.67 25.4 1.27 Beta",
     "text_overlap 1"},
    /* KiCad draws {slash} as one character. */
    {"slash in a note",
     "T 25.4 25.4 1.27 A{slash}B\nT 30.48 25.4 1.27 Beta", ""},
    {"three notes at one place",
     "T 25.4 25.4 1.27 Alpha\nT 26.67 25.4 1.27 Beta\nT 27.94 25.4 1.27 Gamma",
     "text_overlap 3"},
    {"value over a value", "R R1 25.4 38.1 /root 30\nR R2 35.56 38.1 /root 31",
     "text_overlap 1"},
    {"note on a symbol", "R R1 38.1 38.1 /root 45\nT 36.8 38.1 1.27 Alpha",
     "text_on_symbol 1"},
    {"own text on a symbol", "R R1 38.1 38.1 /root 37.6", ""},
    {"wire through a note", "W 25.4 25.4 50.8 25.4\nT 30.48 26.0 1.27 Alpha",
     "wire_through_text 1"},
    {"wire below a note", "W 25.4 25.4 50.8 25.4\nT 30.48 25.0 1.27 Alpha", ""},
    {"title block", "T 200 180 1.27 Alpha", "title_block_covered 1"},
    {"above the title block", "T 200 160 1.27 Alpha", ""},
    {"wire in the title block", "W 203.2 177.8 215.9 177.8",
     "title_block_covered 1"},
    {"outside the frame", "T 285 100 1.27 Alpha", "off_page 1"},
    {"above the page", "T 25.4 5 1.27 Alpha", "off_page 1"},
    {"small", "T 25.4 25.4 1 Alpha\nT 25.4 30.48 0.9 Beta", "small_text 1"},
    {"own colour", "X(wire (pts (xy 25.4 25.4) (xy 50.8 25.4)) (stroke (width 0) (type default) (color 255 0 0 1)) (uuid \"x\"))", "own_colour 1"},
    {"opacity with many decimals", "X(wire (pts (xy 25.4 25.4) (xy 50.8 25.4)) (stroke (width 0) (type default) (color 255 0 0 0.501960784313725)) (uuid \"x\"))", "own_colour 1"},
    {"colour of the theme", "X(wire (pts (xy 25.4 25.4) (xy 50.8 25.4)) (stroke (width 0) (type default) (color 0 0 0 0)) (uuid \"x\"))", ""},
    {"picture", "X(image (at 50 50) (uuid \"x\") (data \"AAAA\"))", "picture 1"},
    {"shape with a colour", "X(rectangle (start 25.4 25.4) (end 50.8 50.8) (stroke (width 0) (type default)) (fill (type color) (color 255 255 0 1)) (uuid \"x\"))", "own_colour 1"},
    {"shape outside the frame", "X(polyline (pts (xy 25.4 25.4) (xy 25.4 230)) (stroke (width 0) (type default)) (uuid \"x\"))", "off_page 1"},
    {"shape in the title block", "X(circle (center 220 185) (radius 5) (stroke (width 0) (type default)) (fill (type none)) (uuid \"x\"))", "title_block_covered 1"},
    {"shape around a note", "X(rectangle (start 20 20) (end 50 30) (stroke (width 0) (type default)) (fill (type none)) (uuid \"x\"))\nT 25.4 25.4 1.27 Alpha", ""},
};

/* Links and references of one sheet. */
static const Case links[] = {
    {"link to this page", "H 25.4 25.4 1 Alpha", ""},
    {"link to no page", "H 25.4 25.4 7 Alpha", "broken_page_link 1"},
    {"text box with a link to no page", "X(text_box \"Alpha\" (exclude_from_sim no) (at 25.4 25.4 0) (size 20 5) (margins 1 1 1 1) (stroke (width 0) (type default)) (fill (type none)) (effects (font (size 1.27 1.27)) (href \"#7\")) (uuid \"x\"))", "broken_page_link 1"},
    {"missing file", "S A none.kicad_sch 50.8 50.8\nE /root 2",
     "broken_sheet_link 1"},
    {"file outside", "S A ../t.kicad_sch 50.8 50.8\nE /root 2",
     "path_escape"},
    {"other name of a file", "S A ./c.kicad_sch 50.8 50.8\nE /root 2",
     "path_escape"},
    {"sheet below itself", "S A t.kicad_sch 50.8 50.8\nE /root 2",
     "recursive_sheet"},
    {"two parts", "R R1 38.1 29.21 /root 45\nR R2 63.5 29.21 /root 70", ""},
    {"same reference", "R R1 38.1 29.21 /root 45\nR R1 63.5 29.21 /root 70",
     "repeated_reference 1"},
    {"three times", "R R1 38.1 29.21 /root 45\nR R1 63.5 29.21 /root 70\nR R1 88.9 29.21 /root 95",
     "repeated_reference 2"},
    {"no number", "R R? 38.1 29.21 /root 45", "no_reference 1"},
    {"no number and no mark", "R REF 38.1 29.21 /root 45", "no_reference 1"},
    {"two units with a mark", "R R1? 38.1 29.21 /root 45", "no_reference 1"},
    {"another project", "R R1 38.1 29.21 /other 45", "no_reference 1"},
};

static void run_cases(const Case *cases, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        check_text(scan_body(cases[i].body), cases[i].found, cases[i].label);
    }
}

/* A sheet that the project uses two times. */
static void test_children(void)
{
    static const char root[] =
        "S A c.kicad_sch 50.8 50.8\nI IN 50.8 55.88\nE /root 2\n"
        "S B c.kicad_sch 101.6 50.8\nI IN 101.6 55.88\nE /root 3";
    static const char missing[] =
        "S A c.kicad_sch 50.8 50.8\nI IN 50.8 55.88\nE /root 2\n"
        "S B c.kicad_sch 101.6 50.8\nI INPUT 101.6 55.88\nE /root 3";
    write_sheet("c.kicad_sch", "c", "P IN 38.1 38.1");
    check_text(scan_body(root), "", "two uses of a sheet");
    check_count(drawings.instance_count, 3U, "uses");
    check_text(cp_drawings_word(&drawings, drawings.instances[2].place), "/B/",
               "place of a use");
    check_text(cp_drawings_page(&drawings, 2U), "3", "page of a use");
    check_text(scan_body(missing),
               "sheet_pin_without_port 1, port_without_sheet_pin 1",
               "wrong pin of one use");
    write_sheet("c.kicad_sch", "c", "P IN 38.1 38.1\nP OUT 38.1 50.8");
    check_text(scan_body(root), "port_without_sheet_pin 2",
               "port without a pin");
    write_sheet("c.kicad_sch", "c",
                "P IN 38.1 38.1\nR R1 63.5 63.5 /root/A 70");
    check_text(scan_body(root), "no_reference 1", "reference of one use only");
}

/* One symbol of a file can have another unit in each use of the sheet. */
static void test_units(void)
{
    static const char root[] =
        "S A c.kicad_sch 50.8 50.8\nE /root 2\n"
        "S B c.kicad_sch 101.6 50.8\nE /root 3";
    static const char symbol[] =
        "X(symbol (lib_id \"T:U\") (at 38.1 25.4 0) (unit 1) (uuid \"x\")"
        " (property \"Reference\" \"U1\" (at 90 90 0) (effects (font (size 1.27 1.27))))"
        " (instances (project \"t\" (path \"/root/A\" (reference \"U1\") (unit 1))"
        " (path \"/root/B\" (reference \"U1\") (unit %c)))))\n"
        "W 43.18 12.7 43.18 38.1";
    static char body[LINE_CAP];
    (void)snprintf(body, sizeof body, symbol, '2');
    write_sheet("c.kicad_sch", "c", body);
    check_text(scan_body(root), "looks_connected 1", "two units of a symbol");
    (void)snprintf(body, sizeof body, symbol, '1');
    write_sheet("c.kicad_sch", "c", body);
    check_text(scan_body(root), "repeated_reference 1", "one unit two times");
}

/* The paper, and the size on another paper. */
static void test_paper(void)
{
    static const struct {
        const char *size;
        const char *print;
        const char *body;
        const char *found;
    } papers[] = {
        {"A3", "", "T 25.4 25.4 1.27 Alpha", ""},
        /* 1.27 mm is 0.90 mm on A4. */
        {"A3", "A4", "T 25.4 25.4 1.27 Alpha", "small_text 1"},
        {"A3", "A4", "T 25.4 25.4 1.8 Alpha", ""},
        {"A3\" portrait \"", "A4", "T 25.4 25.4 1.27 Alpha", "small_text 1"},
        {"A3\" portrait \"", "A4", "T 25.4 25.4 1.8 Alpha", ""},
        {"A4", "A3", "T 25.4 25.4 1.27 Alpha", ""},
        {"USLetter", "", "T 200 190 1.27 Alpha", "title_block_covered 1"},
        {"B", "USLetter", "T 25.4 25.4 1.27 Alpha", "small_text 1"},
        {"USLegal", "", "T 335 100 1.27 Alpha", ""},
        {"Letter", "", "T 25.4 25.4 1.27 Alpha", "unknown_paper 1"},
    };
    for (size_t i = 0U; i < sizeof papers / sizeof papers[0]; ++i) {
        (void)cp_copy(drawings.facts.print_paper,
                      sizeof drawings.facts.print_paper, papers[i].print);
        paper = papers[i].size;
        check_text(scan_body(papers[i].body), papers[i].found, papers[i].size);
    }
    paper = "A4";
    drawings.facts.print_paper[0] = '\0';
}

/* A full list has the errors before the warnings. */
static void test_full_list(void)
{
    const CpRvFinding warning = {.rule = CP_RULE_OFF_GRID};
    const CpRvFinding error = {.rule = CP_RULE_NOT_CONNECTED};
    start();
    for (size_t i = 0U; i < (size_t)CP_RV_MAX_FINDINGS; ++i) {
        cp_drawings_find(&drawings, i == 3U ? &error : &warning);
    }
    cp_drawings_find(&drawings, &warning);
    cp_drawings_find(&drawings, &error);
    cp_drawings_find(&drawings, &error);
    size_t errors = 0U;
    for (size_t i = 0U; i < drawings.finding_count; ++i) {
        errors += drawings.findings[i].rule == CP_RULE_NOT_CONNECTED ? 1U : 0U;
    }
    check_count(drawings.finding_count, (size_t)CP_RV_MAX_FINDINGS, "full list");
    check_count(errors, 3U, "errors in a full list");
    check_count(drawings.error_total, 3U, "all errors");
    for (size_t i = 0U; i < (size_t)CP_RV_MAX_FINDINGS; ++i) {
        cp_drawings_find(&drawings, &error);
    }
    check_count(drawings.listed_warnings, 0U, "warnings in a list of errors");
}

/* Damaged files are refused. A part of a sheet is not a sheet. */
static void test_damage(void)
{
    static char saved[TEXT_CAP];
    (void)scan_body(contacts[4].body);
    const size_t length = used;
    (void)memcpy(saved, text, length);
    for (size_t cut = 2U; cut < length; cut += 37U) {
        if (!write_file("t.kicad_sch", saved, length - cut)) {
            failures++;
        }
        check_text(scan(), "malformed_sheet", "part of a file");
    }
    if (!write_file("t.kicad_sch", "(kicad_pcb)", 11U)) {
        failures++;
    }
    check_text(scan(), "malformed_sheet", "other file");
}

/* The netlist of U1, R1 and R2. R2 is not fitted. Pin 3 of U1 has a no-connect
 * mark, and pin 4 is open. */

static CpSnapshot *snapshot(void)
{
    return &drawings.check.sides[0].snapshot;
}

static void add_part(const char *reference, bool fitted)
{
    CpSnapshot *s = snapshot();
    CpSnapComponent *part = cp_snap_add_component(s);
    if (part != NULL) {
        part->reference = cp_snap_store(s, reference);
        part->fitted = fitted;
    }
}

typedef struct {
    size_t part;
    const char *number;
    bool no_connect;
} End;

static void add_net(const char *name, const End *ends, size_t count)
{
    CpSnapshot *s = snapshot();
    CpSnapNet *net = cp_snap_add_net(s);
    if (net == NULL) {
        failures++;
        return;
    }
    net->name = cp_snap_store(s, name);
    for (size_t i = 0U; i < count; ++i) {
        CpSnapPin *pin = cp_snap_add_pin(s);
        if (pin != NULL) {
            pin->component = ends[i].part;
            pin->net = s->net_count - 1U;
            pin->number = cp_snap_store(s, ends[i].number);
            pin->type = cp_snap_store(s, "passive");
            pin->no_connect = ends[i].no_connect;
            net->pins++;
        }
    }
}

static bool stacked;

static void add_netlist(void)
{
    static const End supply[] = {{0U, "1", false}, {1U, "1", false},
                                 {2U, "1", false}};
    static const End output[] = {{0U, "2", false}, {1U, "2", false}};
    static const End marked[] = {{0U, "3", true}};
    static const End loose[] = {{0U, "4", false}};
    static const End sense[] = {{0U, "5", false}, {2U, "2", false}};
    static const End stack[] = {{0U, "6", false}, {0U, "7", false}};
    cp_snap_reset(snapshot());
    add_part("U1", true);
    add_part("R1", true);
    add_part("R2", false);
    add_net("/VCC", supply, 3U);
    add_net("/OUT", output, 2U);
    add_net("unconnected-(U1-Pad3)", marked, 1U);
    add_net("Net-(U1-Pad4)", loose, 1U);
    add_net("/A/SENSE", sense, 2U);
    /* Two pins of U1 at one place, and nothing else there. */
    if (stacked) {
        add_net("Net-(U1-Pad6)", stack, 2U);
    }
    cp_drawings_nets(&drawings);
    for (size_t i = 0U; i < snapshot()->pin_count; ++i) {
        const bool last = snapshot()->pins[i].net == 5U;
        const CpRvSpot spot = {0, last ? 0 : 2540000 * (int64_t)i, 25400000,
                               true, 0U};
        drawings.spots[i] = spot;
    }
    drawings.has_netlist = true;
    cp_drawings_open_pins(&drawings);
}

/* The pin index of U1 */

static const char table[] =
    "T 25.4 25.4 1.27 Pins of U1\n"
    "T 25.4 27.94 1.27 Pin\n"
    "T 33.02 27.94 1.27 Function\n"
    "T 45.72 27.94 1.27 Net\n"
    "T 63.5 27.94 1.27 Goes to\n"
    "T 25.4 30.48 1.27 1\\n2\\n3\\n4\\n5\n"
    "T 33.02 30.48 1.27 VDD\\nQ\n"
    "T 45.72 30.48 1.27 VCC\\nOUT\\nnot used\\nopen\\nSENSE\n"
    "T 63.5 30.48 1.27 R1.1 p1, R2.1 p1 (not fitted)\\nR1.2 p1\\n\\nno other pin\\nR2.2 p1 (not fitted)";

typedef struct {
    const char *label;
    const char *from;
    const char *to;
    const char *found;
} Change;

/* An empty from is no change. */
static const Change changes[] = {
    {"index", "", "", ""},
    {"short text for a supply", "R1.1 p1, R2.1 p1 (not fitted)", "power", ""},
    {"other order", "R1.1 p1, R2.1 p1 (not fitted)",
     "R2.1 p1 (not fitted), R1.1 p1", ""},
    {"wrapped row", "1\\n2\\n3\\n4\\n5\nT 33.02 30.48 1.27 VDD\\nQ\nT 45.72 30.48 1.27 VCC\\nOUT\\nnot used\\nopen\\nSENSE\nT 63.5 30.48 1.27 R1.1 p1, R2.1",
     "1\\n\\n2\\n3\\n4\\n5\nT 33.02 30.48 1.27 VDD\\n\\nQ\nT 45.72 30.48 1.27 VCC\\n\\nOUT\\nnot used\\nopen\\nSENSE\nT 63.5 30.48 1.27 R1.1 p1,\\nR2.1", ""},
    {"other net", "VCC\\nOUT", "VCC\\nVCC", "stale_index 1"},
    {"unknown net", "VCC\\nOUT", "VCC\\nOUTPUT", "stale_index 1"},
    {"exchanged pins", "1\\n2\\n", "2\\n1\\n", "stale_index 2"},
    {"other pin", "R1.2 p1", "R1.1 p1", "stale_index 1"},
    {"other page", "R1.2 p1", "R1.2 p2", "stale_index 1"},
    {"fitted now", "R2.2 p1 (not fitted)", "R2.2 p1", "stale_index 1"},
    {"end is missing", "R1.1 p1, R2.1", "R2.1", "stale_index 1"},
    {"end is too much", "R1.2 p1", "R1.2 p1, R9.1 p1", "stale_index 1"},
    {"the same end two times", "R1.2 p1", "R1.2 p1, R1.2 p1",
     "stale_index 1"},
    {"start of an end", "R1.2 p1", "R1.2 p11", "stale_index 1"},
    {"open pin as not used", "open", "not used", "stale_index 1"},
    {"marked pin as open", "not used", "open", "stale_index 1"},
    {"connected pin as open", "OUT", "open", "stale_index 1"},
    {"no pin 5", "\\n4\\n5", "\\n4", "stale_index 2"},
    {"pin 6", "\\n4\\n5", "\\n4\\n5\\n6", "stale_index 1"},
    {"other part", "Pins of U1", "Pins of U7", "stale_index 1"},
    {"no heads", "Goes to", "To", "stale_index 5, unreadable_index 1"},
};

/* The same table with one text for each row, as a person can write it. */
static const char rows[] =
    "T 25.4 25.4 1.27 Pins of U1\n"
    "T 25.4 27.94 1.27 Pin\nT 33.02 27.94 1.27 Function\n"
    "T 45.72 27.94 1.27 Net\nT 63.5 27.94 1.27 Goes to\n"
    "T 25.4 30.48 1.27 1\nT 45.72 30.48 1.27 VCC\n"
    "T 63.5 30.48 1.27 R1.1 p1,\nT 63.5 32.55 1.27 R2.1 p1 (not fitted)\n"
    "T 25.4 34.62 1.27 2\nT 45.72 34.62 1.27 OUT\nT 63.5 34.62 1.27 R1.2 p1\n"
    "T 25.4 36.69 1.27 3\nT 45.72 36.69 1.27 not used\n"
    "T 25.4 38.76 1.27 4\nT 45.72 38.76 1.27 open\n"
    "T 25.4 40.83 1.27 5\nT 45.72 40.83 1.27 SENSE\n"
    "T 63.5 40.83 1.27 ";

/* The findings of the index of the sheet that is in the map. */
static const char *index_found(const char *body)
{
    const char *drawn = scan_body(body);
    if (drawings.error.status != CP_STATUS_OK) {
        return drawn;
    }
    drawings.finding_count = 0U;
    add_netlist();
    if (!cp_drawings_joins(&drawings, 0U) || !cp_drawings_groups(&drawings)) {
        failures++;
    }
    cp_drawings_indexes(&drawings, 0U);
    return found();
}

static void test_index(void)
{
    static char body[TEXT_CAP];
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        const char *at = strstr(table, changes[i].from);
        if (at == NULL) {
            failures++;
            (void)fprintf(stderr, "FAIL %s: no text\n", changes[i].label);
            continue;
        }
        (void)snprintf(body, sizeof body, "%.*s%s%s", (int)(at - table),
                       table, changes[i].to, &at[strlen(changes[i].from)]);
        check_text(index_found(body), changes[i].found, changes[i].label);
    }
    /* A label of the sheet gives the net a second name. */
    (void)snprintf(body, sizeof body, "%s\nW 25.4 63.5 50.8 63.5\nL A/SENSE 38.1 63.5\nL FEEDBACK 25.4 63.5",
                   table);
    char *name = strstr(body, "open\\nSENSE");
    if (name != NULL) {
        (void)memmove(&name[6 + 8], &name[6 + 5], strlen(&name[6 + 5]) + 1U);
        (void)memcpy(&name[6], "FEEDBACK", 8U);
    }
    check_text(index_found(body), "", "second name of a net");
    (void)snprintf(body, sizeof body, "%sR2.2 p1 (not fitted)", rows);
    check_text(index_found(body), "", "one text for each row");
    (void)snprintf(body, sizeof body, "%sR1.2 p1", rows);
    check_text(index_found(body), "stale_index 1", "wrong text of a row");
    /* A sentence is not a heading. */
    check_text(index_found("T 25.4 25.4 1.27 Pins of U1 are 5 V tolerant"), "",
               "note about pins");
    check_text(index_found("T 25.4 25.4 1.27 Pins of U1, U2 and U3 carry 5 V.\n"
                           "T 25.4 30.48 1.27 Pins of U1, page 2 has them"),
               "", "note with a comma");
}

/* The name in an index is a name of the net on the sheet of the index or of the
 * pin. KiCad gives the net the name of the highest sheet, and the value of a
 * text variable. */
static void test_index_names(void)
{
    static const struct {
        const char *net;
        const char *stated;
        size_t page;
        size_t pin;
        const char *found;
    } names[] = {
        /* R9 is on the child sheet, and the table is on the root sheet. */
        {"/AUX", "V5", 1U, 0U, ""}, {"/AUX", "AUX", 1U, 0U, ""},
        {"/GND", "V5", 1U, 0U, "stale_index 1"},
        {"/AUX", "GND", 1U, 0U, "stale_index 1"},
        {"/A/IN", "IN", 1U, 0U, ""},
        {"/AUX", "/AUX", 1U, 0U, ""}, {"/AUX", "/A/IN", 1U, 0U, ""},
        {"VCC", "V5", 1U, 0U, "stale_index 1"},
        /* The child sheet has a net with the name of another net. */
        {"/A/V5", "V5", 1U, 2U, "stale_index 1"},
        {"/A/V5", "/A/V5", 1U, 2U, ""}, {"/A/LOW", "LOW", 1U, 2U, ""},
        /* The other net has the name from a power symbol. */
        {"/A/PG", "PG", 1U, 2U, "stale_index 1"},
        {"/A/PG", "LOW", 1U, 2U, ""},
        /* The port goes to VIN, and KiCad uses the name of a global label. */
        {"V9", "VIN", 1U, 1U, ""}, {"V9", "V9", 1U, 1U, ""},
        {"V9", "V5", 1U, 1U, "stale_index 1"},
        {"V9", "K4", 1U, 1U, "stale_index 1"}, {"V9", "LC", 1U, 1U, ""},
        /* The net has a second global name, which the root sheet has too. */
        {"AA", "G1", 1U, 5U, ""}, {"AA", "G2", 1U, 5U, ""},
        {"AA", "V5", 1U, 5U, "stale_index 1"},
        /* Two nets of the root sheet have the name of the sheet pin. */
        {"/A/B", "B", 1U, 3U, "stale_index 1"},
        {"/A/B", "/A/B", 1U, 3U, ""},
        /* A global label and a label with one text, and a directive on a
         * crossing. */
        {"G1", "G2", 1U, 0U, ""}, {"/H1", "H2", 1U, 0U, ""},
        /* R9 is on the root sheet. */
        {"/1_X", "${#}_X", 0U, 0U, ""}, {"/1_X", "1_X", 0U, 0U, ""},
        {"/1_X", "/1_X", 0U, 0U, ""}, {"/1_X", "2_X", 0U, 0U, "stale_index 1"},
        {"/GND", "V5", 0U, 0U, "stale_index 1"}, {"G1", "G2", 0U, 0U, ""},
        /* A pin at a sheet pin does not go to the wire below them. */
        {"/A/IN", "IN", 0U, 2U, ""}, {"/A/IN", "K1", 0U, 2U, "stale_index 1"},
        /* A label with the name of a sheet pin is another net. */
        {"/A/B", "K2", 0U, 4U, "stale_index 1"},
        {"/A/B", "B", 0U, 4U, "stale_index 1"}, {"/A/B", "/A/B", 0U, 4U, ""},
        /* A wire end at a sheet pin does not go to the wire below them. */
        {"/K4", "K4", 0U, 6U, ""}, {"/K4", "VIN", 0U, 6U, "stale_index 1"}};
    static char body[TEXT_CAP];
    static const End pin[] = {{0U, "1", false}};
    write_sheet("c.kicad_sch", "c",
                "R R1 38.1 29.21 /root/A 45\nP IN 38.1 25.4\nP C 38.1 33.02\n"
                "R R2 76.2 29.21 /root/A 85\nL LOW 76.2 25.4\n"
                "L V5 76.2 25.4\nL PG 76.2 25.4\nP B 76.2 33.02\nL LC 38.1 33.02\n"
                "R R3 114.3 29.21 /root/A 125\n"
                "X(global_label \"G1\" (at 114.3 33.02 0) (uuid \"g\"))\n"
                "X(global_label \"AA\" (at 114.3 33.02 0) (uuid \"a\"))");
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        (void)snprintf(body, sizeof body,
            "S A c.kicad_sch 101.6 101.6\nI IN 101.6 106.68\n"
            "I C 101.6 116.84\nI B 121.92 106.68\nE /root 2\n"
            "R R2 38.1 29.21 /root 45\nL ${#}_X 38.1 25.4\n"
            "W 25.4 76.2 50.8 76.2\nL V5 25.4 76.2\nL AUX 38.1 76.2\n"
            "W 25.4 88.9 50.8 88.9\nL GND 25.4 88.9\n"
            "L G1 38.1 25.4\nW 25.4 101.6 50.8 101.6\nL G2 25.4 101.6\n"
            "X(global_label \"G1\" (at 50.8 101.6 0) (uuid \"g\"))\n"
            "W 25.4 114.3 50.8 114.3\nL H1 25.4 114.3\n"
            "W 38.1 109.22 38.1 119.38\nL H2 38.1 109.22\n"
            "X(netclass_flag \"\" (length 2.54) (shape round) (at 38.1 114.3 0) (uuid \"d\"))\n"
            "R R3 101.6 110.49 /root 45\nW 101.6 104.14 101.6 111.76\nL K1 101.6 104.14\n"
            "R R4 121.92 110.49 /root 45\nL B 139.7 25.4\nL K2 139.7 25.4\n"
            "R R5 101.6 123.19 /root 45\nW 101.6 115.57 101.6 119.38\nL K4 101.6 119.38\n"
            "W 88.9 116.84 101.6 116.84\nL VIN 88.9 116.84\n"
            "X" POWER("PG", "139.7 50.8 0") "\n"
            "T 76.2 25.4 1.27 Pins of R9\nT 76.2 27.94 1.27 Pin\n"
            "T 83.82 27.94 1.27 Function\nT 96.52 27.94 1.27 Net\n"
            "T 114.3 27.94 1.27 Goes to\nT 76.2 30.48 1.27 1\n"
            "T 96.52 30.48 1.27 %s\nT 114.3 30.48 1.27 power",
            names[i].stated);
        (void)scan_body(body);
        cp_snap_reset(snapshot());
        add_part("R9", true);
        add_net(names[i].net, pin, 1U);
        cp_drawings_nets(&drawings);
        size_t net = 0U;
        for (size_t k = drawings.file_count; k > 0U; --k) {
            if (!cp_drawings_load(&drawings, k - 1U)
                || !cp_drawings_joins(&drawings, k - 1U)) {
                failures++;
            }
            net = k - 1U == names[i].page ? cp_drawings_joined(names[i].pin)
                                         : net;
        }
        const CpRvSpot spot = {(int)names[i].page, 0, 0, true, net};
        drawings.spots[0] = spot;
        drawings.finding_count = 0U;
        if (!cp_drawings_groups(&drawings)) {
            failures++;
        }
        cp_drawings_indexes(&drawings, 0U);
        check_text(found(), names[i].found, names[i].stated);
    }
}

/* The names of a net on several sheets. R9 is on the last sheet, with pin 1 at
 * 38.1 25.4. The wire at the pin IN of the sheet A starts at 76.2 106.68. */
#define SHEET_A "S A c.kicad_sch 101.6 101.6\nI IN 101.6 106.68\nE /root 2\n" \
    "W 76.2 106.68 101.6 106.68\n"
#define SHEET_B "S B c.kicad_sch 101.6 152.4\nI IN 101.6 157.48\nE /root 3\n" \
    "W 76.2 157.48 101.6 157.48\n"
#define SHEET_G "S G g.kicad_sch 101.6 101.6\nI PB 101.6 106.68\nE /root 4\n" \
    "W 76.2 106.68 101.6 106.68\n"
#define PIN_NAME(name) "L " name " 76.2 106.68\n"
#define OTHER_NAME(name) "L " name " 139.7 25.4\n"
#define GLOBAL(name, place) \
    "X(global_label \"" name "\" (at " place " 0) (uuid \"" name "\"))\n"
#define PART(path) "R R9 38.1 29.21 " path " 45\n"
#define INDEX_OF_R9 INDEX_OF("R9")
#define INDEX_OF(part) "T 76.2 25.4 1.27 Pins of " part "\nT 76.2 27.94 1.27 Pin\n" \
    "T 83.82 27.94 1.27 Function\nT 96.52 27.94 1.27 Net\n" \
    "T 114.3 27.94 1.27 Goes to\nT 76.2 30.48 1.27 1\n" \
    "T 96.52 30.48 1.27 %s\nT 114.3 30.48 1.27 power\n"

typedef struct {
    const char *root;
    const char *child;
    const char *below;
    const char *path; /* The sheet of R9. */
    const char *net;
    const char *stated;
    const char *found;
} Hierarchy;

static const char two_nets[] = SHEET_A PIN_NAME("AUX") OTHER_NAME("IN") INDEX_OF_R9;
static const char two_supplies[] = SHEET_A "X" POWER("V3", "76.2 106.68 0") "\n"
    "X" POWER("IN", "139.7 50.8 0") "\n" INDEX_OF_R9;
static const char one_port[] = PART("/root/A") "P IN 38.1 25.4\n";
static const char other_global[] = GLOBAL("G2", "139.7 25.4") "L VIN 139.7 25.4\n" INDEX_OF_R9 SHEET_A;
static const char two_globals[] = PART("/root/A") GLOBAL("AA", "38.1 25.4") GLOBAL("G2", "38.1 25.4");
static const char deep_root[] = SHEET_A PIN_NAME("VIN") OTHER_NAME("V9") INDEX_OF_R9;
static const char deep_child[] = SHEET_G "P IN 76.2 106.68\n" PIN_NAME("MID");
static const char deep_leaf[] = PART("/root/A/G") "P PB 38.1 25.4\n" GLOBAL("V5", "38.1 25.4");
static const char two_uses[] = SHEET_A SHEET_B PIN_NAME("VA") "L VB 76.2 157.48\n" INDEX_OF_R9;
static const char use_b[] = PART("/root/B") "P IN 38.1 25.4\n";
static const char power_root[] = "X" POWER("V5", "139.7 25.4 0") "\nL VIN 139.7 25.4\n" INDEX_OF_R9 SHEET_A;
static const char power_child[] = PART("/root/A") "X" POWER("V5", "38.1 25.4 0") "\n" GLOBAL("AA", "38.1 25.4");
static const char local_root[] = "X" SUPPLY("T:Q", "V5", "139.7 25.4 0") "\nL VIN 139.7 25.4\n" INDEX_OF_R9 SHEET_A;
static const char local_child[] = PART("/root/A") "X" SUPPLY("T:Q", "V5", "38.1 25.4 0") "\n";

static const char no_port[] = PART("/root/A") "L IN 38.1 25.4\n" GLOBAL("V5", "38.1 25.4");
static const char own_index[] = PART("/root/A") "P IN 38.1 25.4\n" INDEX_OF_R9;
static const char other_net[] = PART("/root/A") "L Q 38.1 25.4\n";

static const char two_flags[] = PART("/root") "L GND 38.1 25.4\nL V5 139.7 25.4\n"
    "X" SUPPLY("T:F", "PWR_FLAG", "38.1 25.4 0") "\n"
    "X" SUPPLY("T:F", "PWR_FLAG", "139.7 25.4 0") "\n" INDEX_OF_R9;

static const Hierarchy hierarchies[] = {
    /* A name of a higher sheet is not on the sheet of the index. */
    {SHEET_A PIN_NAME("AUX"), own_index, "", "/root/A", "/AUX", "IN", ""},
    {SHEET_A PIN_NAME("AUX"), own_index, "", "/root/A", "/AUX", "/AUX", ""},
    {SHEET_A PIN_NAME("AUX"), own_index, "", "/root/A", "/AUX", "AUX", "stale_index 1"},
    /* The pin of the child sheet is on another net than R9. */
    {SHEET_A PIN_NAME("AUX") INDEX_OF_R9, other_net, "", "/root/A", "/A/Q", "IN", "stale_index 1"},
    {SHEET_A PIN_NAME("AUX") INDEX_OF_R9, no_port, "", "/root/A", "V5", "AUX", "stale_index 1"},
    {two_nets, other_net, "", "/root/A", "/IN", "AUX", "stale_index 1"},
    /* The sheet of R9 has only the name of the pin of its child sheet. */
    {deep_root, PART("/root/A") "S G g.kicad_sch 38.1 20.32\nI PB 38.1 25.4\nE /root 4\n",
     "P PB 38.1 25.4\n" GLOBAL("V5", "38.1 25.4"), "/root/A", "V5", "PB", ""},
    /* Two files in sequence have the same name. */
    {SHEET_A PIN_NAME("VA") "S C g.kicad_sch 152.4 101.6\nI IN 152.4 106.68\nE /root 5\nL VB 152.4 106.68\n" INDEX_OF_R9,
     "P IN 38.1 25.4\n", PART("/root/C") "P IN 38.1 25.4\n", "/root/C", "V9", "VB", ""},
    /* A sheet pin has the name of another net on the root sheet. */
    {two_nets, one_port, "", "/root/A", "/AUX", "AUX", ""},
    {two_nets, one_port, "", "/root/A", "/AUX", "IN", "stale_index 1"},
    {two_supplies, one_port, "", "/root/A", "V3", "V3", ""},
    {two_supplies, one_port, "", "/root/A", "V3", "IN", "stale_index 1"},
    /* A global name joins the sheets, and KiCad uses the other one. */
    {other_global, two_globals, "", "/root/A", "AA", "G2", ""},
    {other_global, two_globals, "", "/root/A", "AA", "VIN", ""},
    {SHEET_A OTHER_NAME("G2") INDEX_OF_R9, two_globals, "", "/root/A", "AA", "G2", "stale_index 1"},
    {power_root, power_child, "", "/root/A", "AA", "VIN", ""},
    /* A power symbol for one sheet does not join them. */
    {local_root, local_child, "", "/root/A", "/A/V5", "/A/V5", ""},
    {local_root, local_child, "", "/root/A", "/A/V5", "VIN", "stale_index 1"},
    {local_root, local_child, "", "/root/A", "/A/V5", "V5", "stale_index 1"},
    /* Two power flags do not join their nets. */
    {two_flags, "", "", "/root", "/GND", "GND", ""},
    {two_flags, "", "", "/root", "/GND", "V5", "stale_index 1"},
    /* A label and a port with one name are one net. */
    {deep_root, PART("/root/A") "L IN 38.1 25.4\nP IN 38.1 25.4\n" GLOBAL("V5", "38.1 25.4"), "", "/root/A", "V5", "VIN", ""},
    /* The sheet of R9 is two levels below the index. */
    {deep_root, deep_child, deep_leaf, "/root/A/G", "V5", "VIN", ""},
    {deep_root, deep_child, deep_leaf, "/root/A/G", "V5", "PB", ""},
    {deep_root, deep_child, deep_leaf, "/root/A/G", "V5", "V9", "stale_index 1"},
    /* Two uses of a file go to two nets of the root sheet. */
    {two_uses, use_b, "", "/root/B", "/VB", "VB", ""},
    {two_uses, use_b, "", "/root/B", "/VB", "VA", "stale_index 1"},
    /* The index is on a sheet with two uses, above the sheet of R9. */
    {SHEET_A SHEET_B, SHEET_G PIN_NAME("MID") INDEX_OF_R9, PART("/root/B/G") "P PB 38.1 25.4\n", "/root/B/G", "/B/MID", "MID", ""},
    /* Two wires of one sheet with one label are one net. */
    {PART("/root") "L N1 38.1 25.4\nL N1 139.7 25.4\nL N2 139.7 25.4\n" INDEX_OF_R9, "", "", "/root", "V9", "N2", ""},
    /* The drawing does not say which net of a bus a pin has. */
    {SHEET_A OTHER_NAME("D0") INDEX_OF_R9, PART("/root/A") "L D0 38.1 25.4\n", "", "/root/A", "/D0", "D0", ""},
    {SHEET_A OTHER_NAME("D0") INDEX_OF_R9, PART("/root/A") "L D0 38.1 25.4\n", "", "/root/A", "/A/D0", "D0", "stale_index 1"},
    /* A global label in both uses joins the nets of both. */
    {two_uses, PART("/root/B") "P IN 38.1 25.4\n" GLOBAL("V5", "38.1 25.4"), "", "/root/B", "V5", "VA", ""},
    /* A child that joins two ports joins two nets of the root sheet. */
    {SHEET_A PIN_NAME("X1") "S C g.kicad_sch 152.4 101.6\nI P1 152.4 111.76\nI P2 152.4 106.68\nE /root 5\nL X2 152.4 106.68\n" INDEX_OF_R9,
     "", PART("/root/C") "P P1 38.1 25.4\nP P2 38.1 25.4\n", "/root/C", "V9", "X2", ""},
    {SHEET_A PIN_NAME("X1") "S C g.kicad_sch 152.4 101.6\nI P1 152.4 111.76\nI P2 152.4 106.68\nE /root 5\nL X3 152.4 111.76\n" INDEX_OF_R9,
     "", PART("/root/C") "P P1 38.1 25.4\nP P2 38.1 25.4\n", "/root/C", "V9", "X3", ""},
};

/* Read all sheets in the order of a review, with R9 on the sheet. A second pin
 * of the netlist is the first one of the root sheet, before R9. */
static bool join_sheets(const char *path, bool two)
{
    const int instance = cp_drawings_instance(&drawings, path);
    size_t net = 0U;
    size_t second = 0U;
    const size_t pin = two && instance == 0 ? 1U : 0U;
    cp_drawings_nets(&drawings);
    for (size_t k = 0U; k < drawings.file_count; ++k) {
        if (!cp_drawings_load(&drawings, k) || !cp_drawings_joins(&drawings, k)) {
            failures++;
        }
        net = instance >= 0 && drawings.instances[instance].file == k
            ? cp_drawings_joined(pin) : net;
        second = k == 0U ? cp_drawings_joined(0U) : second;
    }
    const CpRvSpot spot = {instance, 0, 0, instance >= 0, net};
    drawings.spots[0] = spot;
    const CpRvSpot other = {0, 0, 0, true, second};
    drawings.spots[1] = other;
    return cp_drawings_groups(&drawings);
}

/* Write a sheet with the stated name in its table. */
static void write_index_sheet(const char *name, const char *uuid,
                              const char *text_of_sheet, const char *stated)
{
    static char body[TEXT_CAP];
    const char *at = strstr(text_of_sheet, "%s");
    (void)snprintf(body, sizeof body, "%.*s%s%s",
                   at == NULL ? 0 : (int)(at - text_of_sheet), text_of_sheet,
                   at == NULL ? "" : stated,
                   at == NULL ? text_of_sheet : &at[2]);
    write_sheet(name, uuid, body);
}

static void check_hierarchy(const Hierarchy *h, const char *other,
                            const char *label)
{
    static const End pin[] = {{0U, "1", false}};
    static const End second[] = {{1U, "1", false}};
    write_sheet("g.kicad_sch", "g", h->below);
    write_index_sheet("c.kicad_sch", "c", h->child, h->stated);
    next_uuid = 0U;
    write_index_sheet("t.kicad_sch", "root", h->root, h->stated);
    (void)scan();
    cp_snap_reset(snapshot());
    add_part("R9", true);
    add_net(h->net, pin, 1U);
    if (other != NULL) {
        add_part("R8", true);
        add_net(other, second, 1U);
    }
    if (!join_sheets(h->path, other != NULL) || !drawings.spots[0].placed) {
        failures++;
    }
    drawings.finding_count = 0U;
    for (size_t k = 0U; k < drawings.file_count; ++k) {
        if (cp_drawings_load(&drawings, k)) {
            cp_drawings_indexes(&drawings, k);
        }
    }
    check_text(found(), h->found, label);
}

static void test_sheet_names(void)
{
    for (size_t i = 0U; i < sizeof hierarchies / sizeof hierarchies[0]; ++i) {
        char label[64];
        (void)snprintf(label, sizeof label, "hierarchy %zu %s", i,
                       hierarchies[i].stated);
        check_hierarchy(&hierarchies[i], NULL, label);
    }
}

/* R8 is on the root sheet and on another net than R9. KiCad does not join all
 * nets that have one global name: the name of the port or of the other global
 * label can win. */
#define PART_8 "R R8 139.7 29.21 /root 145\n"
#define V3_V5(index) PART_8 "X" POWER("V5", "139.7 25.4 0") "\n" SHEET_A \
    "X" POWER("V3", "76.2 106.68 0") "\n" index

static void test_two_nets(void)
{
    static const char child[] = PART("/root/A") "P IN 38.1 25.4\nX" POWER("V5", "38.1 25.4 0") "\n";
    static const char variable[] = PART("/root/A") "P IN 38.1 25.4\n" GLOBAL("${SHEETNAME}_V", "38.1 25.4");
    static const char two_powers[] = PART_8 "R R9 76.2 110.49 /root 45\nX" POWER("V5", "139.7 25.4 0") "\n" SHEET_A
        "X" POWER("V3", "76.2 106.68 0") "\n";
    static const char pin_v5[] = PART_8 "R R9 76.2 110.49 /root 45\nX" POWER("V5", "139.7 25.4 0") "\n"
        "S A c.kicad_sch 101.6 101.6\nI V5 101.6 106.68\nE /root 2\nW 76.2 106.68 101.6 106.68\nX" POWER("V3", "76.2 106.68 0") "\n";
    static const char uses[] = PART_8 "L VB 139.7 25.4\nW 139.7 25.4 139.7 12.7\nW 139.7 12.7 63.5 12.7\n"
        "W 63.5 12.7 63.5 157.48\nW 63.5 157.48 76.2 157.48\n" SHEET_A SHEET_B PIN_NAME("VA") INDEX_OF_R9;
    static const struct {
        Hierarchy h;
        const char *other;
    } cases[] = {
        {{V3_V5(INDEX_OF("R9")), child, "", "/root/A", "V3", "V3", ""}, "V5"},
        {{V3_V5(INDEX_OF("R9")), child, "", "/root/A", "V3", "V5", "stale_index 1"}, "V5"},
        {{V3_V5(INDEX_OF("R8")), child, "", "/root/A", "V3", "V5", ""}, "V5"},
        {{V3_V5(INDEX_OF("R8")), child, "", "/root/A", "V3", "V3", "stale_index 1"}, "V5"},
        /* A wire of the child sheet without a pin: the port decides, and not
         * the global name. */
        {{two_powers, "P IN 38.1 25.4\nX" POWER("V5", "38.1 25.4 0") "\n" INDEX_OF("R9"), "", "/root", "V3", "V5", ""}, "V5"},
        {{two_powers, "P IN 38.1 25.4\nX" POWER("V5", "38.1 25.4 0") "\n" INDEX_OF("R8"), "", "/root", "V3", "V5", "stale_index 1"}, "V5"},
        /* The port and the power symbol of the child sheet are one net. */
        {{pin_v5, "P V5 38.1 25.4\nX" POWER("V5", "139.7 25.4 0") "\n" INDEX_OF("R9"), "", "/root", "V3", "V5", ""}, "V5"},
        {{pin_v5, "P V5 38.1 25.4\nX" POWER("V5", "139.7 25.4 0") "\n" INDEX_OF("R8"), "", "/root", "V3", "V5", "stale_index 1"}, "V5"},
        /* KiCad can give two names of one sheet to two nets. */
        {{PART_8 "L N1 139.7 25.4\n" GLOBAL("N3", "139.7 25.4") "L N1 38.1 25.4\nL N4 38.1 25.4\n" PART("/root") INDEX_OF("R9"), "", "", "/root", "/N1", "N1", ""}, "N3"},
        {{PART_8 "L N1 139.7 25.4\n" GLOBAL("N3", "139.7 25.4") "L N1 38.1 25.4\nL N4 38.1 25.4\n" PART("/root") INDEX_OF("R8"), "", "", "/root", "/N1", "N3", ""}, "N3"},
        {{PART_8 "L N1 139.7 25.4\n" GLOBAL("N3", "139.7 25.4") "L N1 38.1 25.4\nL N4 38.1 25.4\n" PART("/root") INDEX_OF("R9"), "", "", "/root", "/N1", "N3", "stale_index 1"}, "N3"},
        {{PART_8 "L N1 139.7 25.4\n" GLOBAL("N3", "139.7 25.4") "L N1 38.1 25.4\nL N4 38.1 25.4\n" PART("/root") INDEX_OF("R8"), "", "", "/root", "/N1", "N4", "stale_index 1"}, "N3"},
        /* One text of a global label is another name in each use. */
        {{uses, variable, "", "/root/A", "A_V", "VA", ""}, "B_V"},
        {{uses, variable, "", "/root/A", "A_V", "VB", "stale_index 1"}, "B_V"},
        /* A sheet pin without a port names a net, and a power symbol has the
         * same name on another net. */
        {{PART_8 "W 139.7 25.4 139.7 12.7\nW 139.7 12.7 63.5 12.7\nW 63.5 12.7 63.5 106.68\n"
          "W 63.5 106.68 76.2 106.68\n" SHEET_A "X" POWER("IN", "139.7 50.8 0") "\n" INDEX_OF("R8"),
          PART("/root/A") "L Q 38.1 25.4\n", "", "/root/A", "/A/Q", "IN", "stale_index 1"}, "/IN"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char label[64];
        (void)snprintf(label, sizeof label, "two nets %zu %s", i,
                       cases[i].h.stated);
        check_hierarchy(&cases[i].h, cases[i].other, label);
    }
}

/* The list has a name one time for each net of the sheet. */
static void test_name_count(void)
{
    (void)scan_body("L N1 25.4 25.4\nL N1 50.8 25.4\nL N1 25.4 25.4\nL N1 50.8 25.4\n");
    cp_drawings_nets(&drawings);
    if (!cp_drawings_load(&drawings, 0U) || !cp_drawings_joins(&drawings, 0U)) {
        failures++;
    }
    check_count(drawings.files[0].name_count, 2U, "names of two nets");
}

/* Many uses of a sheet with many names are more than the list of all sheets. */
static void test_name_limit(void)
{
    static char body[TEXT_CAP];
    size_t at = 0U;
    for (unsigned i = 0U; i < 4200U; ++i) {
        at += (size_t)snprintf(&body[at], sizeof body - at,
                               "L N%u 25.4 25.4\n", i);
    }
    write_sheet("c.kicad_sch", "c", body);
    at = 0U;
    for (unsigned i = 0U; i < 255U; ++i) {
        at += (size_t)snprintf(&body[at], sizeof body - at,
            "S S%u c.kicad_sch 50.8 50.8\nE /root %u\n", i, i + 2U);
    }
    (void)scan_body(body);
    check_count(drawings.instance_count, 256U, "uses of a sheet");
    cp_snap_reset(snapshot());
    check_count(join_sheets("/root/S1", false) ? 1U : 0U, 0U, "too many names");
    check_text(drawings.error.reason, "limit_exceeded", "too many names");
}

/* Pins at one place are open together, or one mark is for all of them. */
static void test_stack(void)
{
    static char body[TEXT_CAP];
    (void)snprintf(body, sizeof body, "%.*s1\\n2\\n3\\n4\\n5\\n6\\n7%.*sSENSE\\nopen\\nopen%s",
                   (int)(strstr(table, "1\\n2") - table), table,
                   (int)(strstr(table, "SENSE") - strstr(table, "\\n5") - 3),
                   strstr(table, "\\n5") + 3, strstr(table, "SENSE") + 5);
    stacked = true;
    check_text(index_found(body), "", "open pins at one place");
    check_count(drawings.open_pins, 3U, "open pins at one place");
    stacked = false;
}

/* The page of a finding of KiCad in a file with two uses. */
static void test_rule_places(void)
{
    static const struct {
        const char *uuid;
        const char *text;
        bool here[3];
    } items[] = {
        {"x", "Symbol U7 Pin 1 [Passive, Line]", {false, true, false}},
        {"x", "Symbol U8 [U]", {false, false, true}},
        /* U80 is not U8, so the use is not known. */
        {"x", "Symbol U80 [U]", {false, true, true}},
        {"y", "Label 'U7'", {false, true, true}},
        {"z", "Symbol U7", {true, false, false}},
    };
    write_sheet("c.kicad_sch", "c",
        "X(symbol (lib_id \"T:U\") (at 38.1 25.4 0) (unit 1) (uuid \"x\")"
        " (instances (project \"t\" (path \"/root/A\" (reference \"U7\") (unit 1))"
        " (path \"/root/B\" (reference \"U8\") (unit 1)))))\n"
        "X(label \"U7\" (at 50.8 50.8 0) (uuid \"y\"))");
    (void)scan_body("S A c.kicad_sch 50.8 50.8\nE /root 2\n"
                    "S B c.kicad_sch 101.6 50.8\nE /root 3");
    CpSnapshot *s = snapshot();
    cp_snap_reset(s);
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        CpSnapFinding *finding = cp_snap_add_finding(s);
        CpSnapItem *item = cp_snap_add_item(s);
        if (finding == NULL || item == NULL) {
            failures++;
            return;
        }
        finding->sheet = cp_snap_store(s, "/root");
        finding->items.start = i;
        finding->items.count = 1U;
        item->uuid = cp_snap_store(s, items[i].uuid);
        item->text = cp_snap_store(s, items[i].text);
    }
    cp_drawings_rules_start(&drawings);
    for (size_t i = 0U; i < drawings.file_count; ++i) {
        if (!cp_drawings_load(&drawings, i)) {
            failures++;
        }
        cp_drawings_place_rules(&drawings, i);
    }
    for (size_t i = 0U; i < sizeof items / sizeof items[0]; ++i) {
        for (size_t k = 0U; k < 3U; ++k) {
            check_count(cp_drawings_rule_here(&drawings, i, k) ? 1U : 0U,
                        items[i].here[k] ? 1U : 0U, items[i].text);
        }
    }
}

static void test_names(void)
{
    static const struct {
        const char *name;
        const char *stated;
        bool same;
    } names[] = {
        {"/OUT", "OUT", true}, {"/A/OUT", "OUT", true},
        {"/A/OUT", "A/OUT", true}, {"/A/OUT", "/A/OUT", true},
        {"/A/OUT", "/OUT", false}, {"/OUT", "UT", false},
        {"/OUT/A", "OUT{slash}A", true}, {"/A/~{EN/X}", "~{EN{slash}X}", true},
        {"/A/~{EN{slash}X}", "~{EN/X}", true}, {"/OUT", "OUTER", false},
        {"/OUTER", "OUT", false}, {"/A{slas", "A/", false}};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        checks++;
        if (cp_drawings_net_is(names[i].name, names[i].stated)
            != names[i].same) {
            failures++;
            (void)fprintf(stderr, "FAIL name %s: %s\n", names[i].name,
                          names[i].stated);
        }
    }
}

/* A table that continues at the right, and one with two texts in a column. */
static void test_long_index(void)
{
    static const char beside[] =
        "T 25.4 25.4 1.27 Pins of U1, page 1: the part with the most connected pins\n"
        "T 25.4 27.94 1.27 Pin\nT 33.02 27.94 1.27 Function\n"
        "T 45.72 27.94 1.27 Net\nT 63.5 27.94 1.27 Goes to\n"
        "T 25.4 30.48 1.27 1\\n2\nT 45.72 30.48 1.27 VCC\\nOUT\n"
        "T 63.5 30.48 1.27 power\\nR1.2 p1\n"
        "T 101.6 27.94 1.27 Pin\nT 109.22 27.94 1.27 Function\n"
        "T 121.92 27.94 1.27 Net\nT 139.7 27.94 1.27 Goes to\n"
        "T 101.6 30.48 1.27 3\\n4\nT 121.92 30.48 1.27 not used\\nopen\n"
        "T 101.6 34.544 1.27 5\nT 121.92 34.544 1.27 SENSE\n"
        "T 139.7 34.544 1.27 ";
    static char body[TEXT_CAP];
    (void)snprintf(body, sizeof body, "%sR2.2 p1 (not fitted)", beside);
    check_text(index_found(body), "", "long index");
    (void)snprintf(body, sizeof body, "%sR2.2 p1", beside);
    check_text(index_found(body), "stale_index 1", "last line of a long index");
}

static void test_counts(void)
{
    (void)index_found(table);
    check_count(drawings.open_pins, 1U, "open pins");
    check_count(drawings.unfitted, 1U, "unfitted parts");
    check_text(cp_snap_text(snapshot(),
                            snapshot()->pins[drawings.open_list[0]].number), "4",
               "open pin");
    check_text(cp_drawings_net_label(&drawings, 0U), "/VCC", "name of a net");
    check_text(cp_drawings_net_label(&drawings, 2U), "", "name for a marked pin");
    check_text(cp_drawings_net_label(&drawings, 3U), "", "name for an open pin");
}

/* Facts of a person */

typedef struct {
    const char *label;
    const char *members;
    /* A reason of a refusal, or the findings. */
    const char *found;
} Facts;

static const Facts facts[] = {
    {"nothing stated", "", ""},
    {"paper", ",\"print_paper\":\"A4\"", ""},
    {"other paper", ",\"print_paper\":\"Letter\"", "invalid_value"},
    {"connector", ",\"connectors\":[{\"reference\":\"U1\",\"view\":\"front\",\"pins\":[{\"pin\":\"1\",\"net\":\"VCC\",\"socket\":\"A1\",\"source\":\"DS\",\"status\":\"verified\"}]}]", ""},
    {"full name of a net", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"5\",\"net\":\"/A/SENSE\"}]}]", ""},
    {"wrong net", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"1\",\"net\":\"OUT\"}]}]", "fact_conflict 1"},
    {"wrong pin", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"9\"}]}]", "fact_without_object 1"},
    {"wrong part", ",\"connectors\":[{\"reference\":\"J9\"}]", "fact_without_object 1"},
    {"test point", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"2\",\"test_point\":\"R1\"}]}]", ""},
    {"test point of another net", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"2\",\"test_point\":\"R2\"}]}]", "fact_conflict 1"},
    {"no test point", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"2\",\"test_point\":\"TP1\"}]}]", "fact_without_object 1"},
    {"net", ",\"nets\":[{\"net\":\"SENSE\",\"range\":\"0 to 5 V\"}]", ""},
    {"wrong name of a net", ",\"nets\":[{\"net\":\"SENS\",\"range\":\"5 V\"}]", "fact_without_object 1"},
    {"net two times", ",\"nets\":[{\"net\":\"SENSE\",\"range\":\"5 V\"},{\"net\":\"SENSE\",\"range\":\"3 V\"}]", "duplicate_item"},
    {"two names of a net", ",\"nets\":[{\"net\":\"SENSE\",\"range\":\"5 V\"},{\"net\":\"/A/SENSE\",\"range\":\"3 V\"}]", "fact_conflict 1"},
    {"paper of the USA", ",\"print_paper\":\"USLetter\"", ""},
    {"net without a range", ",\"nets\":[{\"net\":\"SENSE\"}]", "missing_field"},
    {"verified without a source", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"1\",\"status\":\"verified\"}]}]", "missing_field"},
    {"disputed without a reason", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"1\",\"status\":\"disputed\"}]}]", "missing_field"},
    {"reason without disputed", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"1\",\"dispute\":\"x\"}]}]", "missing_field"},
    {"other status", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"1\",\"status\":\"good\"}]}]", "invalid_value"},
    {"pin two times", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"1\"},{\"pin\":\"1\"}]}]", "duplicate_item"},
    {"part two times", ",\"connectors\":[{\"reference\":\"U1\"},{\"reference\":\"U1\"}]", "duplicate_item"},
    {"unknown member", ",\"score\":5", "unsupported_field"},
    {"unknown member of a pin", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"1\",\"colour\":\"red\"}]}]", "unsupported_field"},
    {"number", ",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":1}]}]", "malformed_field"},
    {"object", ",\"connectors\":{}", "malformed_field"},
    {"empty text", ",\"connectors\":[{\"reference\":\"U1\",\"view\":\"\"}]", "invalid_value"},
    {"two lines", ",\"connectors\":[{\"reference\":\"U1\",\"view\":\"a\\nb\"}]", "invalid_value"},
    {"text after the end", "}{", "malformed_facts"},
};

static const char *read_facts(const char *content)
{
    char path[CP_PATH_CAP];
    if (!write_file("facts.json", content, strlen(content))
        || !cp_path_join(path, folder, "facts.json")) {
        return "cannot write";
    }
    start();
    add_netlist();
    if (!cp_drawings_facts_load(&drawings, path)) {
        return drawings.error.reason[0] == '\0' ? "no reason"
                                              : drawings.error.reason;
    }
    cp_drawings_facts_join(&drawings);
    cp_drawings_facts_count(&drawings);
    return found();
}

static void test_facts(void)
{
    static char content[TEXT_CAP];
    for (size_t i = 0U; i < sizeof facts / sizeof facts[0]; ++i) {
        (void)snprintf(content, sizeof content,
                       "{\"schema\":\"copperline.review-facts.v1\"%s}",
                       facts[i].members);
        check_text(read_facts(content), facts[i].found, facts[i].label);
    }
    check_text(read_facts("{\"schema\":\"copperline.part.v1\"}"),
               "unsupported_schema", "other schema");
    check_text(read_facts("{}"), "unsupported_schema", "no schema");
    /* Five pins with five unknown facts each and the view. One is stated. */
    (void)read_facts("{\"schema\":\"copperline.review-facts.v1\",\"connectors\":[{\"reference\":\"U1\",\"pins\":[{\"pin\":\"1\",\"socket\":\"A1\"},{\"pin\":\"2\",\"status\":\"disputed\",\"dispute\":\"two lists\"}]}]}");
    check_count(drawings.unknown_facts, 25U, "unknown facts");
    check_count(drawings.disputed_facts, 1U, "disputed facts");
    drawings.has_netlist = false;
    cp_drawings_facts_count(&drawings);
    check_count(drawings.unknown_facts, 0U, "unknown facts without a netlist");
    check_count(drawings.disputed_facts, 1U,
                "disputed facts without a netlist");
    drawings.facts.print_paper[0] = '\0';
    /* A connector without a statement is unknown and not absent. */
    checks++;
    if (!cp_drawings_is_connector("J1") || !cp_drawings_is_connector("CN12")
        || cp_drawings_is_connector("JP") || cp_drawings_is_connector("Q1")
        || !cp_drawings_is_test_point("TP3")) {
        failures++;
        (void)fprintf(stderr, "FAIL kinds of parts\n");
    }
}

/* Black and white */
static void test_colours(void)
{
    static const struct {
        const char *text;
        bool good;
    } cases[] = {
        {"<svg><g style=\"fill:#000000; stroke:#FFFFFF\"/></svg>", true},
        {"<svg><g style=\"fill:#8a8A8a\"/></svg>", true},
        {"<svg><g style=\"fill:#000000; stroke:#840000\"/></svg>", false},
        {"<svg><g style=\"fill:#0000\"/></svg>", false},
        {"<svg><g style=\"fill:#0000", false},
        {"<svg><image href=\"data:\"/></svg>", false},
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        checks++;
        if (cp_drawings_is_monochrome(cases[i].text,
                                      strlen(cases[i].text))
            != cases[i].good) {
            failures++;
            (void)fprintf(stderr, "FAIL colour %zu\n", i);
        }
    }
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        return 2;
    }
    folder = argv[1];
    write_sheet("c.kicad_sch", "c", "P IN 38.1 38.1");
    run_cases(contacts, sizeof contacts / sizeof contacts[0]);
    run_cases(areas, sizeof areas / sizeof areas[0]);
    run_cases(links, sizeof links / sizeof links[0]);
    test_children();
    test_units();
    test_paper();
    test_full_list();
    test_damage();
    test_index();
    test_index_names();
    test_sheet_names();
    test_two_nets();
    test_name_count();
    test_name_limit();
    test_long_index();
    test_counts();
    test_stack();
    test_names();
    test_rule_places();
    test_facts();
    test_colours();
    if (failures == 0) {
        (void)printf("PASS review (%d checks)\n", checks);
    }
    return failures == 0 ? 0 : 1;
}
