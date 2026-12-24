#include <stdio.h>
#include <string.h>
#include <time.h>
#include "../src/check.h"
#include "../src/kicad_run.h"
#include "../src/schem_symbol.h"
#include "../src/text.h"

/* The expectation file, the objects of a sheet file and the small functions of
 * the adapters for a check. */
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot first; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot second; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpExpectation origin; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpExpectWork work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCompareWork compare_work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpComparison result; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMarks before; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMarks after; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char file[65536]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char other[65536]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

static void build(CpSnapshot *s)
{
    cp_snap_reset(s);
    s->all_fields = true;
    s->has_findings = true;
    CpSnapSheet *sheet = cp_snap_add_sheet(s);
    sheet->path = cp_snap_store(s, "/r");
    sheet->name = cp_snap_store(s, "Main \xc3\xa9");
    sheet->file = cp_snap_store(s, "a.kicad_sch");
    for (size_t i = 0U; i < 2U; ++i) {
        CpSnapComponent *part = cp_snap_add_component(s);
        CpSnapUnit *unit = cp_snap_add_unit(s);
        CpSnapField *field = cp_snap_add_field(s);
        part->reference = cp_snap_store(s, i == 0U ? "R1" : "R2");
        part->value = cp_snap_store(s, "1\"k");
        part->fitted = (bool)(i == 0U);
        part->in_bom = true;
        unit->path = cp_snap_store(s, i == 0U ? "/r/1" : "/r/2");
        unit->number = 1U;
        field->name = cp_snap_store(s, "MPN");
        field->value = cp_snap_store(s, "X");
        CpSnapNet *net = cp_snap_add_net(s);
        net->name = cp_snap_store(s, i == 0U ? "/OUT \xc3\xa9" : "/GND");
        for (size_t k = 0U; k < 2U; ++k) {
            CpSnapPin *pin = cp_snap_add_pin(s);
            pin->component = i;
            pin->net = i;
            pin->number = cp_snap_store(s, k == 0U ? "A1" : "2");
            pin->type = cp_snap_store(s, "passive");
            pin->no_connect = (bool)(k == 1U);
            s->nets[i].pins++;
        }
    }
    CpSnapFinding *finding = cp_snap_add_finding(s);
    finding->rule = cp_snap_store(s, "pin_not_connected");
    finding->severity = cp_snap_store(s, "error");
    finding->sheet = cp_snap_store(s, "/r");
    finding->state = cp_snap_store(s, "fnv1a64:0000000000000003");
    CpSnapItem *item = cp_snap_add_item(s);
    item->uuid = cp_snap_store(s, "u1");
    item->x = -1270100;
    item->y = 2540000;
    (void)cp_snap_add_ignored(s, "footprint_filter");
    (void)cp_snap_add_setting(s, "rule_severities.pin_to_pin", "ignore");
    (void)cp_snap_add_drawing(s, "a.svg", "fnv1a64:0000000000000001");
}

static size_t write_file(void)
{
    size_t length = 0U;
    cp_expect_reset(&origin);
    (void)cp_copy(origin.kind, sizeof origin.kind, "project");
    (void)cp_copy(origin.project, sizeof origin.project, "demo");
    (void)cp_copy(origin.version, sizeof origin.version, "10.0.8");
    check(cp_expect_add_input(&origin, "a.kicad_sch", "fnv1a64:0000000000000002"),
          "expectation", "input");
    check(cp_expect_write(&first, &origin, &work, file, sizeof file, &length),
          "expectation", "write");
    file[length] = '\0';
    return length;
}

