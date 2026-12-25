#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/net_names.h"
#include "../src/sheet_pins.h"
#include "../src/snapshot_compare.h"
#include "../src/text.h"

/* KiCad takes the pin of a symbol and the second name of a net at random. These
 * tests give each choice of KiCad to the readers, and the result must be equal.
 * The case installed_findings_real_kicad has the same rules with KiCad. */
enum { TEXT_CAP = 1048576, LINE_CAP = 8192, MANY_NAMES = 4000 };

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpPinWork pins; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMarks own; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMarks known; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpNetNames names; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot left; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot right; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCompareWork work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpComparison result; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char sheet[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char out[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char again[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

/* Pins */

#define PIN(type, number) "(pin " type " line (at 0 0 0) (length 1.27)" \
    " (name \"~\" (effects (font (size 1 1)))) (number \"" number \
    "\" (effects (font (size 1 1)))))"
#define HIDDEN(name, number, hide) "(pin power_in line (at 0 0 0) (length 1.27)" \
    hide " (name \"" name "\" (effects (font (size 1 1)))) (number \"" number \
    "\" (effects (font (size 1 1)))))"
#define SYMBOL "c0000000-0000-4000-8000-000000000001"
#define FIRST "f0000000-0000-4000-8000-000000000001"
#define SECOND "f0000000-0000-4000-8000-000000000002"
#define THIRD "f0000000-0000-4000-8000-000000000003"

/* R has the pins 2 and 10 in unit 1 and 1 in unit 2. T has 5 two times, and a
 * pin of the second body style. S has one pin for two numbers. N has texts that
 * are no part number: a long one, damaged and long ranges, and no number. The
 * pin X is outside the units. D has 5 two times, and 6. */
static const char definitions[] = "(kicad_sch (version 20260306) (lib_symbols "
    "(symbol \"L:R\" (symbol \"R_1_1\" " PIN("passive", "2")
    PIN("passive", "10") ") (symbol \"R_2_1\" " PIN("passive", "1") "))"
    "(symbol \"T\" (symbol \"T_1_1\" " PIN("passive", "5")
    PIN("passive", "5") ") (symbol \"T_1_2\" " PIN("passive", "9") "))"
    "(symbol \"L:S\" (symbol \"S_1_1\" " PIN("passive", "[3,4]") "))"
    "(symbol \"L:N\" " PIN("passive", "X") " (symbol \"N_1_1\" "
    PIN("passive", "EXPOSED_THERMAL_PAD") PIN("passive", "[1,2")
    PIN("passive", "[1-300]") PIN("passive", "[A-3]")
    "(pin passive line (at 0 0 0))))"
    "(symbol \"L:D\" (symbol \"D_1_1\" " PIN("passive", "5")
    PIN("passive", "6") PIN("passive", "5") ")))";

static size_t make_sheet(const char *library, const char *body, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *rest)
{
    const int length = snprintf(sheet, sizeof sheet,
        "%s (symbol (lib_id \"L:%s\") (at 10 20.5 90) (unit 1) (uuid \"" SYMBOL
        "\") %s (instances)) %s)", definitions, library, body, rest);
    check((bool)(length > 0 && (size_t)length < sizeof sheet), "fixture",
          library);
    return length > 0 ? (size_t)length : 0U;
}

/* source is the text of the user, or NULL for the sheet itself. The result is
 * the number of written bytes. */
static size_t complete(const char *source, size_t cap, CpKlibStatus expected, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *label)
{
    size_t written = 0U;
    const char *from = source == NULL ? sheet : source;
    check((bool)(cp_marks_read(&own, sheet, strlen(sheet)) == CP_KLIB_OK
                 && cp_marks_read(&known, from, strlen(from)) == CP_KLIB_OK),
          "marks", label);
    const CpPinSheet input = {sheet, strlen(sheet), "a.kicad_sch", &own,
                              &known};
    cp_pins_reset(&pins);
    check((bool)(cp_pins_complete(&pins, &input, out, cap, &written)
                 == expected), "status", label);
    out[written < sizeof out ? written : 0U] = '\0';
    return written;
}

/* The numbers of the pins of the placed symbol, and "+" for an added one. */
static void list_pins(char list[LINE_CAP])
{
    const char *at = strstr(out, "(instances)");
    size_t used = 0U;
    list[0] = '\0';
    at = at == NULL ? out : strstr(out, "(at 10 20.5 90)");
    while (at != NULL && (at = strstr(at, "(pin \"")) != NULL) {
        const char *id = strstr(at, "(uuid \"");
        const int length = (int)strcspn(&at[6], "\"");
        const bool added = (bool)(id != NULL
            && strncmp(&id[7], "f0000000", 8U) != 0);
        const int put = snprintf(&list[used], (size_t)LINE_CAP - used,
                                 "%s%.*s ", added ? "+" : "", length, &at[6]);
        used += put > 0 ? (size_t)put : 0U;
        at = &at[6];
    }
}

static void expect_pins(const char *library, const char *body, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *expected)
{
    char list[LINE_CAP];
    (void)make_sheet(library, body, "");
    check((bool)(complete(NULL, sizeof out, CP_KLIB_OK, expected) > 0U),
          "written", expected);
    list_pins(list);
    check(cp_text_is(list, expected), expected, list);
    /* Each UUID is valid and unique. */
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
    check((bool)(cp_marks_read(&own, out, strlen(out)) == CP_KLIB_OK),
          "read again", expected);
    cp_marks_check(&own, "a.kicad_sch", &result);
    check((bool)(result.count == 0U), "identifiers", expected);
    /* The complete sheet needs no other pin. */
    memcpy(sheet, out, strlen(out) + 1U);
    check((bool)(complete(NULL, sizeof out, CP_KLIB_OK, expected) == 0U),
          "complete", expected);
}

static void test_pin_lists(void)
{
    expect_pins("R", "", "+1 +10 +2 ");
    expect_pins("R", "(pin \"2\" (uuid \"" FIRST "\"))", "2 +1 +10 ");
    expect_pins("R", "(pin \"2\")(pin \"1\" (uuid \"" FIRST "\"))",
                "1 +10 +2 ");
    expect_pins("R", "(pin \"8\")", "+1 +10 +2 ");
    expect_pins("T", "(lib_name \"T\")", "+5 +5 ");
    expect_pins("T", "(lib_name \"T\") (body_style 2)", "+9 ");
    expect_pins("T", "(lib_name \"T\") (pin \"5\" (uuid \"" FIRST "\"))",
                "5 +5 ");
    expect_pins("S", "", "+[3,4] ");
    expect_pins("N", "",
                "+ +EXPOSED_THERMAL_PAD +X +[1,2 +[1-300] +[A-3] ");
}

/* KiCad gives the two pins 5 to the two entries at random, so the UUID of the
 * file does not say which pin has a finding. */
static void test_pin_twice(void)
{
    static const struct {
        const char *uuid;
        bool twice;
    } cases[] = {{FIRST, true}, {SECOND, true}, {THIRD, false}};
    (void)make_sheet("D", "(pin \"5\" (uuid \"" FIRST "\"))"
        "(pin \"6\" (uuid \"" THIRD "\"))(pin \"5\" (uuid \"" SECOND "\"))", "");
    check((bool)(complete(NULL, sizeof out, CP_KLIB_OK, "twice") == 0U),
          "twice", "complete");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const CpPinPlace *place = cp_pins_place(&pins, cases[i].uuid);
        check((bool)(place != NULL && cp_text_is(place->symbol, SYMBOL)
                     && place->twice == cases[i].twice), "twice",
              cases[i].uuid);
    }
    /* A symbol without a UUID has the same pins, and only its place counts. */
    char *id = strstr(sheet, "(uuid \"" SYMBOL "\")");
    check((bool)(id != NULL), "twice", "fixture");
    if (id != NULL) {
        memset(id, ' ', strlen("(uuid \"" SYMBOL "\")"));
    }
    (void)complete(NULL, sizeof out, CP_KLIB_OK, "no UUID");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const CpPinPlace *place = cp_pins_place(&pins, cases[i].uuid);
        check((bool)(place != NULL && place->symbol[0] == '\0'
                     && place->x == 10000000 && place->y == 20500000
                     && place->twice == cases[i].twice), "no UUID",
              cases[i].uuid);
    }
    (void)make_sheet("R", "(pin \"1\" (uuid \"" FIRST "\"))"
        "(pin \"2\" (uuid \"" THIRD "\"))(pin \"10\" (uuid \"" SECOND "\"))", "");
    (void)complete(NULL, sizeof out, CP_KLIB_OK, "one time");
    check((bool)(cp_pins_place(&pins, FIRST) == NULL), "twice", "one time");
}

/* A save by KiCad writes the pins in a random order with random UUIDs. The
 * result must depend on the file of the user only. */
static void test_pin_orders(void)
{
    static const char *const saved[] = {
        "(pin \"1\" (uuid \"" FIRST "\"))(pin \"2\" (uuid \"" SECOND "\"))"
        "(pin \"10\" (uuid \"" THIRD "\"))",
        "(pin \"10\" (uuid \"" SECOND "\"))(pin \"2\" (uuid \"" THIRD "\"))"
        "(pin \"1\" (uuid \"" FIRST "\"))",
        "(pin \"2\" (uuid \"" FIRST "\"))(pin \"1\" (uuid \"" THIRD "\"))"
        "(pin \"10\" (uuid \"" SECOND "\"))"};
    static char source[TEXT_CAP];
    (void)make_sheet("R", "", "");
    memcpy(source, sheet, sizeof source);
    check((bool)(complete(NULL, sizeof out, CP_KLIB_OK, "source") > 0U),
          "orders", "source");
    memcpy(again, out, sizeof again);
    for (size_t i = 0U; i < sizeof saved / sizeof saved[0]; ++i) {
        (void)make_sheet("R", saved[i], "");
        check((bool)(complete(source, sizeof out, CP_KLIB_OK, "saved") > 0U
                     && strcmp(out, again) == 0), "orders", saved[i]);
        /* The user has these UUIDs, so the file is complete. */
        check((bool)(complete(NULL, sizeof out, CP_KLIB_OK, "known") == 0U),
              "orders", "known");
    }
}

static void read_uuid(char uuid[CP_UUID_TEXT_CAP])
{
    const char *at = strstr(out, "(pin \"1\" (uuid \"");
    uuid[0] = '\0';
    if (at != NULL) {
        memcpy(uuid, &at[16], (size_t)CP_UUID_TEXT_CAP - 1U);
        uuid[CP_UUID_TEXT_CAP - 1] = '\0';
    }
}

static void test_pin_uuids(void)
{
    char first[CP_UUID_TEXT_CAP];
    char second[CP_UUID_TEXT_CAP];
    char label[LINE_CAP];
    (void)make_sheet("R", "", "");
    (void)complete(NULL, sizeof out, CP_KLIB_OK, "uuid");
    read_uuid(first);
    const CpPinPlace *place = cp_pins_place(&pins, first);
    check((bool)(place != NULL && cp_text_is(place->symbol, SYMBOL)
                 && place->x == 10000000 && place->y == 20500000), "place",
          first);
    check((bool)(cp_pins_place(&pins, FIRST) == NULL
                 && cp_pins_place(NULL, FIRST) == NULL), "place", "absent");
    /* Another object of the file has this UUID. */
    (void)snprintf(label, sizeof label,
                   "(label \"A\" (at 0 0 0) (uuid \"%s\"))", first);
    (void)make_sheet("R", "", label);
    (void)complete(NULL, sizeof out, CP_KLIB_OK, "collision");
    read_uuid(second);
    check((bool)(second[0] != '\0' && !cp_text_is(first, second)
                 && cp_pins_place(&pins, second) != NULL), "collision",
          second);
    /* The other function of a pin stays. */
    (void)make_sheet("R", "(pin \"1\" (alternate \"SDA\"))", "");
    (void)complete(NULL, sizeof out, CP_KLIB_OK, "alternate");
    check((bool)(strstr(out, "\")(alternate \"SDA\"))") != NULL), "alternate",
          "stays");
}

/* A number can be an atom, in which a backslash is a usual character. In a
 * string it has an escape. */
static void test_pin_escapes(void)
{
    static const struct {
        const char *number;
        const char *entry;
        const char *expected;
    } cases[] = {{"1\\", "\"1\\\\\"", "(pin \"1\\\\\" (uuid \""},
                 {"\\n", "\"\\\\n\"", "(pin \"\\\\n\" (uuid \""},
                 {"7", "\"7\"", "(pin \"7\" (uuid \""},
                 {"\"a\\\"b\"", "\"a\\\"b\"", "(pin \"a\\\"b\" (uuid \""}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        for (unsigned known_pin = 0U; known_pin < 2U; ++known_pin) {
            char entry[LINE_CAP];
            (void)snprintf(entry, sizeof entry, "(pin %s (uuid \"" FIRST
                           "\"))", cases[i].entry);
            (void)snprintf(sheet, sizeof sheet, "(kicad_sch (lib_symbols"
                " (symbol \"U\" (symbol \"U_1_1\" (pin input line (number %s)))))"
                " (symbol (lib_id \"U\") (at 0 0 0) (uuid \"" SYMBOL "\") %s))",
                cases[i].number, known_pin == 0U ? "" : entry);
            const size_t written = complete(NULL, sizeof out, CP_KLIB_OK,
                                            cases[i].number);
            check((bool)((written == 0U) == (known_pin == 1U)), "escapes",
                  cases[i].number);
            check((bool)(known_pin == 1U
                         || (strstr(out, cases[i].expected) != NULL
                             && cp_marks_read(&own, out, written)
                                 == CP_KLIB_OK)), "escapes", out);
        }
    }
}

/* The reader of a sheet permits this number of definitions. */
static void test_definition_limit(void)
{
    enum { MOST = 2048 };
    for (size_t count = MOST; count <= (size_t)MOST + 1U; ++count) {
        const CpKlibStatus expected = count > (size_t)MOST ? CP_KLIB_LIMIT
                                                           : CP_KLIB_OK;
        size_t used = (size_t)snprintf(sheet, sizeof sheet,
                                       "(kicad_sch (lib_symbols");
        for (size_t i = 0U; i < count; ++i) {
            used += (size_t)snprintf(&sheet[used], sizeof sheet - used,
                "(symbol \"U%zu\" (symbol \"U_1_1\" " PIN("input", "1") "))", i);
        }
        (void)snprintf(&sheet[used], sizeof sheet - used, ") (symbol (lib_id"
            " \"U%zu\") (at 0 0 0) (uuid \"" SYMBOL "\")))", (size_t)MOST - 1U);
        check((bool)((complete(NULL, sizeof out, expected, "definitions") > 0U)
                     == (expected == CP_KLIB_OK)), "definitions", "pins");
        check((bool)(cp_rv_names_read(&names.map, sheet, strlen(sheet))
                     == expected), "definitions", "names");
    }
}

static void test_pin_refusals(void)
{
    size_t written = 1U;
    (void)make_sheet("R", "", "");
    (void)complete(NULL, strlen(sheet), CP_KLIB_LIMIT, "small output");
    /* No other pin is made after the output is full. */
    check((bool)(pins.place_count == 0U), "refusals", "small output");
    static const char *const bad[] = {"U_x_1", "U_1", "U_1_", "U", "7"};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        const int length = snprintf(sheet, sizeof sheet,
            "(kicad_sch (lib_symbols (symbol \"U\" (symbol \"%s\" "
            PIN("passive", "1") "))))", bad[i]);
        check((bool)(length > 0), "fixture", bad[i]);
        check((bool)(complete(NULL, sizeof out, CP_KLIB_MALFORMED, bad[i])
                     == 0U), "refusals", bad[i]);
    }
    (void)make_sheet("Unknown", "", "");
    check((bool)(complete(NULL, sizeof out, CP_KLIB_OK, "no definition")
                 == 0U), "refusals", "no definition");
    const CpPinSheet cut = {sheet, strlen(sheet) - 1U, "a", &own, &known};
    check((bool)(cp_pins_complete(&pins, &cut, out, sizeof out, &written)
                 == CP_KLIB_MALFORMED), "refusals", "cut");
    check((bool)(cp_pins_complete(NULL, &cut, out, sizeof out, &written)
                 == CP_KLIB_MALFORMED), "refusals", "NULL");
}

