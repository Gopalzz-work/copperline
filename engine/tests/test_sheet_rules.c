#include <stdio.h>
#include <string.h>
#include "../src/net_names.h"
#include "../src/sheet_pins.h"
#include "../src/snapshot_compare.h"
#include "../src/text.h"

/* KiCad takes the pin of a symbol and the second name of a net at random. These
 * tests give each choice of KiCad to the readers, and the result must be equal.
 * The case installed_findings_real_kicad has the same rules with KiCad. */
enum { TEXT_CAP = 65536, LINE_CAP = 8192 };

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
#define SYMBOL "c0000000-0000-4000-8000-000000000001"
#define FIRST "f0000000-0000-4000-8000-000000000001"
#define SECOND "f0000000-0000-4000-8000-000000000002"
#define THIRD "f0000000-0000-4000-8000-000000000003"

/* R has the pins 2 and 10 in unit 1 and 1 in unit 2. T has 5 two times, and a
 * pin of the second body style. S has one pin for two numbers. */
static const char definitions[] = "(kicad_sch (version 20260306) (lib_symbols "
    "(symbol \"L:R\" (symbol \"R_1_1\" " PIN("passive", "2")
    PIN("passive", "10") ") (symbol \"R_2_1\" " PIN("passive", "1") "))"
    "(symbol \"T\" (symbol \"T_1_1\" " PIN("passive", "5")
    PIN("passive", "5") ") (symbol \"T_1_2\" " PIN("passive", "9") "))"
    "(symbol \"L:S\" (symbol \"S_1_1\" " PIN("passive", "[3,4]") ")))";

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

static void test_pin_refusals(void)
{
    size_t written = 1U;
    (void)make_sheet("R", "", "");
    (void)complete(NULL, strlen(sheet), CP_KLIB_LIMIT, "small output");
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

/* A line from 0 0 to 50 0, a wire at y = 10, and the labels. The UUID of a
 * label has its place in the list. */
static void read_names(const char *line, const Label *labels, size_t count)
{
    size_t used = 0U;
    int put = snprintf(sheet, sizeof sheet, "(kicad_sch (version 20260306) "
        "(lib_symbols (symbol \"power:P\" (power global) (symbol \"P_1_1\" "
        PIN("power_in", "1") "))) (%s (pts (xy 0 0) (xy 50 0))) "
        "(wire (pts (xy 0 10) (xy 50 10)))", line);
    for (size_t i = 0U; i < count && put > 0; ++i) {
        const Label *l = &labels[i];
        used += (size_t)put;
        put = cp_text_is(l->kind, "power")
            ? snprintf(&sheet[used], sizeof sheet - used,
                "(symbol (lib_id \"power:P\") (at %d %d 0) (unit 1) (uuid \"P%zu\")"
                " (property \"Reference\" \"#PWR1\" (at 0 0 0))"
                " (property \"Value\" \"%s\" (at 0 0 0)))",
                l->x, l->y, i, l->name)
            : snprintf(&sheet[used], sizeof sheet - used,
                "(%s \"%s\" (at %d %d 0) (uuid \"L%zu\"))", l->kind, l->name,
                l->x, l->y, i);
    }
    used += put > 0 ? (size_t)put : 0U;
    (void)snprintf(&sheet[used], sizeof sheet - used, ")");
    check((bool)(cp_rv_map_read(&names.map, sheet, strlen(sheet))
                 == CP_KLIB_OK), "map", line);
}

static void add_item(CpSnapshot *s, const Label *labels, size_t at)
{
    char uuid[32];
    const bool power = cp_text_is(labels[at].kind, "power");
    CpSnapItem *item = cp_snap_add_item(s);
    /* The UUID of a pin is not the UUID of its symbol. */
    (void)snprintf(uuid, sizeof uuid, power ? "pin%zu" : "L%zu", at);
    if (item != NULL) {
        item->uuid = cp_snap_store(s, uuid);
        item->text = cp_snap_store(s, "KiCad");
        item->x = (int64_t)labels[at].x * 1000000;
        item->y = (int64_t)labels[at].y * 1000000;
    }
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

int main(void)
{
    test_pin_lists();
    test_pin_orders();
    test_pin_uuids();
    test_pin_refusals();
    test_names();
    test_names_unchanged();
    test_names_excluded();
    test_names_compared();
    if (failures == 0) {
        return puts("PASS sheet rules") < 0 ? 1 : 0;
    }
    return 1;
}