/* Every statement comes back. */
static void test_round_trip(void)
{
    CpError error = {0};
    build(&first);
    const size_t length = write_file();
    char digest[32];
    (void)cp_copy(digest, sizeof digest, origin.digest);
    check(cp_expect_read(file, length, &second, &origin, &work, &error),
          "round trip", error.message);
    check((bool)(cp_text_is(origin.digest, digest)
                 && cp_text_is(origin.kind, "project")
                 && origin.input_count == 1U && second.has_findings
                 && second.all_fields && second.sheet_count == 1U
                 && second.items[0].x == -1270100
                 && cp_text_is(cp_snap_text(&second, second.findings[0].state),
                               "fnv1a64:0000000000000003")
                 && second.setting_count == 1U
                 && cp_text_is(cp_snap_text(&second, second.settings[0].value),
                               "ignore")), "round trip", "members");
    cp_compare_reset(&result, CP_COMPARE_UPGRADE);
    cp_compare_design(&first, &second, &compare_work, &result);
    cp_compare_findings(&first, &second, &compare_work, &result);
    cp_compare_drawings(&first, &second, &compare_work, &result);
    check((bool)(result.count == 0U
                 && result.compared[CP_PART_CONNECTIVITY] == 4U
                 && result.classes[CP_FINDING_UNCHANGED] == 1U),
          "round trip", "comparison");
    /* A statement without findings is not a statement of no findings. */
    first.has_findings = false;
    first.finding_count = 0U;
    first.item_count = 0U;
    const size_t next = write_file();
    check((bool)(cp_expect_read(file, next, &second, &origin, &work, &error)
                 && !second.has_findings), "round trip", "no findings");
}

static size_t change(const char *from, const char *to, bool seal);

/* A file of an earlier version has no connections. It can be read, and the
 * finding is then not the same one. */
static void test_earlier_file(void)
{
    CpError error = {0};
    build(&first);
    (void)write_file();
    const size_t length = change(
        "\"connections\":\"fnv1a64:0000000000000003\",", "", true);
    check((bool)(cp_expect_read(other, length, &second, &origin, &work, &error)
                 && second.findings[0].state == 0U), "earlier file",
          error.reason);
    cp_compare_reset(&result, CP_COMPARE_UPGRADE);
    cp_compare_findings(&second, &first, &compare_work, &result);
    check((bool)(result.classes[CP_FINDING_NEW] == 1U
                 && result.classes[CP_FINDING_FIXED] == 1U), "earlier file",
          "another finding");
}

/* Copy file to other with one change, and give the content its digest again,
 * so that only the reader of the content can find the change. */
static size_t change(const char *from, const char *to, bool seal)
{
    static const char mark[] = "\"content\":";
    const char *at = strstr(file, from);
    check((bool)(at != NULL), "change", from);
    if (at == NULL) {
        return 0U;
    }
    const int length = snprintf(other, sizeof other, "%.*s%s%s",
                                (int)(at - file), file, to,
                                at + strlen(from));
    char *content = strstr(other, mark);
    if (seal && content != NULL && length > 0) {
        char digest[32];
        content += sizeof mark - 1U;
        const size_t start = (size_t)(content - other);
        cp_symbol_hash(content, (size_t)length - start - 3U, digest);
        memcpy(strstr(other, "fnv1a64:"), digest, 24U);
    }
    return length > 0 ? (size_t)length : 0U;
}

static void expect_reason(const char *from, const char *to, bool seal, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *reason)
{
    CpError error = {0};
    const size_t length = change(from, to, seal);
    check(!cp_expect_read(other, length, &second, &origin, &work, &error),
          "refused", to);
    check(cp_text_is(error.reason, reason), to, error.reason);
}