/* Names */

typedef struct {
    const char *kind;
    const char *name;
    int x;
    int y;
} Label;

static bool is_pin(const Label *label)
{
    return (bool)(cp_text_is(label->kind, "power")
                  || cp_text_is(label->kind, "part"));
}

/* A line from 0 0 to 50 0, a wire at y = 10, and the labels. The UUID of a
 * label has its place in the list. The kind part is a part with the hidden power
 * input H, and the kind power is a power symbol. */
static void read_names(const char *line, const Label *labels, size_t count)
{
    size_t used = 0U;
    int put = snprintf(sheet, sizeof sheet, "(kicad_sch (version 20260306) "
        "(lib_symbols (symbol \"power:P\" (power global) (symbol \"P_1_1\" "
        PIN("power_in", "1") ")) (symbol \"L:U\" (symbol \"U_1_1\" "
        HIDDEN("H", "1", "(hide yes)") PIN("power_in", "2")
        "))) (%s (pts (xy 0 0) (xy 50 0))) "
        "(wire (pts (xy 0 10) (xy 50 10)))", line);
    for (size_t i = 0U; i < count && put > 0; ++i) {
        const Label *l = &labels[i];
        used += (size_t)put;
        put = is_pin(l)
            ? snprintf(&sheet[used], sizeof sheet - used,
                "(symbol (lib_id \"%s\") (at %d %d 0) (unit 1) (uuid \"P%zu\")"
                " (property \"Reference\" \"#PWR1\" (at 0 0 0))"
                " (property \"Value\" \"%s\" (at 0 0 0)))",
                cp_text_is(l->kind, "power") ? "power:P" : "L:U", l->x, l->y,
                i, l->name)
            : snprintf(&sheet[used], sizeof sheet - used,
                "(%s \"%s\" (at %d %d 0) (uuid \"L%zu\"))", l->kind, l->name,
                l->x, l->y, i);
    }
    used += put > 0 ? (size_t)put : 0U;
    (void)snprintf(&sheet[used], sizeof sheet - used, ")");
    check((bool)(cp_rv_names_read(&names.map, sheet, strlen(sheet))
                 == CP_KLIB_OK && names.map.name_count == count), "map", line);
}

