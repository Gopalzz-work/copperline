/* The drawing checks of a review, without KiCad: the reader of the sheets, the
 * links, the references, the contacts, the areas of the texts, the pin index
 * and the facts file. The argument is an empty directory for the test files. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "../src/review.h"
#include "../src/text.h"

enum { TEXT_CAP = 262144, LINE_CAP = 1024, WORDS = 8 };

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
static CpReview review;
static char text[TEXT_CAP];
static size_t used;
static unsigned next_uuid;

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
    " (number \"2\" (effects (font (size 1.27 1.27))))))))\n";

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
        uuid, "\") (paper \"A4\")\n", library, NULL});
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
    review.context = &context;
    review.file_count = 0U;
    review.link_count = 0U;
    review.reference_count = 0U;
    review.instance_count = 0U;
    review.finding_count = 0U;
    review.error_total = 0U;
    review.warning_total = 0U;
    review.word_used = 1U;
    review.words[0] = '\0';
    review.subject[0] = '\0';
    cp_error_clear(&review.error);
    if (!cp_copy(review.root_dir, sizeof review.root_dir, folder)
        || !cp_copy(review.project, sizeof review.project, "t")) {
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
        for (size_t i = 0U; i < review.finding_count; ++i) {
            count += (size_t)review.findings[i].rule == rule ? 1U : 0U;
        }
        if (count > 0U) {
            cp_text_add(&list, list.len == 0U ? "" : ", ");
            cp_text_add(&list, cp_review_rule((CpRvRule)rule)->code);
            cp_text_char(&list, ' ');
            cp_text_uint(&list, (unsigned long long)count);
        }
    }
    return out;
}

static const char *scan(void)
{
    start();
    if (!cp_review_scan(&review)) {
        return review.error.reason;
    }
    cp_review_links(&review);
    cp_review_references(&review);
    return found();
}

static const char *scan_body(const char *body)
{
    next_uuid = 0U;
    write_sheet("t.kicad_sch", "root", body);
    return scan();
}

/* Contacts. The grid is 1.27 mm. */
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
};

/* Texts have a height of 1.27 mm, and a letter is about 1.1 mm wide. */
static const Case areas[] = {
    {"two notes", "T 25.4 25.4 1.27 Alpha\nT 25.4 30.48 1.27 Beta", ""},
    {"notes at one place", "T 25.4 25.4 1.27 Alpha\nT 26.67 25.4 1.27 Beta",
     "text_overlap 1"},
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
};