static void test_refused(void)
{
    static const char bad[] = "invalid_expectation";
    static const char *const changes[][2] = {
        {"\"reference\":\"R2\"", "\"reference\":\"R1\""},
        {"\"part\":\"R2\"", "\"part\":\"R9\""},
        {"\"number\":\"2\"", "\"number\":\"A1\""},
        {"\"number\":\"2\"", "\"number\":\"\""},
        {"\"fitted\":true", "\"fitted\":1"},
        {"\"fitted\":true,", ""},
        {"\"fitted\":true", "\"fitted\":true,\"fitted\":true"},
        {"\"in_bom\"", "\"in_board\""},
        {"\"unit\":1", "\"unit\":-1"},
        {"\"kind\":\"project\"", "\"kind\":\"guess\""},
        {"\"nets\":[", "\"nets\":{"},
        {"\"findings\":[", "\"findings\":[7,"},
        {"\"x\":-", "\"x\":\"-"},
        {"\"excluded\":false,", ""},
        {"\"connections\":\"fnv1a64:", "\"connections\":7,\"b\":\"fnv1a64:"},
        {"\"rule_settings\":[", "\"rule_settings\":[7,"},
        {"\"rule_settings\":[", "\"other_settings\":["},
        {"copperline.expectation.v1", "copperline.expectation.v2"}};
    CpError error = {0};
    build(&first);
    const size_t length = write_file();
    const size_t same = change("\"R2\"", "\"R2\"", true);
    check((bool)(same == length
                 && cp_expect_read(other, same, &second, &origin, &work,
                                   &error)), "refused", "the seal of the test");
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        expect_reason(changes[i][0], changes[i][1], true, bad);
    }
    expect_reason("\"MPN\"", "\"MPM\"", false, "expectation_changed");
    for (size_t cut = 0U; cut < length - 2U; cut += 7U) {
        check(!cp_expect_read(file, cut, &second, &origin, &work, &error),
              "refused", "a cut file");
    }
    size_t used = 0U;
    check((bool)(!cp_expect_write(&first, &origin, &work, file, 200U, &used)
                 && !cp_expect_write(&first, &origin, &work, file, 20U, &used)),
          "write", "a small buffer");
    first.overflow = true;
    check(!cp_expect_write(&first, &origin, &work, file, sizeof file, &used),
          "write", "an overflow");
    cp_expect_reset(&origin);
    bool good = true;
    for (size_t i = 0U; i < (size_t)CP_EXPECT_MAX_INPUTS && good; ++i) {
        good = cp_expect_add_input(&origin, "a", "b");
    }
    check((bool)(good && !cp_expect_add_input(&origin, "a", "b")), "input",
          "the budget");
}

static void test_take_findings(void)
{
    build(&first);
    build(&second);
    second.finding_count = 0U;
    second.item_count = 0U;
    second.ignored_count = 0U;
    second.setting_count = 0U;
    second.has_findings = false;
    check((bool)(cp_snap_take_findings(&second, &first)
                 && second.has_findings && second.finding_count == 1U
                 && second.ignored_count == 1U && second.setting_count == 1U
                 && second.items[0].x == -1270100
                 && cp_text_is(cp_snap_text(&second, second.items[0].uuid),
                               "u1")), "findings", "taken");
}

/* Objects of a sheet */

#define ID(digit) "(uuid \"" digit "0000000-0000-4000-8000-000000000001\")"

static const char sheet[] =
    "(kicad_sch (version 20260306) (generator \"x\") " ID("a")
    " (lib_symbols (symbol \"L:R\"))"
    " (wire (pts (xy 1 2) (xy 3 2)) (stroke (width 0)) " ID("1") ")"
    " (junction (at 3 2) (diameter 0) " ID("2") ")"
    " (label \"OUT\" (at 3 2 90) (effects) " ID("3") ")"
    " (no_connect (at 5 5) " ID("4") ")"
    " (symbol (lib_id \"L:R\") (at 10 10 0) (mirror x) (unit 1) " ID("5")
    " (property \"Reference\" \"R1\" (at 0 0 0)) (pin \"1\" " ID("6") "))"
    " (sheet (at 20 20) (size 10 5) " ID("7")
    " (property \"Sheetname\" \"A\" (at 0 0 0))"
    " (pin \"IN\" input (at 20 22 180) " ID("8") "))"
    " (text \"note\" (at 1 1 0) " ID("9") ")"
    " (rule_area (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no)"
    " (polyline (pts (xy 1 1) (xy 2 2)) " ID("d") ")))";