static CpSnapFinding *add_finding(CpSnapshot *s, const char *rule)
{
    CpSnapFinding *finding = cp_snap_add_finding(s);
    if (finding != NULL) {
        finding->rule = cp_snap_store(s, rule);
        finding->severity = cp_snap_store(s, "warning");
        finding->sheet = cp_snap_store(s, "/r");
        finding->text = cp_snap_store(s, "KiCad");
    }
    return finding;
}

static void add_item(CpSnapshot *s, const Label *labels, size_t at)
{
    char uuid[32];
    CpSnapItem *item = cp_snap_add_item(s);
    /* The UUID of a pin is not the UUID of its symbol. */
    (void)snprintf(uuid, sizeof uuid, is_pin(&labels[at]) ? "pin%zu" : "L%zu",
                   at);
    if (item != NULL) {
        item->uuid = cp_snap_store(s, uuid);
        item->text = cp_snap_store(s, "KiCad");
        item->x = (int64_t)labels[at].x * 1000000;
        item->y = (int64_t)labels[at].y * 1000000;
    }
}

/* The pins 5 of D have two texts, and KiCad gives each UUID to each of them. A
 * symbol off the grid has one text, and another finding keeps the text. */
static void test_pin_texts(void)
{
    static const char *const uuids[] = {FIRST, SECOND};
    static const char *const texts[] = {"Symbol R1 Pin 5 [A, Passive, Line]",
        "Symbol R1 Hidden Pin 5 [B, Power input, Line]"};
    for (size_t i = 0U; i < 4U; ++i) {
        (void)make_sheet("D", "(pin \"5\" (uuid \"" FIRST "\"))"
            "(pin \"6\" (uuid \"" THIRD "\"))(pin \"5\" (uuid \"" SECOND "\"))",
            "");
        (void)complete(NULL, sizeof out, CP_KLIB_OK, "texts");
        cp_snap_reset(&left);
        for (size_t k = 0U; k < 2U; ++k) {
            (void)add_finding(&left, k == 0U ? "endpoint_off_grid"
                                             : "pin_to_pin");
            CpSnapItem *item = cp_snap_add_item(&left);
            if (item != NULL) {
                item->uuid = cp_snap_store(&left, uuids[i / 2U]);
                item->text = cp_snap_store(&left, texts[i % 2U]);
                item->x = (int64_t)i;
            }
        }
        cp_pins_settle(&pins, &left);
        const CpSnapItem *items = left.items;
        check((bool)(cp_text_is(cp_snap_text(&left, items[0].text), "Symbol R1")
                     && cp_text_is(cp_snap_text(&left, items[0].uuid), SYMBOL)
                     && items[0].x == 10000000 && items[0].y == 20500000),
              "texts", cp_snap_text(&left, items[0].text));
        check((bool)(cp_text_is(cp_snap_text(&left, items[1].text),
                                texts[i % 2U])
                     && items[1].uuid == 0U && items[1].x == (int64_t)i),
              "texts", "another finding");
    }
    cp_pins_settle(NULL, &left);
    cp_pins_settle(&pins, NULL);
}