/* Links and references of one sheet. */
static const Case links[] = {
    {"link to this page", "H 25.4 25.4 1 Alpha", ""},
    {"link to no page", "H 25.4 25.4 7 Alpha", "broken_page_link 1"},
    {"missing file", "S A none.kicad_sch 50.8 50.8\nE /root 2",
     "broken_sheet_link 1"},
    {"file outside", "S A ../t.kicad_sch 50.8 50.8\nE /root 2",
     "broken_sheet_link 1"},
    {"sheet below itself", "S A t.kicad_sch 50.8 50.8\nE /root 2",
     "recursive_sheet"},
    {"two parts", "R R1 38.1 29.21 /root 45\nR R2 63.5 29.21 /root 70", ""},
    {"same reference", "R R1 38.1 29.21 /root 45\nR R1 63.5 29.21 /root 70",
     "repeated_reference 1"},
    {"three times", "R R1 38.1 29.21 /root 45\nR R1 63.5 29.21 /root 70\nR R1 88.9 29.21 /root 95",
     "repeated_reference 2"},
    {"no number", "R R? 38.1 29.21 /root 45", "no_reference 1"},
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
    check_count(review.instance_count, 3U, "uses");
    check_text(cp_review_word(&review, review.instances[2].place), "/B/",
               "place of a use");
    check_text(cp_review_page(&review, 2U), "3", "page of a use");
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
    return &review.check.sides[0].snapshot;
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

static void add_netlist(void)
{
    static const End supply[] = {{0U, "1", false}, {1U, "1", false},
                                 {2U, "1", false}};
    static const End output[] = {{0U, "2", false}, {1U, "2", false}};
    static const End marked[] = {{0U, "3", true}};
    static const End loose[] = {{0U, "4", false}};
    static const End sense[] = {{0U, "5", false}, {2U, "2", false}};
    cp_snap_reset(snapshot());
    add_part("U1", true);
    add_part("R1", true);
    add_part("R2", false);
    add_net("/VCC", supply, 3U);
    add_net("/OUT", output, 2U);
    add_net("unconnected-(U1-Pad3)", marked, 1U);
    add_net("Net-(U1-Pad4)", loose, 1U);
    add_net("/A/SENSE", sense, 2U);
    cp_review_nets(&review);
    for (size_t i = 0U; i < snapshot()->pin_count; ++i) {
        const CpRvSpot spot = {0, 25400000, 25400000, true};
        review.spots[i] = spot;
    }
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

/* The findings of the index of the sheet that is in the map. */
static const char *index_found(const char *body)
{
    const char *drawn = scan_body(body);
    if (review.error.status != CP_STATUS_OK) {
        return drawn;
    }
    review.finding_count = 0U;
    add_netlist();
    cp_review_indexes(&review, 0U);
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
    (void)snprintf(body, sizeof body, "%s\nW 25.4 63.5 50.8 63.5\nL SENSE 38.1 63.5\nL FEEDBACK 25.4 63.5",
                   table);
    char *name = strstr(body, "open\\nSENSE");
    if (name != NULL) {
        (void)memmove(&name[6 + 8], &name[6 + 5], strlen(&name[6 + 5]) + 1U);
        (void)memcpy(&name[6], "FEEDBACK", 8U);
    }
    check_text(index_found(body), "", "second name of a net");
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
    check_count(review.open_pins, 1U, "open pins");
    check_count(review.unfitted, 1U, "unfitted parts");
    check_text(cp_snap_text(snapshot(),
                            snapshot()->pins[review.open_list[0]].number), "4",
               "open pin");
    check_text(cp_review_net_tail("/A/~{EN{slash}X}"), "~{EN{slash}X}",
               "slash in an overline");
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
    if (!cp_review_facts_load(&review, path)) {
        return review.error.reason;
    }
    cp_review_facts_join(&review);
    cp_review_facts_count(&review);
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
    check_count(review.unknown_facts, 25U, "unknown facts");
    check_count(review.disputed_facts, 1U, "disputed facts");
    /* A connector without a statement is unknown and not absent. */
    checks++;
    if (!cp_review_is_connector("J1") || !cp_review_is_connector("CN12")
        || cp_review_is_connector("JP") || cp_review_is_connector("Q1")
        || !cp_review_is_test_point("TP3")) {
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
    } drawings[] = {
        {"<svg><g style=\"fill:#000000; stroke:#FFFFFF\"/></svg>", true},
        {"<svg><g style=\"fill:#8a8A8a\"/></svg>", true},
        {"<svg><g style=\"fill:#000000; stroke:#840000\"/></svg>", false},
        {"<svg><g style=\"fill:#0000\"/></svg>", false},
        {"<svg><g style=\"fill:#0000", false},
        {"<svg><image href=\"data:\"/></svg>", false},
    };
    for (size_t i = 0U; i < sizeof drawings / sizeof drawings[0]; ++i) {
        checks++;
        if (cp_review_is_monochrome(drawings[i].text,
                                    strlen(drawings[i].text))
            != drawings[i].good) {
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
    run_cases(contacts, sizeof contacts / sizeof contacts[0]);
    run_cases(areas, sizeof areas / sizeof areas[0]);
    run_cases(links, sizeof links / sizeof links[0]);
    test_children();
    test_damage();
    test_index();
    test_long_index();
    test_counts();
    test_facts();
    test_colours();
    if (failures == 0) {
        (void)printf("PASS review (%d checks)\n", checks);
    }
    return failures == 0 ? 0 : 1;
}