/* The number of differences of one kind after one change of the text. */
static size_t marks_after(const char *from, const char *to, CpDiffKind kind)
{
    const char *at = strstr(sheet, from);
    size_t count = 0U;
    check((bool)(at != NULL), "sheet", from);
    if (at == NULL) {
        return 0U;
    }
    const int length = snprintf(other, sizeof other, "%.*s%s%s",
                                (int)(at - sheet), sheet, to,
                                at + strlen(from));
    check((bool)(cp_marks_read(&before, sheet, sizeof sheet - 1U) == CP_KLIB_OK
                 && cp_marks_read(&after, other, (size_t)length)
                     == CP_KLIB_OK), "sheet", "read");
    cp_compare_reset(&result, CP_COMPARE_UPGRADE);
    cp_marks_check(&after, "a", &result);
    cp_marks_compare(&before, &after, "a", &result);
    for (size_t i = 0U; i < result.stored; ++i) {
        count += result.items[i].kind == kind ? 1U : 0U;
    }
    return count;
}

static void test_marks(void)
{
    static const struct {
        const char *from;
        const char *to;
        CpDiffKind kind;
    } changes[] = {
        {"(at 3 2 90)", "(at 3 2 0)", CP_DIFF_OBJECT_MOVED},
        {"\"OUT\"", "\"IN\"", CP_DIFF_OBJECT_TEXT},
        {"(at 10 10 0)", "(at 10 10.0001 0)", CP_DIFF_OBJECT_MOVED},
        {"(mirror x)", "(mirror y)", CP_DIFF_OBJECT_MOVED},
        {"(unit 1)", "(unit 2)", CP_DIFF_OBJECT_TEXT},
        {"(size 10 5)", "(size 10 6)", CP_DIFF_OBJECT_MOVED},
        {"(at 20 22 180)", "(at 20 23 180)", CP_DIFF_OBJECT_MOVED},
        {"(at 5 5)", "(at 5 6)", CP_DIFF_OBJECT_MOVED},
        {"(xy 3 2)", "(xy 4 2)", CP_DIFF_LINES},
        {"(text \"note\"", "(text \"other\"", CP_DIFF_OBJECT_TEXT},
        {"(no_connect (at 5 5) " ID("4") ")", "", CP_DIFF_OBJECT_MISSING},
        {"(no_connect (at 5 5) ", "(no_connect (at 6 6) " ID("b")
            ") (no_connect (at 5 5) ", CP_DIFF_OBJECT_EXTRA},
        {"(pin \"1\" " ID("6") ")", "", CP_DIFF_ID_MISSING},
        {"(pin \"1\" " ID("6") ")", "(pin \"1\" " ID("6") ") (pin \"2\" "
            ID("c") ")", CP_DIFF_ID_ADDED},
        {"(mirror x)", "(mirror x) (body_style 2)", CP_DIFF_OBJECT_TEXT},
        {"(mirror x)", "(mirror x) (dnp yes)", CP_DIFF_OBJECT_STATE},
        {"(mirror x)", "(mirror x) (in_bom no)", CP_DIFF_OBJECT_STATE},
        {"(mirror x)", "(mirror x) (on_board no)", CP_DIFF_OBJECT_STATE},
        {"(mirror x)", "(mirror x) (exclude_from_sim yes)",
         CP_DIFF_OBJECT_STATE},
        {"(mirror x)", "(mirror x) (in_pos_files no)", CP_DIFF_OBJECT_STATE},
        {"(on_board yes)", "(on_board no)", CP_DIFF_OBJECT_STATE},
        {"(xy 2 2)", "(xy 2 3)", CP_DIFF_OBJECT_MOVED},
        {"(size 10 5)", "(size 10 5) (dnp yes)", CP_DIFF_OBJECT_STATE},
        {"(size 10 5)", "(size 10 5) (property \"Owner\" \"x\")",
         CP_DIFF_OBJECT_FIELD},
        {"(mirror x)", "(mirror x) (property \"MPN\" \"1\")",
         CP_DIFF_OBJECT_FIELD},
        {"(mirror x)", "(mirror x) (property private \"MPN\" \"1\")",
         CP_DIFF_OBJECT_FIELD},
        {"(label \"OUT\"", "(label \"OUT\" (property \"Netclass\" \"A\")",
         CP_DIFF_OBJECT_FIELD},
        {ID("6"), ID("5"), CP_DIFF_ID_REPEATED},
        {ID("6"), "(uuid \"none\")", CP_DIFF_ID_INVALID}};
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        check((bool)(marks_after(changes[i].from, changes[i].to,
                                 changes[i].kind) == 1U), "one change",
              changes[i].to);
    }
    check((bool)(marks_after("(at 5 5)", "(at 5.0 5.000)",
                             CP_DIFF_OBJECT_MOVED) == 0U
                 && result.count == 0U
                 && result.compared[CP_PART_PLACEMENT] == 9U),
          "marks", "the same numbers");
    /* A newer format states a default, or has another word for it. */
    static const char *const same[] = {"(mirror x) (dnp no) (in_bom yes)",
        "(mirror x) (body_style 1)", "(mirror x) (convert 1)",
        "(mirror x) (property \"New\" \"\")",
        "(mirror x) (property \"New\" \"~\")"};
    for (size_t i = 0U; i < sizeof same / sizeof same[0]; ++i) {
        (void)marks_after("(mirror x)", same[i], CP_DIFF_OBJECT_STATE);
        check(result.count == 0U, "marks are equal", same[i]);
    }
    check((bool)(cp_marks_has_id(&before, "60000000-0000-4000-8000-000000000001")
                 && !cp_marks_has_id(&before,
                        "60000000-0000-4000-8000-000000000002")),
          "marks", "search");
    /* Another object with the UUID of the sheet does not hide the sheet. */
    static const char id[] = "70000000-0000-4000-8000-000000000001";
    (void)marks_after(ID("2"), ID("7"), CP_DIFF_ID_REPEATED);
    const CpMark *found = cp_marks_find(&after, id, CP_MARK_SHEET);
    check((bool)(found != NULL && found->kind == CP_MARK_SHEET
                 && cp_marks_find(&after, id, CP_MARK_JUNCTION) != NULL
                 && cp_marks_find(&after, id, CP_MARK_SYMBOL) == NULL),
          "marks", "search of a kind");
    (void)marks_after(ID("7"), "", CP_DIFF_ID_MISSING);
    check((bool)(cp_marks_find(&after, "", CP_MARK_SHEET) == NULL
                 && cp_marks_find(&after, id, CP_MARK_SHEET) == NULL),
          "marks", "an object without a UUID");
    for (size_t cut = 0U; cut < sizeof sheet - 2U; ++cut) {
        check((bool)(cp_marks_read(&after, sheet, cut) != CP_KLIB_OK),
              "marks", "a cut sheet");
    }
}