/* What KiCad reports: another finding, the pair, and one more finding. */
static void report(CpSnapshot *s, const Label *labels, size_t first, // NOLINT(bugprone-easily-swappable-parameters)
                   size_t second)
{
    cp_snap_reset(s);
    s->has_findings = true;
    (void)add_finding(s, "pin_not_connected");
    add_item(s, labels, 0U);
    (void)add_finding(s, "multiple_net_names");
    add_item(s, labels, first);
    add_item(s, labels, second);
    (void)add_finding(s, "label_dangling");
    add_item(s, labels, 1U);
}

/* One line for each finding of the rule, sorted by the order of the list. */
static void write_findings(const CpSnapshot *s, char text[LINE_CAP])
{
    size_t used = 0U;
    text[0] = '\0';
    for (size_t i = 0U; i < s->finding_count; ++i) {
        const CpSnapFinding *f = &s->findings[i];
        if (!cp_text_is(cp_snap_text(s, f->rule), "multiple_net_names")) {
            check((bool)(f->items.count == 1U), "items", "another rule");
            continue;
        }
        const CpSnapItem *items = &s->items[f->items.start];
        const int put = snprintf(&text[used], (size_t)LINE_CAP - used,
            "%s%s[%s]-%s[%s@%d]; ", f->excluded ? "excluded " : "",
            cp_snap_text(s, items[0].text), cp_snap_text(s, items[0].uuid),
            cp_snap_text(s, items[1].text), cp_snap_text(s, items[1].uuid),
            (int)(items[1].x / 1000000));
        used += put > 0 ? (size_t)put : 0U;
    }
}