/* A text above the budget of one text is compared too. */
static void test_long_field(void)
{
    static char text[2][4096];
    size_t length = 0U;
    for (size_t i = 0U; i < 2U; ++i) {
        char value[1501];
        memset(value, 'x', sizeof value - 1U);
        value[sizeof value - 1U] = '\0';
        value[1400] = i == 0U ? 'a' : 'b';
        length = (size_t)snprintf(text[i], sizeof text[i],
            "(kicad_sch (version 20260306) (generator \"x\") " ID("a")
            " (symbol (lib_id \"L:R\") (at 1 1 0) (unit 1) " ID("5")
            " (property \"Note\" \"%s\")))", value);
    }
    check((bool)(cp_marks_read(&before, text[0], length) == CP_KLIB_OK
                 && cp_marks_read(&after, text[1], length) == CP_KLIB_OK),
          "long field", "read");
    cp_compare_reset(&result, CP_COMPARE_UPGRADE);
    cp_marks_compare(&before, &after, "a", &result);
    check((bool)(result.count == 1U
                 && result.items[0].kind == CP_DIFF_OBJECT_FIELD),
          "long field", "compared");
    cp_compare_reset(&result, CP_COMPARE_UPGRADE);
    cp_marks_compare(&before, &before, "a", &result);
    check(result.count == 0U, "long field", "equal");
}

/* One symbol with many fields, in the order of the file or the other one. */
static size_t many_fields(char *text, size_t cap, bool turned)
{
    size_t used = (size_t)snprintf(text, cap,
        "(kicad_sch (version 20260306) (generator \"x\") " ID("a")
        " (symbol (lib_id \"L:R\") (at 1 1 0) (unit 1) " ID("5"));
    for (size_t i = 0U; i < (size_t)CP_MARKS_MAX_FIELDS; ++i) {
        const size_t number = turned ? (size_t)CP_MARKS_MAX_FIELDS - 1U - i : i;
        used += (size_t)snprintf(&text[used], cap - used,
            "(property \"n%06zu\" \"%c\")", number,
            turned && number == 7U ? 'b' : 'a');
    }
    return used + (size_t)snprintf(&text[used], cap - used, "))");
}

/* The time for the fields of one object is not the square of their number, and
 * a field of a sheet behind a pin with a field belongs to the sheet. */
static void test_many_fields(void)
{
    static char text[2][(size_t)CP_MARKS_MAX_FIELDS * 32U];
    const size_t left = many_fields(text[0], sizeof text[0], false);
    const size_t right = many_fields(text[1], sizeof text[1], true);
    const clock_t start = clock();
    check((bool)(cp_marks_read(&before, text[0], left) == CP_KLIB_OK
                 && cp_marks_read(&after, text[1], right) == CP_KLIB_OK),
          "many fields", "read");
    cp_compare_reset(&result, CP_COMPARE_UPGRADE);
    cp_marks_compare(&before, &after, "a", &result);
    check((bool)(result.count == 1U
                 && result.items[0].kind == CP_DIFF_OBJECT_FIELD
                 && strstr(result.items[0].subject, "n000007") != NULL),
          "many fields", "one change");
    check((bool)((clock() - start) / CLOCKS_PER_SEC < 20), "many fields",
          "time");
    static const struct {
        const char *to;
        size_t count;
    } pins[] = {
        {"(pin \"IN\" input (property \"P\" \"1\") (at 20 22 180) ", 1U},
        {"(property \"Z\" \"1\") (pin \"IN\" input (property \"P\" \"1\")"
         " (property \"A\" \"1\") (at 20 22 180) ", 3U}};
    for (size_t i = 0U; i < sizeof pins / sizeof pins[0]; ++i) {
        check((bool)(marks_after("(pin \"IN\" input (at 20 22 180) ",
                                 pins[i].to, CP_DIFF_OBJECT_FIELD)
                     == pins[i].count), "fields of a pin", pins[i].to);
    }
    check((bool)(marks_after(ID("8") ")", ID("8")
                             " (property \"P\" \"1\")) (property \"Z\" \"2\")",
                             CP_DIFF_OBJECT_FIELD) == 2U
                 && strstr(result.items[0].subject, ": Z") != NULL
                 && strstr(result.items[1].subject, ": P") != NULL),
          "fields of a pin", "a field of the sheet behind the pin");
}

/* Notes do not take the place of a blocking difference. */
static void test_note_budget(void)
{
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
    for (size_t i = 0U; i < 1000U; ++i) {
        (void)cp_compare_add(&result, CP_DIFF_ID_ADDED, "a", NULL, "b");
    }
    (void)cp_compare_add(&result, CP_DIFF_PIN_MOVED, "R1 1", "a", "b");
    check((bool)(result.count == 1001U && result.blocking == 1U
                 && result.items[result.stored - 1U].kind
                     == CP_DIFF_PIN_MOVED), "notes", "a blocking item is lost");
}

/* Drawings and the environment */