typedef struct {
    const char *label;
    const char *line;
    Label labels[6];
    size_t count;
    /* The first name of KiCad, and the choices for the other one. */
    size_t first;
    const char *choices;
    const char *expected;
} NameCase;

static const NameCase name_cases[] = {
    {"three labels", "wire", {{"label", "C", 5, 0}, {"label", "A", 10, 0},
        {"label", "B", 15, 0}}, 3U, 1U, "02",
     "Label 'A'[L1]-Label 'B'[L2@15]; Label 'A'[L1]-Label 'C'[L0@5]; "},
    {"kinds", "wire", {{"label", "D", 5, 0}, {"hierarchical_label", "C", 10, 0},
        {"global_label", "Z", 15, 0}, {"power", "P", 50, 0}}, 4U, 2U, "013",
     "Global Label 'Z'[L2]-Hierarchical Label 'C'[L1@10]; "
     "Global Label 'Z'[L2]-Label 'D'[L0@5]; "
     "Global Label 'Z'[L2]-Power symbol 'P'[@50]; "},
    /* KiCad connects the hidden power input of a part to a global net. */
    {"hidden pin", "wire", {{"label", "C", 5, 0}, {"label", "A", 10, 0},
        {"part", "U", 50, 0}}, 3U, 2U, "01",
     "Hidden power pin 'H'[]-Label 'A'[L1@10]; "
     "Hidden power pin 'H'[]-Label 'C'[L0@5]; "},
    {"hidden pin as the other name", "wire", {{"global_label", "A", 5, 0},
        {"label", "C", 10, 0}, {"part", "U", 50, 0}}, 3U, 0U, "12",
     "Global Label 'A'[L0]-Label 'C'[L1@10]; "
     "Global Label 'A'[L0]-Hidden power pin 'H'[@50]; "},
    /* The report has only the place of the pins, and here both have one. */
    {"two pins at one place", "wire", {{"part", "U", 50, 0},
        {"power", "P", 50, 0}, {"label", "A", 5, 0}}, 3U, 1U, "02",
     "Power symbol 'P'[]-Label 'A'[L2@5]; "
     "Power symbol 'P'[]-Hidden power pin 'H'[@50]; "},
    /* Both objects of a name, also as the first name of the net. */
    {"repeated names", "wire", {{"label", "B", 5, 0}, {"label", "A", 10, 0},
        {"label", "B", 15, 0}, {"label", "A", 20, 0}}, 4U, 1U, "02",
     "Label 'A'[L1]-Label 'B'[L0@5]; "},
    /* The label B joins the wire at y = 10, which has the label C. */
    {"equal text", "wire", {{"label", "A", 5, 0}, {"label", "B", 10, 0},
        {"label", "B", 5, 10}, {"label", "C", 10, 10}}, 4U, 0U, "123",
     "Label 'A'[L0]-Label 'B'[L2@5]; Label 'A'[L0]-Label 'C'[L3@10]; "},
    {"bus", "bus", {{"label", "A[0..1]", 5, 0}, {"label", "B[0..1]", 10, 0},
        {"label", "C[0..1]", 15, 0}, {"label", "D", 15, 10}}, 4U, 0U, "12",
     "Label 'A[0..1]'[L0]-Label 'B[0..1]'[L1@10]; "
     "Label 'A[0..1]'[L0]-Label 'C[0..1]'[L2@15]; "}
};

static void test_names(void)
{
    for (size_t i = 0U; i < sizeof name_cases / sizeof name_cases[0]; ++i) {
        const NameCase *c = &name_cases[i];
        for (size_t k = 0U; c->choices[k] != '\0'; ++k) {
            char text[LINE_CAP];
            read_names(c->line, c->labels, c->count);
            report(&left, c->labels, c->first, (size_t)(c->choices[k] - '0'));
            check(cp_net_names_has(&left, "/r"), c->label, "found");
            cp_net_names_settle(&names, &left, "/r");
            write_findings(&left, text);
            check(cp_text_is(text, c->expected), c->label, text);
        }
    }
}

/* KiCad has no choice for a net with two names. A net that the sheet does not
 * have keeps the finding too. */