static void test_drawing(void)
{
    char drawing[] = "<svg>\n<title>SVG Image date 2026-01-01 </title>\n</svg>\n";
    char plain[] = "<svg><title>none</title></svg>";
    check((bool)(cp_kicad_drawing_complete(drawing, sizeof drawing - 1U)
                 && !cp_kicad_drawing_complete(drawing, sizeof drawing - 5U)
                 && !cp_kicad_drawing_complete("", 0U)), "drawing", "complete");
    const size_t length = cp_kicad_drawing_settle(drawing, sizeof drawing - 1U);
    check((bool)(length < sizeof drawing - 1U
                 && strstr(drawing, "2026") == NULL), "drawing", "time");
    check((bool)(cp_kicad_drawing_settle(plain, sizeof plain - 1U)
                 == sizeof plain - 1U), "drawing", "without a time");
}

/* The version of KiCad in the drawing sheet is not a part of the design. */
static void test_drawing_version(void)
{
    char named[] = "<svg><path/><text x=\"1\"\nopacity=\"0\">KiCad E.D.A. 10.0.9</text>\n"
        "<g class=\"stroked-text\"><desc>KiCad E.D.A. 10.0.9</desc>\n<path d=\"M1\"/></g><path/></svg>";
    char plain[] = "<svg><text x=\"1\">KiCad E.D.A. plan</text>"
        "<g class=\"stroked-text\"><desc>KiCad E.D.A. plan</desc></g></svg>";
    size_t length = cp_kicad_drawing_unversion(named, sizeof named - 1U);
    check((bool)(length == strlen(named)
                 && cp_text_is(named, "<svg><path/>\n<path/></svg>")),
          "drawing", "version");
    length = cp_kicad_drawing_unversion(plain, sizeof plain - 1U);
    check((bool)(length == sizeof plain - 1U
                 && strstr(plain, "<desc>KiCad E.D.A. plan</desc>") != NULL),
          "drawing", "another text");
}

static void test_environment(void)
{
    static const char name[] = "COPPERLINE_TEST_ENVIRONMENT";
    char value[CP_PATH_CAP];
    check((bool)(cp_platform_env_set(name, "a b")
                 && cp_platform_env_get(name, value, sizeof value) == CP_ENV_OK
                 && cp_text_is(value, "a b")), "environment", "set");
    check((bool)(cp_platform_env_set(name, NULL)
                 && cp_platform_env_get(name, value, sizeof value)
                     != CP_ENV_OK), "environment", "removed");
    check((bool)(!cp_platform_env_set("A=B", "1")
                 && !cp_platform_env_set("", "1")), "environment", "bad name");
    check((bool)(cp_platform_temp_directory(value)
                 && cp_platform_entry_kind(value) == CP_ENTRY_DIR),
          "environment", "temporary directory");
}

/* One finished check without a difference. */
static CpStatus conclude(CpCheckMode mode, size_t absent, size_t parts,
                         size_t pins)
{
    static CpCheck state;
    cp_compare_reset(&state.comparison, mode == CP_CHECK_UPGRADE
        ? CP_COMPARE_UPGRADE : CP_COMPARE_DESIGN);
    cp_compare_reset(&state.resave, CP_COMPARE_DESIGN);
    cp_error_clear(&state.error);
    state.mode = mode;
    state.basis = CP_SOURCE_RECORDED;
    for (size_t i = 0U; i < (size_t)CP_PART_COUNT; ++i) {
        state.done[i] = (bool)(i != absent);
    }
    state.comparison.compared[CP_PART_COMPONENTS] = parts;
    state.comparison.compared[CP_PART_CONNECTIVITY] = pins;
    const CpStatus status = cp_check_conclude(&state);
    check(state.complete == (status == CP_STATUS_OK), "completion", "status");
    check(state.complete == (state.verdict == CP_VERDICT_PASS), "completion",
          "verdict");
    return status;
}

/* A check without the result of one part, or without a common part and pin, is
 * never complete. Only the design check has no result for the files. */