static void test_names_unchanged(void)
{
    static const Label labels[] = {{"label", "A", 5, 0}, {"label", "B", 10, 0},
        {"label", "C", 5, 10}, {"label", "D", 40, 40}};
    static const size_t others[] = {1U, 2U, 3U};
    for (size_t i = 0U; i < 3U; ++i) {
        read_names("wire", labels, 4U);
        report(&left, labels, 0U, others[i]);
        cp_net_names_settle(&names, &left, "/r");
        check((bool)(left.finding_count == 3U && left.item_count == 4U
                     && cp_text_is(cp_snap_text(&left, left.items[2].text),
                                   "KiCad")), "names", "unchanged");
    }
    check((bool)(!cp_net_names_has(&left, "/other")
                 && !cp_net_names_has(NULL, "/r")), "names", "another sheet");
    cp_net_names_settle(NULL, &left, "/r");
}

/* KiCad reports each excluded pair, and one more pair only if it takes a pair
 * that is not excluded. The net always has one finding for each name. */
static void test_names_excluded(void)
{
    static const Label labels[] = {{"label", "A", 5, 0}, {"label", "B", 10, 0},
                                   {"label", "C", 15, 0}, {"label", "D", 20, 0}};
    char text[LINE_CAP];
    for (size_t other = 1U; other < 4U; ++other) {
        read_names("wire", labels, 4U);
        report(&left, labels, 0U, other);
        left.findings[1].excluded = (bool)(other == 1U);
        if (other != 1U) {
            CpSnapFinding *finding = add_finding(&left, "multiple_net_names");
            add_item(&left, labels, 0U);
            add_item(&left, labels, 1U);
            finding->excluded = true;
        }
        cp_net_names_settle(&names, &left, "/r");
        write_findings(&left, text);
        check((bool)(strstr(text, "excluded Label 'A'[L0]-Label 'B'[L1@10]; ")
                     != NULL
                     && strstr(text, "; Label 'A'[L0]-Label 'C'[L2@15]; ")
                         != strstr(text, "; Label 'A'[L0]-Label 'D'[L3@20]; ")
                     && left.finding_count == 5U && left.item_count == 8U),
              "excluded", text);
        cp_compare_reset(&result, CP_COMPARE_DESIGN);
        if (other == 1U) {
            right = left;
        }
        cp_compare_findings(&right, &left, &work, &result);
        check((bool)(result.count == 0U
                     && result.classes[CP_FINDING_EXCLUDED] == 1U
                     && result.classes[CP_FINDING_UNCHANGED] == 4U),
              "excluded", "compared");
    }
}

/* The net has the names A, B and C. Then a person adds D, or removes C. */
static void test_names_compared(void)
{
    static const Label labels[] = {{"label", "A", 5, 0}, {"label", "B", 10, 0},
                                   {"label", "C", 15, 0}, {"label", "D", 20, 0}};
    static const struct {
        size_t before;
        size_t after;
        size_t added;
        size_t fixed;
    } cases[] = {{3U, 3U, 0U, 0U}, {3U, 4U, 1U, 0U}, {4U, 3U, 0U, 1U},
                 {2U, 3U, 1U, 0U}, {3U, 2U, 0U, 1U}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        for (size_t k = 0U; k < 9U; ++k) {
            const size_t a = 1U + (k % 3U);
            const size_t b = 1U + (k / 3U);
            if (a >= cases[i].before || b >= cases[i].after) {
                continue;
            }
            read_names("wire", labels, cases[i].before);
            report(&left, labels, 0U, a);
            cp_net_names_settle(&names, &left, "/r");
            read_names("wire", labels, cases[i].after);
            report(&right, labels, 0U, b);
            cp_net_names_settle(&names, &right, "/r");
            cp_compare_reset(&result, CP_COMPARE_DESIGN);
            cp_compare_findings(&left, &right, &work, &result);
            check((bool)(result.classes[CP_FINDING_NEW] == cases[i].added
                         && result.classes[CP_FINDING_FIXED]
                             == cases[i].fixed), "compared", "new and fixed");
        }
    }
}

/* One net with thousands of names, of which a person excluded some. The time of
 * an earlier version grew with the cube of the number of names. */
static void test_many_names(void)
{
    enum { EXCLUDED = 1000, SECONDS = 20 };
    static char texts[MANY_NAMES][8];
    static Label labels[MANY_NAMES];
    static bool seen[MANY_NAMES];
    for (size_t i = 0U; i < (size_t)MANY_NAMES; ++i) {
        (void)snprintf(texts[i], sizeof texts[i], "N%04zu", i);
        labels[i] = (Label){"label", texts[i], (int)(i % 51U), 0};
        seen[i] = false;
    }
    read_names("wire", labels, (size_t)MANY_NAMES);
    report(&left, labels, 0U, (size_t)MANY_NAMES - 1U);
    for (size_t i = 0U; i < (size_t)EXCLUDED; ++i) {
        CpSnapFinding *finding = add_finding(&left, "multiple_net_names");
        add_item(&left, labels, 0U);
        add_item(&left, labels, (2U * i) + 1U);
        finding->excluded = true;
    }
    const clock_t start = clock();
    cp_net_names_settle(&names, &left, "/r");
    const double used = (double)(clock() - start) / (double)CLOCKS_PER_SEC;
    check((bool)(used < (double)SECONDS), "many names", "time");
    size_t excluded = 0U;
    size_t open = 0U;
    for (size_t i = 0U; i < left.finding_count; ++i) {
        const CpSnapFinding *f = &left.findings[i];
        if (!cp_text_is(cp_snap_text(&left, f->rule), "multiple_net_names")) {
            continue;
        }
        const char *uuid = cp_snap_text(&left,
                                        left.items[f->items.start + 1U].uuid);
        const size_t at = (size_t)strtoul(&uuid[1], NULL, 10);
        const bool listed = (bool)(at % 2U == 1U && at < 2U * (size_t)EXCLUDED);
        check((bool)(at > 0U && at < (size_t)MANY_NAMES && !seen[at]
                     && f->excluded == listed), "many names", uuid);
        seen[at < (size_t)MANY_NAMES ? at : 0U] = true;
        excluded += f->excluded ? 1U : 0U;
        open += f->excluded ? 0U : 1U;
    }
    check((bool)(excluded == (size_t)EXCLUDED && !left.overflow
                 && open == (size_t)(MANY_NAMES - EXCLUDED - 1)), "many names",
          "one finding for each name");
}