static void test_completion(void)
{
    const size_t all = (size_t)CP_PART_COUNT;
    for (size_t i = 0U; i < all; ++i) {
        const char *part = cp_compare_part_name((CpComparePart)i);
        check(conclude(CP_CHECK_UPGRADE, i, 1U, 1U) == CP_STATUS_GATE,
              "completion", part);
        check((conclude(CP_CHECK_DESIGN, i, 1U, 1U) == CP_STATUS_OK)
              == (i == (size_t)CP_PART_FILES), "completion", part);
    }
    for (int mode = 0; mode < 2; ++mode) {
        const CpCheckMode kind = mode == 0 ? CP_CHECK_DESIGN : CP_CHECK_UPGRADE;
        check(conclude(kind, all, 1U, 1U) == CP_STATUS_OK, "completion", "all");
        check(conclude(kind, all, 0U, 1U) == CP_STATUS_GATE, "completion",
              "no part");
        check(conclude(kind, all, 1U, 0U) == CP_STATUS_GATE, "completion",
              "no pin");
    }
}

/* A difference by the save of an upgraded target is never lost, and a source
 * without a basis has one next step. */
static void test_upgrade_verdict(void)
{
    static CpCheck state;
    static const struct {
        CpDiffKind kind;
        CpVerdict verdict;
        CpCheckResult save;
    } saves[] = {
        {CP_DIFF_ID_ADDED, CP_VERDICT_PASS, CP_RESULT_PASS},
        {CP_DIFF_LINES, CP_VERDICT_REVIEW, CP_RESULT_REVIEW},
        {CP_DIFF_OBJECT_FIELD, CP_VERDICT_FAIL, CP_RESULT_FAIL}};
    static const char *const words[] = {"--toolchain-only", "--convert",
                                        "--evidence"};
    state.mode = CP_CHECK_UPGRADE;
    for (size_t i = 0U; i < (size_t)CP_PART_COUNT; ++i) {
        state.done[i] = true;
    }
    for (size_t i = 0U; i < 3U; ++i) {
        cp_compare_reset(&state.comparison, CP_COMPARE_UPGRADE);
        cp_compare_reset(&state.resave, CP_COMPARE_UPGRADE);
        state.comparison.compared[CP_PART_COMPONENTS] = 1U;
        state.comparison.compared[CP_PART_CONNECTIVITY] = 1U;
        cp_error_clear(&state.error);
        state.basis = CP_SOURCE_RECORDED;
        (void)cp_compare_add(&state.resave, saves[i].kind, "a", "1", "2");
        (void)cp_check_conclude(&state);
        check((bool)(state.verdict == saves[i].verdict
                     && state.parts[CP_PART_RESAVE] == saves[i].save),
              "save of the target", cp_diff_name(saves[i].kind));
        state.basis = CP_SOURCE_NONE;
        (void)cp_copy(state.evidence_problem, sizeof state.evidence_problem,
                      "no_evidence");
        state.sides[0].older = (bool)(i == 1U);
        state.recorded.present = (bool)(i == 2U);
        state.sides[1].board = true;
        /* The longest counts must not push the next step out. */
        for (size_t k = 0U; k < (size_t)CP_PART_COUNT; ++k) {
            state.comparison.compared[k] = 65535U;
        }
        for (size_t k = 0U; k < (size_t)CP_FINDING_CLASSES; ++k) {
            state.comparison.classes[k] = 8192U;
        }
        check(cp_check_conclude(&state) == CP_STATUS_GATE, "next step",
              "status");
        const char *step = cp_check_next_step(&state);
        check((bool)(step != NULL && strstr(step, words[i]) != NULL
                     && strstr(state.summary, step) != NULL
                     && strstr(state.summary, "board was not") != NULL),
              "next step", state.summary);
    }
}

int main(void)
{
    test_upgrade_verdict();
    test_completion();
    test_round_trip();
    test_earlier_file();
    test_refused();
    test_take_findings();
    test_marks();
    test_long_field();
    test_many_fields();
    test_note_budget();
    test_drawing();
    test_drawing_version();
    test_environment();
    if (failures > 0) {
        return 1;
    }
    return puts("Expectation tests passed") < 0 ? 1 : 0;
}