/* A power symbol has no UUID here, so its place identifies it. KiCad writes a
 * place with the resolution of 100 nm. */
static void test_name_places(void)
{
    static const Label labels[] = {{"label", "A", 5, 0}, {"power", "P", 0, 0},
        {"power", "Q", 50, 0}, {"label", "Z", 40, 40}};
    static const struct {
        int64_t x;
        int64_t y;
        bool close;
    } cases[] = {{0, 0, true}, {99, -99, true}, {-99, 99, true},
                 {100, 0, false}, {-100, 0, false}, {0, 100, false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        read_names("wire", labels, 4U);
        report(&left, labels, 0U, 2U);
        left.items[2].x += cases[i].x;
        left.items[2].y += cases[i].y;
        cp_net_names_settle(&names, &left, "/r");
        check((bool)((left.finding_count == 4U) == cases[i].close), "places",
              cases[i].close ? "near" : "far");
    }
}

/* KiCad gives the findings and their items in a random order. */
static void test_finding_order(void)
{
    static const Label labels[] = {{"label", "A", 5, 0}, {"label", "B", 10, 0},
                                   {"label", "C", 15, 0}, {"power", "P", 20, 0}};
    static const char *const rules[] = {"wire_dangling", "label_dangling",
                                        "label_dangling", "pin_not_driven"};
    static const size_t items[] = {3U, 1U, 0U, 2U};
    for (size_t shift = 0U; shift < 4U; ++shift) {
        cp_snap_reset(&left);
        for (size_t i = 0U; i < 4U; ++i) {
            const size_t at = (i + shift) % 4U;
            CpSnapFinding *finding = add_finding(&left, rules[at]);
            finding->text = cp_snap_store(&left, rules[at]);
            for (size_t k = 0U; k < at; ++k) {
                add_item(&left, labels,
                         (items[at] + (shift % 2U == 0U ? k : at - 1U - k))
                             % 4U);
            }
        }
        cp_order_findings(&left, &work);
        if (shift == 0U) {
            right = left;
        }
        bool equal = (bool)(left.item_count == 6U && right.item_count == 6U);
        for (size_t i = 0U; i < 4U && equal; ++i) {
            const CpSnapFinding *a = &left.findings[i];
            const CpSnapFinding *b = &right.findings[i];
            equal = (bool)(cp_text_is(cp_snap_text(&left, a->rule),
                                      cp_snap_text(&right, b->rule))
                           && a->items.start == b->items.start
                           && a->items.count == b->items.count);
        }
        for (size_t i = 0U; i < 6U && equal; ++i) {
            equal = (bool)(left.items[i].x == right.items[i].x
                && cp_text_is(cp_snap_text(&left, left.items[i].uuid),
                              cp_snap_text(&right, right.items[i].uuid)));
        }
        check(equal, "finding order", "equal");
    }
    cp_order_findings(NULL, &work);
}

/* Four findings differ only in the text of an item, in the text after the
 * length of a path, or in the exclusion. Each order of KiCad gives one result. */
static void test_equal_findings(void)
{
    static char texts[4][1200];
    static char lines[2][LINE_CAP];
    for (size_t i = 0U; i < 4U; ++i) {
        (void)snprintf(texts[i], sizeof texts[i], i < 2U ? "Label 'A%s'"
                       : "Label 'B%s'", i % 2U == 0U ? "" : "2");
    }
    memset(texts[1], 'A', 1100U);
    memcpy(texts[0], texts[1], sizeof texts[0]);
    texts[1][1100] = '1';
    texts[0][1100] = '0';
    texts[1][1101] = '\0';
    texts[0][1101] = '\0';
    memcpy(texts[3], texts[2], sizeof texts[3]);
    for (size_t turn = 0U; turn < 24U; ++turn) {
        size_t list[4] = {0U, 1U, 2U, 3U};
        size_t rest = turn;
        cp_snap_reset(&left);
        for (size_t i = 0U; i < 4U; ++i) {
            const size_t pick = i + (rest % (4U - i));
            const size_t at = list[pick];
            rest /= 4U - i;
            list[pick] = list[i];
            CpSnapFinding *finding = add_finding(&left, "label_dangling");
            CpSnapItem *item = cp_snap_add_item(&left);
            if (finding != NULL && item != NULL) {
                finding->excluded = (bool)(at == 3U);
                item->text = cp_snap_store(&left, texts[at]);
            }
        }
        cp_order_findings(&left, &work);
        char *line = lines[turn == 0U ? 0U : 1U];
        size_t used = 0U;
        for (size_t i = 0U; i < 4U; ++i) {
            const CpSnapFinding *f = &left.findings[i];
            used += (size_t)snprintf(&line[used], (size_t)LINE_CAP - used,
                "%d %s;", (int)f->excluded,
                cp_snap_text(&left, left.items[f->items.start].text));
        }
        check((bool)(strcmp(lines[0], lines[turn == 0U ? 0U : 1U]) == 0),
              "equal findings", lines[1]);
    }
}

/* A long pin number has no effect on the names of the nets. */
static void test_names_definition(void)
{
    static const char text[] = "(kicad_sch (lib_symbols (symbol \"U\""
        " (symbol \"U_1_1\" " PIN("input", "EXPOSED_THERMAL_PAD") ")))"
        " (label \"A\" (at 0 0 0) (uuid \"L0\")))";
    check((bool)(cp_rv_map_read(&names.map, text, sizeof text - 1U)
                 != CP_KLIB_OK
                 && cp_rv_names_read(&names.map, text, sizeof text - 1U)
                     == CP_KLIB_OK
                 && cp_rv_follow(&names.map, CP_RV_WIRES) == 1U), "names",
          "long number");
}

/* The number of a pin can be too long for the reader of a library. A definition
 * that KiCad cannot read is an error here too, also that of a power symbol. */
static void test_names_refused(void)
{
    static const struct {
        const char *pin;
        const char *power;
        bool good;
        size_t names;
    } cases[] = {{PIN("power_in", "EXPOSED_THERMAL_PAD"), "", true, 1U},
        {PIN("power_in", "EXPOSED_THERMAL_PAD"), "(power global)", true, 2U},
        {PIN("passive", "EXPOSED_THERMAL_PAD") HIDDEN("hide", "2", ""), "",
         true, 1U},
        {HIDDEN("V", "EXPOSED_THERMAL_PAD", "(hide yes)"), "", true, 2U},
        {PIN("passive", "EXPOSED_THERMAL_PAD") HIDDEN("V", "2", "(hide no)"),
         "", true, 1U},
        {PIN("other_type", "1"), "(power global)", false, 0U},
        {"(pin power_in line (at A B 0))", "", false, 0U},
        {"(pin)", "(power global)", false, 0U}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const int length = snprintf(sheet, sizeof sheet, "(kicad_sch"
            " (lib_symbols (symbol \"U\" %s (symbol \"U_1_1\" %s)))"
            " (symbol (lib_id \"U\") (at 0 0 0))"
            " (label \"A\" (at 0 0 0) (uuid \"L0\")))", cases[i].power,
            cases[i].pin);
        const CpKlibStatus status = cp_rv_names_read(&names.map, sheet,
                                                     (size_t)length);
        check((bool)((status == CP_KLIB_OK) == cases[i].good
                     && names.map.name_count == cases[i].names),
              "refused", cases[i].pin);
    }
}

/* The reader of the names counts them, also after the limit of the objects, and
 * it does not read a drawing or the size of a text. */
static void test_names_limit(void)
{
    enum { OBJECTS = 16384 };
    static const struct {
        const char *object;
        size_t count;
        size_t labels;
        CpKlibStatus map;
        CpKlibStatus names;
    } cases[] = {
        {"(wire (pts (xy 0 0) (xy 9 0)))", 8U, 3U, CP_KLIB_OK, CP_KLIB_OK},
        {"(text \"T\" (at 0 0 0) (effects (font (size 0 0))))", 1U, 3U,
         CP_KLIB_MALFORMED, CP_KLIB_OK},
        {"(rectangle)", OBJECTS, 3U, CP_KLIB_LIMIT, CP_KLIB_OK},
        {"(wire (pts (xy 0 0) (xy 9 0)))", OBJECTS, 2U, CP_KLIB_LIMIT,
         CP_KLIB_LIMIT},
        {"(junction (at 0 0))", OBJECTS, 3U, CP_KLIB_LIMIT, CP_KLIB_LIMIT},
        {"(symbol (at 0 0)(instances (project \"p\" (path \"/a\" (unit 1))"
         "(path \"/b\" (unit 1)))))", (OBJECTS / 2) + 1, 3U, CP_KLIB_LIMIT,
         CP_KLIB_LIMIT}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        size_t used = (size_t)snprintf(sheet, sizeof sheet, "(kicad_sch");
        for (size_t k = 0U; k < cases[i].count; ++k) {
            used += (size_t)snprintf(&sheet[used], sizeof sheet - used, "%s",
                                     cases[i].object);
        }
        for (size_t k = 0U; k < cases[i].labels; ++k) {
            used += (size_t)snprintf(&sheet[used], sizeof sheet - used,
                "(label \"N%zu\" (at 0 0 0) (effects (font (size 1 1))))", k);
        }
        (void)snprintf(&sheet[used], sizeof sheet - used, ")");
        check((bool)(cp_rv_map_read(&names.map, sheet, strlen(sheet))
                     == cases[i].map), "limit", "map");
        check((bool)(cp_rv_names_read(&names.map, sheet, strlen(sheet))
                     == cases[i].names
                     && names.map.name_count == cases[i].labels), "limit",
              cases[i].object);
        check((bool)(cp_rv_names_read(&names.map, sheet, strlen(sheet) - 1U)
                     == CP_KLIB_MALFORMED && names.map.name_count == 0U),
              "limit", "cut");
    }
}

int main(void)
{
    test_pin_lists();
    test_pin_orders();
    test_pin_uuids();
    test_pin_twice();
    test_pin_escapes();
    test_definition_limit();
    test_pin_refusals();
    test_names();
    test_names_unchanged();
    test_names_excluded();
    test_names_compared();
    test_many_names();
    test_name_places();
    test_finding_order();
    test_equal_findings();
    test_names_definition();
    test_names_refused();
    test_names_limit();
    test_pin_texts();
    if (failures == 0) {
        return puts("PASS sheet rules") < 0 ? 1 : 0;
    }
    return 1;
}
