#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../src/finding_state.h"
#include "../src/net_members.h"
#include "../src/snapshot_compare.h"
#include "../src/text.h"

/* KiCad names one or two objects of a net with a fault. These tests give the
 * answer of KiCad to the reader of the members, and one more object on the net
 * must make another finding. The case installed_findings_real_kicad has the same
 * rules with KiCad. */
enum { TEXT_CAP = 4194304, LINE_CAP = 16384, FILES = 2, MANY = 10000,
       WIDTH = 1000, SECONDS = 20 };

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRvMap map; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpNetMembers members; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpNetPlaces places; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMarks marks; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
/* NULL, or the UUIDs that the file of the user has. */
static const CpMarks *known_ids; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpFindingStates states; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot left; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot right; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCompareWork work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpComparison result; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char sheet[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char many[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

/* Sheets */

#define PIN(type, number) "(pin " type " line (at 0 0 0) (length 0)" \
    " (name \"N\") (number \"" number "\"))"
#define PART(name, pins) "(symbol \"" name "\" (symbol \"" name "_1_1\" " \
    pins "))"
#define LINE(kind, id, from, to) "(" kind " (pts (xy " from ") (xy " to \
    ")) (uuid \"" id "\"))"
#define WIRE(id, from, to) LINE("wire", id, from, to)
#define BUS(id, from, to) LINE("bus", id, from, to)
#define NAME(kind, id, name, at) "(" kind " \"" name "\" (at " at \
    " 0) (uuid \"" id "\"))"
#define LABEL(id, name, at) NAME("label", id, name, at)
#define PORT(id, name, at) NAME("hierarchical_label", id, name, at)
#define GLOBAL(id, name, at) NAME("global_label", id, name, at)
#define MARK(id, at) "(no_connect (at " at ") (uuid \"" id "\"))"
#define ENTRY(id, at) "(bus_entry (at " at ") (size 1 1) (uuid \"" id "\"))"
#define USED(path, reference, unit) "(path \"" path "\" (reference \"" \
    reference "\") (unit " unit "))"
#define SYMBOL(id, part, reference, at, uses) "(symbol (lib_id \"" part \
    "\") (at " at " 0) (unit 1) (uuid \"" id "\") (property \"Reference\" \"" \
    reference "\" (at 0 0 0)) (property \"Value\" \"V\" (at 0 0 0))" \
    " (instances (project \"p\" " uses ")))"
#define U(id, part, reference, at) SYMBOL(id, part, reference, at, \
    USED("/r", reference, "1"))

/* ST has two pins at one place, and the second unit of TWO has the pin 2. FAR has
 * its second pin at another place. ALT can also be an output. LONG has a number that is no part number. */
static const char library[] = "(kicad_sch (version 20260306) (lib_symbols "
    PART("IN", PIN("input", "1")) PART("OUT", PIN("output", "1"))
    PART("PAS", PIN("passive", "1")) PART("NCT", PIN("no_connect", "1"))
    PART("ST", PIN("passive", "1") PIN("passive", "2"))
    PART("ST3", PIN("passive", "1") PIN("passive", "2") PIN("passive", "3"))
    PART("OPEN", PIN("passive", "1") PIN("no_connect", "2"))
    PART("LONG", PIN("input", "EXPOSED_THERMAL_PAD") PIN("input", "[7,8]"))
    "(symbol \"PW\" (power global) (symbol \"PW_1_1\" " PIN("power_in", "1")
    ")) (symbol \"TWO\" (symbol \"TWO_1_1\" " PIN("input", "1")
    ") (symbol \"TWO_2_1\" " PIN("input", "2") "))"
    "(symbol \"OLD\" (symbol \"OLD_1_1\" (pin input line (at 0 0 0) (length 0)"
    " (name \"~\") (number \"1\"))))"
    "(symbol \"NEW\" (symbol \"NEW_1_1\" (pin input line (at 0 0 0) (length 0)"
    " (name \"\") (number \"1\"))))"
    "(symbol \"MANY\" (symbol \"MANY_1_1\" " PIN("input", "1")
    ") (symbol \"MANY_2_1\" " PIN("input", "2") ") (symbol \"MANY_3_1\" "
    PIN("input", "3") "))"
    "(symbol \"FAR\" (symbol \"FAR_1_1\" " PIN("input", "1")
    "(pin input line (at 0.54 0 0) (length 0) (name \"N\") (number \"2\"))))"
    "(symbol \"ALT\" (symbol \"ALT_1_1\" (pin input line (at 0 0 0) (length 0)"
    " (name \"N\") (number \"1\") (alternate \"O\" output line)))))";

typedef struct {
    const char *file;
    const char *path;
    const char *body;
    const char *more;
} Use;

typedef struct {
    const char *rule;
    const char *text;
    const char *uuid;
    const char *item;
    int x;
    int y;
} Report;

static void add_item(CpSnapshot *s, const Report *r)
{
    CpSnapItem *item = cp_snap_add_item(s);
    if (item != NULL) {
        item->uuid = cp_snap_store(s, r->uuid);
        item->text = cp_snap_store(s, r->item);
        item->x = (int64_t)r->x * 1000000;
        item->y = (int64_t)r->y * 1000000;
    }
}

static void add_finding(CpSnapshot *s, const char *path, const Report *r)
{
    CpSnapFinding *finding = cp_snap_add_finding(s);
    if (finding != NULL) {
        finding->rule = cp_snap_store(s, r->rule);
        finding->severity = cp_snap_store(s, "error");
        finding->sheet = cp_snap_store(s, path);
        finding->text = cp_snap_store(s, r->text);
        add_item(s, r);
    }
}

static void add_sheets(CpSnapshot *s, const Use *uses, size_t count)
{
    cp_snap_reset(s);
    s->has_findings = true;
    for (size_t i = 0U; i < count; ++i) {
        CpSnapSheet *own = cp_snap_add_sheet(s);
        own->path = cp_snap_store(s, uses[i].path);
        own->name = cp_snap_store(s, uses[i].path);
        own->file = cp_snap_store(s, uses[i].file);
    }
}

/* The pin of a part in the netlist. A new name makes a new net. */
static void add_pin(CpSnapshot *s, const char *reference, const char *number, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *net)
{
    size_t own = 0U;
    while (own < s->net_count
           && !cp_text_is(cp_snap_text(s, s->nets[own].name), net)) {
        own++;
    }
    if (own == s->net_count) {
        cp_snap_add_net(s)->name = cp_snap_store(s, net);
    }
    CpSnapComponent *part = cp_snap_add_component(s);
    part->reference = cp_snap_store(s, reference);
    CpSnapPin *pin = cp_snap_add_pin(s);
    pin->component = s->component_count - 1U;
    pin->number = cp_snap_store(s, number);
    pin->net = own;
}

static void read_step(CpSnapshot *s, const Use *uses, size_t count,
                      bool second)
{
    for (size_t i = 0U; i < count; ++i) {
        bool known = false;
        for (size_t k = 0U; k < i; ++k) {
            known = (bool)(known || cp_text_is(uses[k].file, uses[i].file));
        }
        if (known) {
            continue;
        }
        const int length = snprintf(sheet, sizeof sheet, "%s %s %s)", library,
                                    uses[i].body, uses[i].more);
        check((bool)(length > 0 && (size_t)length < sizeof sheet), "sheet",
              uses[i].file);
        const CpNetSheet own = {s, &map, known_ids, &places, 0U};
        cp_findings_text(&states, uses[i].file, sheet, strlen(sheet), second);
        if (cp_rv_names_read(&map, sheet, strlen(sheet)) != CP_KLIB_OK) {
            cp_members_lose(&members, s, uses[i].file);
            cp_findings_lose(&states);
            continue;
        }
        cp_net_read_places(&own);
        if (cp_members_need(&members, s, uses[i].file, second)) {
            cp_members_sheet(&members, &own, uses[i].file, second);
        }
        cp_findings_read(&states, &own, uses[i].file, second);
    }
}

/* The steps of the command. */
static void settle(CpSnapshot *s, const Use *uses, size_t count)
{
    cp_members_start(&members, s);
    cp_findings_start(&states, s);
    read_step(s, uses, count, false);
    cp_members_join(&members, s);
    cp_findings_join(&states, s);
    read_step(s, uses, count, true);
    cp_findings_finish(&states, s);
    cp_members_finish(&members, s);
    cp_findings_explain(s, sheet, sizeof sheet);
    cp_order_findings(s, &work);
    check((bool)!s->overflow, "settle", "overflow");
}

/* The texts of the items of a finding. */
static void list_items(const CpSnapshot *s, size_t finding, char text[LINE_CAP])
{
    size_t used = 0U;
    text[0] = '\0';
    for (size_t i = 0U; finding < s->finding_count
                        && i < s->findings[finding].items.count; ++i) {
        const CpSnapItem *item = &s->items[s->findings[finding].items.start + i];
        const int put = snprintf(&text[used], (size_t)LINE_CAP - used, "%s%s",
                                 i == 0U ? "" : "; ",
                                 cp_snap_text(s, item->text));
        used += put > 0 ? (size_t)put : 0U;
    }
}

static void expect_items(const CpSnapshot *s, const char *label,
                         const char *expected)
{
    char text[LINE_CAP];
    list_items(s, 0U, text);
    check((bool)(s->finding_count == 1U && cp_text_is(text, expected)), label,
          text);
}

static void expect_classes(const char *label, size_t new_count, size_t fixed, // NOLINT(bugprone-easily-swappable-parameters)
                           size_t moved)
{
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
    cp_compare_findings(&left, &right, &work, &result);
    check((bool)(result.classes[CP_FINDING_NEW] == new_count
                 && result.classes[CP_FINDING_FIXED] == fixed
                 && result.classes[CP_FINDING_MOVED] == moved), label,
          "new, fixed and moved");
}

static bool is_lost(const CpSnapshot *s, size_t finding)
{
    return (bool)(finding < s->finding_count
        && cp_finding_is_unsure(s, &s->findings[finding]));
}

/* Rules */

typedef struct {
    const char *rule;
    const char *text;
    const char *body;
    const char *more;
    /* The objects that KiCad can name, the last one only with more. */
    Report choices[3];
    size_t choice_count;
    const char *before;
    const char *after;
} RuleCase;

#define AT(id, text, x, y) {"", "", id, text, x, y}

static const RuleCase rule_cases[] = {
    {"bus_to_net_conflict", "KiCad", BUS("b1", "0 0", "9 0")
        LABEL("l1", "A[0..1]", "1 0") LABEL("l2", "N0", "2 0"),
     LABEL("l3", "N1", "3 0"),
     {AT("l2", "", 2, 0), AT("l1", "", 1, 0), AT("l3", "", 3, 0)}, 3U,
     "Bus; Label 'A[0..1]'; Label 'N0'",
     "Bus; Label 'A[0..1]'; Label 'N0'; Label 'N1'"},
    {"net_not_bus_member", "KiCad", BUS("b1", "0 0", "30 0")
        LABEL("l1", "A[0..1]", "1 0") WIRE("w1", "3 1", "20 1")
        LABEL("l2", "Z", "9 1") ENTRY("e1", "2 0"), ENTRY("e2", "19 0"),
     {AT("e1", "", 2, 0), AT("e1", "", 3, 1), AT("e2", "", 19, 0)}, 3U,
     "Bus entry; Label 'Z'", "Bus entry; Bus entry; Label 'Z'"},
    {"wire_dangling", "KiCad", WIRE("w1", "0 0", "1 0") WIRE("w2", "1 0", "2 0"),
     WIRE("w3", "2 0", "3 0"),
     {AT("w1", "", 0, 0), AT("w2", "", 1, 0), AT("w3", "", 2, 0)}, 3U,
     "Wire; Wire", "Wire; Wire; Wire"},
    {"pin_not_connected", "KiCad", U("s1", "ST", "U1", "0 0"),
     U("s2", "PAS", "U2", "0 0"),
     {AT("", "Symbol U1 Pin 1 [N]", 0, 0), AT("", "Symbol U1 Pin 2 [N]", 0, 0),
      AT("", "Symbol U2 Pin 1 [N]", 0, 0)}, 3U,
     "Symbol U1 Pin 1 [N, Passive]; Symbol U1 Pin 2 [N, Passive]",
     "Symbol U1 Pin 1 [N, Passive]; Symbol U1 Pin 2 [N, Passive]; "
     "Symbol U2 Pin 1 [N, Passive]"},
    {"bus_to_bus_conflict", "KiCad", BUS("b1", "0 0", "9 0")
        GLOBAL("l1", "A{}", "1 0") PORT("l2", "B{}", "2 0"),
     PORT("l3", "C{}", "3 0"),
     {AT("l1", "", 1, 0), AT("l2", "", 2, 0), AT("l3", "", 3, 0)}, 3U,
     "Global label 'A{}'; Hierarchical label 'B{}'",
     "Global label 'A{}'; Hierarchical label 'B{}'; Hierarchical label 'C{}'"},
    {"no_connect_connected", "KiCad", U("s1", "PAS", "U1", "0 0")
        WIRE("w1", "0 0", "5 0") WIRE("w2", "5 0", "9 0") MARK("m1", "9 0"),
     U("s2", "PAS", "U2", "5 0"),
     {AT("", "Symbol U1 Pin 1 [N]", 0, 0), AT("m1", "", 9, 0),
      AT("", "Symbol U2 Pin 1 [N]", 5, 0)}, 3U,
     "No-connect mark; Symbol U1 Pin 1 [N, Passive]",
     "No-connect mark; Symbol U1 Pin 1 [N, Passive]; "
     "Symbol U2 Pin 1 [N, Passive]"},
    {"no_connect_connected", "Pin with 'no connection' type is connected",
     U("s1", "NCT", "U1", "0 0") WIRE("w1", "0 0", "9 0"),
     WIRE("w2", "0 0", "0 9"),
     {AT("", "Symbol U1 Pin 1 [N]", 0, 0),
      AT("", "Symbol U1 Pin 1 [N]", 0, 0)}, 2U,
     "Symbol U1 Pin 1 [N, Unconnected]; Wire",
     "Symbol U1 Pin 1 [N, Unconnected]; Wire; Wire"},
    {"label_dangling", "KiCad", LABEL("l1", "LX", "0 0"),
     LABEL("l2", "LX", "5 0"), {AT("l1", "", 0, 0), AT("l1", "", 0, 0),
      AT("l2", "", 5, 0)}, 3U, "Label 'LX'", "Label 'LX'; Label 'LX'"},
    {"pin_to_pin", "KiCad", U("s1", "OUT", "U1", "0 0")
        U("s2", "OUT", "U2", "5 0") WIRE("w1", "0 0", "5 0")
        WIRE("w2", "5 0", "9 0"),
     U("s3", "OUT", "U3", "9 0"),
     {AT("", "Symbol U1 Pin 1 [N]", 0, 0), AT("", "Symbol U2 Pin 1 [N]", 5, 0),
      AT("", "Symbol U3 Pin 1 [N]", 9, 0)}, 3U,
     "Symbol U1 Pin 1 [N, Output]; Symbol U2 Pin 1 [N, Output]",
     "Symbol U1 Pin 1 [N, Output]; Symbol U2 Pin 1 [N, Output]; "
     "Symbol U3 Pin 1 [N, Output]"},
    /* A passive pin is on the net, but it needs no driver. */
    {"pin_not_driven", "KiCad", U("s1", "IN", "U1", "0 0")
        U("s2", "PAS", "U2", "5 0") WIRE("w1", "0 0", "5 0")
        WIRE("w2", "5 0", "9 0"),
     U("s3", "IN", "U3", "9 0"),
     {AT("", "Symbol U1 Pin 1 [N]", 0, 0), AT("", "Symbol U1 Pin 1 [N]", 0, 0),
      AT("", "Symbol U3 Pin 1 [N]", 9, 0)}, 3U,
     "Symbol U1 Pin 1 [N, Input]",
     "Symbol U1 Pin 1 [N, Input]; Symbol U3 Pin 1 [N, Input]"},
    {"power_pin_not_driven", "KiCad", U("s1", "PW", "#PWR1", "0 0")
        WIRE("w1", "0 0", "9 0"), U("s3", "IN", "U3", "9 0"),
     {AT("", "Symbol #PWR1 Pin 1 [V]", 0, 0),
      AT("", "Symbol #PWR1 Pin 1 [V]", 0, 0),
      AT("", "Symbol U3 Pin 1 [N]", 9, 0)}, 3U,
     "Symbol #PWR1 Pin 1 [V, Power input]",
     "Symbol #PWR1 Pin 1 [V, Power input]; Symbol U3 Pin 1 [N, Input]"},
    {"no_connect_dangling", "KiCad", MARK("m1", "0 0") WIRE("w1", "0 0", "9 0"),
     MARK("m2", "9 0"), {AT("m1", "", 0, 0), AT("m1", "", 0, 0),
      AT("m2", "", 9, 0)}, 3U, "No-connect mark",
     "No-connect mark; No-connect mark"}
};

static void run_case(CpSnapshot *s, const RuleCase *c, size_t choice, // NOLINT(bugprone-easily-swappable-parameters)
                     bool more)
{
    const Use use = {"a", "/r", c->body, more ? c->more : ""};
    Report report = c->choices[choice];
    report.rule = c->rule;
    report.text = c->text;
    add_sheets(s, &use, 1U);
    add_finding(s, "/r", &report);
    settle(s, &use, 1U);
}

/* Each object that KiCad can name gives one list. One more object makes a new
 * finding and a fixed one, also if KiCad names the same object as before. */
static void test_rules(void)
{
    for (size_t i = 0U; i < sizeof rule_cases / sizeof rule_cases[0]; ++i) {
        const RuleCase *c = &rule_cases[i];
        for (size_t k = 0U; k < c->choice_count; ++k) {
            run_case(&left, c, k % 2U, false);
            expect_items(&left, c->rule, c->before);
            run_case(&right, c, k, true);
            expect_items(&right, c->rule, c->after);
            expect_classes(c->rule, 1U, 1U, 0U);
        }
        run_case(&left, c, 0U, false);
        run_case(&right, c, 1U, false);
        expect_classes(c->rule, 0U, 0U, 0U);
        check(cp_members_has_rule(c->rule), c->rule, "in the list");
    }
    check((bool)(!cp_members_has_rule("endpoint_off_grid")
                 && !cp_members_has_rule("multiple_net_names")
                 && !cp_members_has_rule(NULL)
                 && !cp_members_is_partial("pin_not_driven")
                 && !cp_members_is_partial(NULL)
                 && cp_members_is_partial("net_not_bus_member")
                 && cp_members_is_partial("bus_to_bus_conflict")
                 && cp_members_is_partial("no_connect_connected")),
          "rules", "another rule");
}

/* The text of the finding says what the list has. */
static void test_sentence(void)
{
    run_case(&left, &rule_cases[7], 0U, false);
    check(cp_text_is(cp_snap_text(&left, left.findings[0].text),
                     "A label is not connected."), "sentence", "one object");
    run_case(&left, &rule_cases[7], 0U, true);
    check(cp_text_is(cp_snap_text(&left, left.findings[0].text),
        "A label is not connected. The list has all 2 objects that the rule "
        "examines there, also those without a fault."), "sentence", "all");
}

/* Many members */

/* Many labels with one text, and the last one can have another text. */
static void write_many(size_t count, const char *last)
{
    size_t used = 0U;
    for (size_t i = 0U; i < count; ++i) {
        const int put = snprintf(&many[used], sizeof many - used,
            LABEL("l%05zu", "%s", "%zu %zu"),
            i + 1U == count ? last : "LX", i % WIDTH, i / WIDTH, i);
        used += put > 0 && (size_t)put < sizeof many - used ? (size_t)put : 0U;
    }
}

static void run_many(CpSnapshot *s, size_t count, const char *last)
{
    const Use use = {"a", "/r", "", many};
    const Report report = {"label_dangling", "KiCad", "l00000", "", 0, 0};
    write_many(count, last);
    add_sheets(s, &use, 1U);
    add_finding(s, "/r", &report);
    settle(s, &use, 1U);
}

/* The report has a fixed number of members and one hash of all of them. */
static void test_many_members(void)
{
    char text[LINE_CAP];
    const clock_t start = clock();
    run_many(&left, (size_t)MANY, "LX");
    const double used = (double)(clock() - start) / (double)CLOCKS_PER_SEC;
    check((bool)(used < (double)SECONDS), "many", "time");
    list_items(&left, 0U, text);
    check((bool)(left.item_count == (size_t)CP_MEMBERS_LISTED + 1U
                 && strstr(text, "; and 9992 more. Hash of all: fnv1a64:")
                     != NULL), "many", text);
    run_many(&right, (size_t)MANY, "LX");
    expect_classes("many: equal", 0U, 0U, 0U);
    /* The changed member is not in the list. */
    run_many(&right, (size_t)MANY, "LZ");
    expect_classes("many: a name", 1U, 1U, 0U);
    run_many(&right, (size_t)MANY + 1U, "LX");
    expect_classes("many: one more", 1U, 1U, 0U);
}

/* More findings than the report limits. Each one has a net of its own. */
static void test_many_findings(void)
{
    enum { COUNT = 3000 };
    const Use use = {"a", "/r", "", many};
    size_t used = 0U;
    add_sheets(&left, &use, 1U);
    for (size_t i = 0U; i < (size_t)COUNT; ++i) {
        char id[32];
        const int put = snprintf(&many[used], sizeof many - used,
            LABEL("a%05zu", "L%zu", "%zu %zu") LABEL("b%05zu", "L%zu", "%zu %zu"),
            i, i % WIDTH, i / WIDTH, i, i, i % WIDTH, 50U + (i / WIDTH), i);
        used += put > 0 && (size_t)put < sizeof many - used ? (size_t)put : 0U;
        (void)snprintf(id, sizeof id, "%c%05zu", i % 2U == 0U ? 'a' : 'b', i);
        const int x = (int)(i % WIDTH);
        const int y = (int)(i / WIDTH);
        const Report report = {"label_dangling", "KiCad", id, "", x,
                               i % 2U == 0U ? y : y + 50};
        add_finding(&left, "/r", &report);
        /* KiCad can name both objects. */
        if (i % 3U == 0U) {
            (void)snprintf(id, sizeof id, "%c%05zu", i % 2U == 0U ? 'b' : 'a', i);
            const Report twice = {"label_dangling", "KiCad", id, "", x,
                                  i % 2U == 0U ? y + 50 : y};
            add_finding(&left, "/r", &twice);
        }
    }
    const clock_t start = clock();
    settle(&left, &use, 1U);
    const double time = (double)(clock() - start) / (double)CLOCKS_PER_SEC;
    check((bool)(time < (double)SECONDS), "many findings", "time");
    check((bool)(left.finding_count == (size_t)COUNT
                 && left.item_count == 2U * (size_t)COUNT), "many findings",
          "one finding for each net");
}

/* A long name keeps its start, whole characters and a hash. */
static void test_long_name(void)
{
    char name[700];
    char text[LINE_CAP];
    const char *const ends[] = {"x", "y"};
    CpSnapshot *const sides[] = {&left, &right};
    for (size_t shift = 0U; shift < 2U; ++shift) {
        for (size_t i = 0U; i < 2U; ++i) {
            size_t at = shift;
            name[0] = 'A';
            while (at < 600U) {
                memcpy(&name[at], "\xC3\xA4", 2U);
                at += 2U;
            }
            (void)snprintf(&name[at], sizeof name - at, "%s", ends[i]);
            (void)snprintf(many, sizeof many, LABEL("l1", "%s", "0 0"), name);
            const Use use = {"a", "/r", "", many};
            const Report report = {"label_dangling", "KiCad", "l1", "", 0, 0};
            add_sheets(sides[i], &use, 1U);
            add_finding(sides[i], "/r", &report);
            settle(sides[i], &use, 1U);
        }
        list_items(&left, 0U, text);
        const char *cut = strstr(text, "... fnv1a64:");
        check((bool)(cut != NULL && strlen(text) < (size_t)CP_MEMBER_TEXT_CAP
                     && (unsigned char)cut[-1] == 0xA4U), "long name", text);
        expect_classes("long name", 1U, 1U, 0U);
    }
}

/* Positions */

/* An object with a UUID can move. Without a UUID, its place identifies it. */
static void test_moved(void)
{
    static const char *const bodies[] = {
        LABEL("l1", "LX", "0 0") LABEL("l2", "LX", "5 0"),
        LABEL("l1", "LX", "0 0") LABEL("l2", "LX", "7 0"),
        "(label \"LX\" (at 0 0 0)) (label \"LX\" (at 5 0 0))",
        "(label \"LX\" (at 0 0 0)) (label \"LX\" (at 7 0 0))"};
    for (size_t i = 0U; i < 4U; i += 2U) {
        const Report report = {"label_dangling", "KiCad", i == 0U ? "l1" : "k",
                               "", 0, 0};
        const Use before = {"a", "/r", bodies[i], ""};
        const Use after = {"a", "/r", bodies[i + 1U], ""};
        add_sheets(&left, &before, 1U);
        add_finding(&left, "/r", &report);
        settle(&left, &before, 1U);
        expect_items(&left, "moved", "Label 'LX'; Label 'LX'");
        add_sheets(&right, &after, 1U);
        add_finding(&right, "/r", &report);
        settle(&right, &after, 1U);
        expect_classes("moved", i == 0U ? 0U : 1U, i == 0U ? 0U : 1U,
                       i == 0U ? 1U : 0U);
    }
}

/* Pins */

static void expect_pins(const char *label, const char *body,
                        const Report *report, const char *expected)
{
    const Use use = {"a", "/r", body, ""};
    add_sheets(&left, &use, 1U);
    add_finding(&left, "/r", report);
    settle(&left, &use, 1U);
    expect_items(&left, label, expected);
}

static void test_pins(void)
{
    static const Report driven = {"pin_not_driven", "KiCad", "",
                                  "Symbol U1 Pin 1 [N]", 0, 0};
    static const Report second = {"pin_not_driven", "KiCad", "",
                                  "Symbol U1 Pin 2 [N]", 0, 0};
    static const Report pad = {"pin_not_driven", "KiCad", "",
                               "Symbol U1 Pin 7 [N]", 0, 0};
    expect_pins("unit 1", SYMBOL("s1", "TWO", "U1", "0 0",
                                 USED("/r", "U1", "1")), &driven,
                "Symbol U1 Pin 1 [N, Input]");
    expect_pins("unit 2", SYMBOL("s1", "TWO", "U1", "0 0",
                                 USED("/r", "U1", "2")), &second,
                "Symbol U1 Pin 2 [N, Input]");
    expect_pins("number", U("s1", "LONG", "U1", "0 0"), &pad,
                "Symbol U1 Pin EXPOSED_THERMAL_PAD [N, Input]; "
                "Symbol U1 Pin [7,8] [N, Input]");
    /* The placed pin has another function, so it is an output now. */
    expect_pins("function", U("s1", "IN", "U1", "0 0")
                "(symbol (lib_id \"ALT\") (at 0 0 0) (unit 1) (uuid \"s2\")"
                " (pin \"1\" (uuid \"p1\") (alternate \"O\"))"
                " (property \"Reference\" \"U2\" (at 0 0 0)))"
                U("s3", "ALT", "U3", "0 0"), &driven,
                "Symbol U1 Pin 1 [N, Input]; Symbol U3 Pin 1 [N, Input]");
}

/* The forms of a definition that KiCad reads, and damaged ones. */
static void test_definitions(void)
{
    static const struct {
        const char *text;
        bool good;
    } cases[] = {
        {"(symbol \"A\" (power) (symbol \"A_1_1\" (pin input line hide"
         " (at 0 0 0) (length 0) (name \"N\") (number \"1\"))))", true},
        {"(symbol \"A\" (power local) (symbol \"A_0_1\" (pin input line"
         " (hide no) (at 0 0 0) (number 1) (name N))))", true},
        {"(symbol \"A\" (pin input line (at 0 0 0) (number \"1\")))", true},
        {"(symbol \"A\" (symbol \"A\" " PIN("input", "1") "))", false},
        {"(symbol \"A\" (symbol \"A_1\" " PIN("input", "1") "))", false},
        {"(symbol \"A\" (symbol \"_1_1\" " PIN("input", "1") "))", true},
        {"(symbol \"A\" (symbol \"A_x_1\" " PIN("input", "1") "))", false},
        {"(symbol \"A\" (symbol (pin input line)))", false},
        {"(symbol \"A\" (symbol \"A_1_1\" " PIN("other", "1") "))", false},
        {"(symbol \"A\" (symbol \"A_1_1\" (pin)))", false},
        {"(symbol \"A\" (symbol \"A_1_1\" (pin input line (at x 0 0))))",
         false},
        {"(symbol \"A\" (symbol \"A_1_1\" (pin input line (name (x)))))",
         false},
        {"(symbol \"A\" (symbol \"A_1_1\" (pin input line", false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        (void)snprintf(sheet, sizeof sheet, "(kicad_sch (version 20260306)"
            " (lib_symbols %s)%s)", cases[i].text, U("s1", "A", "U1", "0 0"));
        const CpKlibStatus status = cp_rv_names_read(&map, sheet, strlen(sheet));
        check((bool)((status == CP_KLIB_OK) == cases[i].good), "definition",
              cases[i].text);
    }
}

/* Only an alternate function of the pin itself changes the type. */
static void test_functions(void)
{
    static const char *const placed[] = {"(alternate \"X\")", "(alternate O)",
        "(alternate \"BAD\")", "(uuid \"p\")"};
    static const char part[] = "(kicad_sch (version 20260306) (lib_symbols"
        " (symbol \"A\" (symbol \"A_1_1\" (pin input line (at 0 0 0)"
        " (name \"N\") (number \"1\") (alternate (x))"
        " (alternate \"BAD\" other line) (alternate \"O\" output line)))))"
        " (symbol (lib_id \"A\") (at 0 0 0) (unit 1) (pin \"1\" %s)))";
    for (size_t i = 0U; i < sizeof placed / sizeof placed[0]; ++i) {
        (void)snprintf(sheet, sizeof sheet, part, placed[i]);
        const CpKlibStatus status = cp_rv_names_read(&map, sheet, strlen(sheet));
        check((bool)((i == 1U || status == CP_KLIB_OK)
                     && (status != CP_KLIB_OK
                         || (map.pin_count == 1U
                             && map.pins[0].type == CP_PIN_INPUT))),
              "function", placed[i]);
    }
}

/* The first object of KiCad is a wire that starts at another place. */
static void test_far_wire(void)
{
    const Use use = {"a", "/r", U("s1", "NCT", "U1", "0 0")
        WIRE("w1", "9 0", "0 0") WIRE("w2", "9 0", "9 9"), ""};
    const Report wire = {"no_connect_connected",
        "Pin with 'no connection' type is connected", "w1", "Wire", 9, 0};
    const Report pin = {"", "", "", "Symbol U1 Pin 1 [N]", 0, 0};
    add_sheets(&left, &use, 1U);
    add_finding(&left, "/r", &wire);
    add_item(&left, &pin);
    settle(&left, &use, 1U);
    expect_items(&left, "far wire", "Symbol U1 Pin 1 [N, Unconnected]; Wire");
}

/* KiCad reports a power symbol that touches nothing for itself, and the net of
 * its name one more time. */
static void test_power_symbol(void)
{
    static const char body[] = U("s1", "PW", "#PWR1", "0 0")
        U("s2", "PW", "#PWR2", "9 0");
    const Use use = {"a", "/r", body, ""};
    const Report one = {"pin_not_connected", "KiCad", "",
                        "Symbol #PWR1 Pin 1 [V]", 0, 0};
    char text[LINE_CAP];
    add_sheets(&left, &use, 1U);
    add_finding(&left, "/r", &one);
    add_finding(&left, "/r", &one);
    settle(&left, &use, 1U);
    list_items(&left, 0U, text);
    check((bool)(left.finding_count == 2U && left.item_count == 3U),
          "power symbol", text);
}

/* Sheets */

static void run_sheets(CpSnapshot *s, const Use *uses, const Report *report,
                       const char *net)
{
    add_sheets(s, uses, (size_t)FILES);
    add_finding(s, "/r", report);
    if (net != NULL) {
        add_pin(s, "U1", "1", "/N");
        add_pin(s, "U2", "1", net);
    }
    settle(s, uses, (size_t)FILES);
}

/* The pin on the other sheet is on the net through a port, a global label, a
 * power symbol, or only in the netlist, as for a bus. */
static void test_sheets(void)
{
    static const char both[] = "Symbol U1 Pin 1 [N, Input] on sheet /r; "
                               "Symbol U2 Pin 1 [N, Input] on sheet /r/s";
    static const char far[] = SYMBOL("s2", "IN", "U2", "0 0",
                                     USED("/r/s", "U2", "1"));
    static const Report report = {"pin_not_driven", "KiCad", "",
                                  "Symbol U1 Pin 1 [N]", 0, 0};
    static const struct {
        const char *label;
        const char *top;
        const char *child;
        const char *net;
        bool joined;
    } cases[] = {
        {"port", "(sheet (at 0 0) (size 9 9) (uuid \"s\") (pin \"P\" input"
            " (at 0 0 180) (uuid \"h1\")))", PORT("h2", "P", "0 0"), NULL, true},
        {"other port", "(sheet (at 0 0) (size 9 9) (uuid \"s\") (pin \"P\" input"
            " (at 0 0 180) (uuid \"h1\")))", PORT("h2", "Q", "0 0"), NULL, false},
        {"global label", GLOBAL("h1", "G", "0 0"), GLOBAL("h2", "G", "0 0"),
         NULL, true},
        {"local label", LABEL("h1", "G", "0 0"), LABEL("h2", "G", "0 0"), NULL,
         false},
        {"netlist", "", "", "/N", true},
        {"other net", "", "", "/M", false}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char top[2048];
        (void)snprintf(top, sizeof top, "%s%s",
                       U("s1", "IN", "U1", "0 0"), cases[i].top);
        const Use uses[FILES] = {{"a", "/r", top, ""},
                                 {"b", "/r/s", far, cases[i].child}};
        run_sheets(&left, uses, &report, cases[i].net);
        expect_items(&left, cases[i].label, cases[i].joined ? both
                     : "Symbol U1 Pin 1 [N, Input]");
    }
}

/* Two uses of one file have their own references. KiCad reports a wire of a
 * child sheet at the root sheet. */
static void test_two_uses(void)
{
    static const char body[] = SYMBOL("s1", "IN", "U1", "0 0",
        USED("/r", "U1", "1") USED("/r/s", "U2", "1")) GLOBAL("g", "G", "0 0")
        WIRE("w1", "0 30", "9 30") WIRE("w2", "9 30", "20 30");
    static const Report pin = {"pin_not_driven", "KiCad", "",
                               "Symbol U2 Pin 1 [N]", 0, 0};
    static const Report wire = {"wire_dangling", "KiCad", "w2", "", 9, 30};
    const Use uses[FILES] = {{"a", "/r", body, ""}, {"a", "/r/s", body, ""}};
    add_sheets(&left, uses, (size_t)FILES);
    add_finding(&left, "/r/s", &pin);
    settle(&left, uses, (size_t)FILES);
    expect_items(&left, "two uses", "Symbol U1 Pin 1 [N, Input] on sheet /r; "
                 "Symbol U2 Pin 1 [N, Input] on sheet /r/s");
    const Use child[FILES] = {{"a", "/r", "", ""}, {"b", "/r/s", body, ""}};
    add_sheets(&left, child, (size_t)FILES);
    add_finding(&left, "/r", &wire);
    settle(&left, child, (size_t)FILES);
    expect_items(&left, "child sheet", "Wire; Wire");
}

/* States */

/* The same answer of KiCad for two projects, with one or two sheet files. word is
 * a part of the reason when the finding is never the same one, and same says that
 * the state must be equal. */
typedef struct {
    const char *label;
    const char *rule;
    Report item;
    const char *top[2];
    const char *child[2];
    const char *word;
    bool same;
} StateCase;

#define PARTS_AT(place) U("s1", "PAS", "U1", place " 0") \
    U("s2", "PAS", "U2", place " 9")
#define SHEET_FILE(name) name "(sheet (at 90 90) (size 9 9) (uuid \"s\"))"
#define PLACED(id, unit, at) "(symbol (lib_id \"MANY\") (at " at \
    " 0) (unit " unit ") (uuid \"" id "\") (property \"Reference\" \"U1\"" \
    " (at 0 0 0)))"

/* A bus and a label that no entry connects, and a change at the end of the bus. */
#define MEMBER(bus, name, more) BUS("b1", "0 50", "9 50") \
    LABEL("l5", bus, "0 50") LABEL("l1", name, "0 0") more
#define FAR_LABEL LABEL("l6", "ZZ", "9 50")

static const StateCase state_cases[] = {
    /* The object is in the list before it is faulty. */
    {"a label leaves its wire", "label_dangling", AT("l1", "", 40, 40),
     {LABEL("l1", "LX", "40 40") LABEL("l2", "LX", "2 0") WIRE("w1", "0 0", "9 0"),
      LABEL("l1", "LX", "40 40") LABEL("l2", "LX", "2 5")
          WIRE("w1", "0 0", "9 0")}, {NULL, NULL}, NULL, false},
    {"a wire leaves its label", "label_dangling", AT("l1", "", 40, 40),
     {LABEL("l1", "LX", "40 40") LABEL("l2", "LX", "2 0") WIRE("w1", "0 0", "9 0"),
      LABEL("l1", "LX", "40 40") LABEL("l2", "LX", "2 0")
          WIRE("w1", "0 5", "9 5")}, {NULL, NULL}, NULL, false},
    {"the parts of a label go away", "label_dangling", AT("l1", "", 40, 40),
     {LABEL("l1", "LX", "40 40") LABEL("l2", "LX", "0 0") PARTS_AT("0"),
      LABEL("l1", "LX", "40 40") LABEL("l2", "LX", "0 0") PARTS_AT("5")},
     {NULL, NULL}, NULL, false},
    {"a bus gets another name", "net_not_bus_member", AT("e1", "", 2, 0),
     {BUS("b1", "0 0", "9 0") LABEL("l1", "A[0..1]", "1 0") ENTRY("e1", "2 0")
          BUS("b2", "20 0", "29 0") LABEL("l2", "Z[0..1]", "21 0")
          ENTRY("e2", "22 0") WIRE("w1", "3 1", "23 1") LABEL("l3", "Z0", "9 1"),
      BUS("b1", "0 0", "9 0") LABEL("l1", "A[0..1]", "1 0") ENTRY("e1", "2 0")
          BUS("b2", "20 0", "29 0") LABEL("l2", "Q[0..1]", "21 0")
          ENTRY("e2", "22 0") WIRE("w1", "3 1", "23 1") LABEL("l3", "Z0", "9 1")},
     {NULL, NULL}, NULL, false},
    {"the other end of a wire opens", "unconnected_wire_endpoint",
     AT("w1", "", 0, 0),
     {WIRE("w1", "0 0", "9 0") U("s1", "PAS", "U1", "0 0"),
      WIRE("w1", "0 0", "9 0") U("s1", "PAS", "U1", "9 0")}, {NULL, NULL}, NULL,
     false},
    /* The net moves as a whole, and a power symbol gets another reference. */
    {"the net moves", "label_dangling", AT("l1", "", 40, 40),
     {LABEL("l1", "LX", "40 40") LABEL("l2", "LX", "2 0") WIRE("w1", "0 0", "9 0")
          U("s1", "PAS", "U1", "0 0"),
      LABEL("l1", "LX", "40 40") LABEL("l2", "LX", "2 7") WIRE("w1", "0 7", "9 7")
          U("s1", "PAS", "U8", "0 7")}, {NULL, NULL}, NULL, true},
    {"another net changes", "label_dangling", AT("l1", "", 40, 40),
     {LABEL("l1", "LX", "40 40"), LABEL("l1", "LX", "40 40")
          WIRE("w1", "0 0", "9 0")}, {NULL, NULL}, NULL, true},
    /* A file before KiCad 10 has "~" for the name of a pin without a name. */
    {"an upgrade", "pin_not_connected", AT("", "Symbol U1 Pin 1 [~, Input]", 0, 0),
     {U("s1", "OLD", "U1", "0 0"), U("s1", "NEW", "U1", "0 0")}, {NULL, NULL},
     NULL, true},
    /* Text variables */
    {"a label with a variable", "label_dangling", AT("l1", "", 0, 0),
     {LABEL("l1", "LX", "0 0"),
      LABEL("l1", "LX", "0 0") LABEL("l2", "${RAIL}", "5 0")}, {NULL, NULL},
     "text variable", false},
    {"a label with an expression", "label_dangling", AT("l1", "", 0, 0),
     {LABEL("l1", "LX", "0 0") LABEL("l2", "@{1+1}", "5 0"),
      LABEL("l1", "LX", "0 0") LABEL("l2", "@{1+1}", "5 0")}, {NULL, NULL},
     "text variable", false},
    {"a label of another sheet", "label_dangling", AT("l1", "", 0, 0),
     {SHEET_FILE(LABEL("l1", "LX", "0 0")), SHEET_FILE(LABEL("l1", "LX", "0 0"))},
     {LABEL("l2", "${RAIL}", "5 0"), LABEL("l2", "${RAIL}", "9 0")}, NULL, true},
    {"a global label of another sheet", "label_dangling", AT("l1", "", 0, 0),
     {SHEET_FILE(LABEL("l1", "LX", "0 0")), SHEET_FILE(LABEL("l1", "LX", "0 0"))},
     {GLOBAL("l2", "${RAIL}", "5 0"), GLOBAL("l2", "${RAIL}", "9 0")},
     "text variable", false},
    {"a power symbol with a variable", "label_dangling", AT("l1", "", 0, 0),
     {LABEL("l1", "LX", "0 0") "(symbol (lib_id \"PW\") (at 5 5 0) (unit 1)"
          " (uuid \"s1\") (property \"Reference\" \"#PWR1\" (at 0 0 0))"
          " (property \"Value\" \"${RAIL}\" (at 0 0 0)))",
      LABEL("l1", "LX", "0 0")}, {NULL, NULL}, "text variable", false},
    /* A sheet file and its copy */
    {"equal UUIDs", "label_dangling", AT("l1", "", 0, 0),
     {LABEL("l1", "LX", "0 0"), LABEL("l1", "LX", "0 0")},
     {LABEL("l1", "LX", "0 0"), LABEL("l1", "LX", "0 0")}, "equal UUIDs", false},
    {"equal UUIDs, one object for each finding", "undefined_netclass",
     AT("l1", "", 0, 0), {LABEL("l1", "LX", "0 0"), LABEL("l1", "LX", "0 0")},
     {LABEL("l1", "LX", "0 0"), LABEL("l1", "LX", "0 0")}, "equal UUIDs", false},
    {"one object for each finding", "undefined_netclass", AT("l1", "", 0, 0),
     {LABEL("l1", "LX", "0 0"), LABEL("l1", "LX", "0 0") LABEL("l2", "LX", "5 0")},
     {NULL, NULL}, NULL, true},
    /* A rule that a later version of KiCad can have */
    {"an unknown rule", "a_new_rule", AT("l1", "", 0, 0),
     {LABEL("l1", "LX", "0 0"), LABEL("l1", "LX", "0 0") LABEL("l2", "LX", "5 0")},
     {NULL, NULL}, "each input", false},
    /* Rules that show only a part */
    {"a label with the text of a global one", "same_local_global_label",
     AT("l1", "", 0, 0),
     {GLOBAL("l1", "SIG", "0 0") LABEL("l2", "SIG", "5 0"),
      GLOBAL("l1", "SIG", "0 0") LABEL("l2", "SIG", "5 0")},
     {"", LABEL("l3", "SIG", "0 0")}, NULL, false},
    {"a missing unit", "missing_unit", AT("s1", "Symbol U1 [MANY]", 0, 0),
     {PLACED("s1", "1", "0 0") PLACED("s2", "2", "9 0"),
      PLACED("s1", "1", "0 0") LABEL("l1", "N", "0 0")}, {NULL, NULL}, NULL, false},
    {"the same units", "missing_unit", AT("s1", "Symbol U1 [MANY]", 0, 0),
     {PLACED("s1", "1", "0 0") PLACED("s2", "2", "9 0"),
      PLACED("s1", "1", "0 0") PLACED("s2", "2", "19 0") LABEL("l1", "N", "0 0")},
     {NULL, NULL}, NULL, true},
    {"the units of a part on another net", "different_unit_net",
     AT("", "Symbol U1 Pin 1 [N, Input, Line]", 0, 0),
     {PLACED("s1", "1", "0 0") PLACED("s2", "2", "9 0"),
      PLACED("s1", "1", "0 0") PLACED("s2", "2", "9 0") LABEL("l1", "N", "9 0")},
     {NULL, NULL}, NULL, false},
    {"another pin off the grid", "endpoint_off_grid",
     AT("", "Symbol U1 Pin 1 [N, Input, Line]", 2, 0),
     {"(symbol (lib_id \"FAR\") (at 2 0 0) (unit 1) (uuid \"s1\")"
          " (property \"Reference\" \"U1\" (at 0 0 0)))",
      "(symbol (lib_id \"FAR\") (at 2 0 90) (unit 1) (uuid \"s1\")"
          " (property \"Reference\" \"U1\" (at 0 0 0)))"}, {NULL, NULL}, NULL,
     false},
    /* KiCad does not examine a pin with the type for no connection. */
    {"another type of a pin off the grid", "endpoint_off_grid",
     AT("", "Symbol U1 Pin 1 [N, Input, Line]", 2, 0),
     {U("s1", "OPEN", "U1", "2 0"), U("s1", "ST", "U1", "2 0")}, {NULL, NULL},
     NULL, false},
    {"the other end off the grid", "endpoint_off_grid", AT("w1", "", 2, 0),
     {WIRE("w1", "2 0", "12.7 0"), WIRE("w1", "2 0", "12.8 0")}, {NULL, NULL},
     NULL, false},
    /* KiCad joins a bus with each name of its members on the sheet. */
    {"a member without an entry", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("A[0..3]", "A2", ""),
      MEMBER("A[0..3]", "A2", FAR_LABEL)}, {NULL, NULL}, NULL, false},
    {"a member of a bus that counts down", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("A[3..0]_N", "A2_N", ""),
      MEMBER("A[3..0]_N", "A2_N", FAR_LABEL)}, {NULL, NULL}, NULL, false},
    {"a name that is no member", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("A[0..3]", "A4", ""),
      MEMBER("A[0..3]", "A4", FAR_LABEL)}, {NULL, NULL}, NULL, true},
    {"a name without a range", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("A[3]", "A3", ""),
      MEMBER("A[3]", "A3", FAR_LABEL)}, {NULL, NULL}, NULL, true},
    {"a member of a group", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("U{DP DM}", "U.DM", ""),
      MEMBER("U{DP DM}", "U.DM", FAR_LABEL)}, {NULL, NULL}, NULL, false},
    {"a member of a group without a name", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("{DP DM}", "DP", ""),
      MEMBER("{DP DM}", "DP", FAR_LABEL)}, {NULL, NULL}, NULL, false},
    {"a member of a bus in a group", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("U{X D[0..1]}", "U.D1", ""),
      MEMBER("U{X D[0..1]}", "U.D1", FAR_LABEL)}, {NULL, NULL}, NULL, false},
    {"a name that is not in the group", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("U{DP DM}", "U.DX", ""),
      MEMBER("U{DP DM}", "U.DX", FAR_LABEL)}, {NULL, NULL}, NULL, true},
    {"a mark for the form of a text", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("~{RST}", "RST", ""),
      MEMBER("~{RST}", "RST", FAR_LABEL)}, {NULL, NULL}, NULL, true},
    /* A bus with members that this reader does not know has all names. */
    {"a bus with a mark", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("~{D[0..1]}", "Q", ""),
      MEMBER("~{D[0..1]}", "Q", FAR_LABEL)}, {NULL, NULL}, NULL, false},
    {"a group in a group", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("U{~{X} Y}", "Q", ""),
      MEMBER("U{~{X} Y}", "Q", FAR_LABEL)}, {NULL, NULL}, NULL, false},
    {"a range without an end", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("A[0..", "Q", ""),
      MEMBER("A[0..", "Q", FAR_LABEL)}, {NULL, NULL}, NULL, false},
    {"a range without a start", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("A[..1]", "Q", ""),
      MEMBER("A[..1]", "Q", FAR_LABEL)}, {NULL, NULL}, NULL, false},
    {"a range with a text", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("A[0x..1]", "Q", ""),
      MEMBER("A[0x..1]", "Q", FAR_LABEL)}, {NULL, NULL}, NULL, false},
    {"too many members", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("A[0..999999]", "Q", ""),
      MEMBER("A[0..999999]", "Q", FAR_LABEL)}, {NULL, NULL}, NULL, false},
    {"a member of a global bus", "label_dangling", AT("l1", "", 0, 0),
     {SHEET_FILE(GLOBAL("l1", "A2", "0 0")), SHEET_FILE(GLOBAL("l1", "A2", "0 0"))},
     {BUS("b1", "0 50", "9 50") GLOBAL("l5", "A[0..3]", "0 50"),
      BUS("b1", "0 50", "9 50") GLOBAL("l5", "A[0..3]", "0 50") FAR_LABEL},
     NULL, false},
    /* The aliases of a sheet have an effect on a bus only. */
    {"an alias in a sheet", "bus_to_net_conflict", AT("b1", "", 0, 0),
     {BUS("b1", "0 0", "9 0") "(bus_alias \"A\" (members \"B\"))",
      BUS("b1", "0 0", "9 0") "(bus_alias \"A\" (members \"C\"))"}, {NULL, NULL},
     "bus aliases", false},
    {"an alias in a group", "label_dangling", AT("l1", "", 0, 0),
     {MEMBER("U{USB}", "Q", "(bus_alias \"USB\" (members \"B\"))"),
      MEMBER("U{USB}", "Q", "(bus_alias \"USB\" (members \"Q\"))")},
     {NULL, NULL}, "bus aliases", false},
    {"an alias and a net without a bus", "label_dangling", AT("l1", "", 0, 0),
     {LABEL("l1", "LX", "0 0") "(bus_alias \"A\" (members \"B\"))",
      LABEL("l1", "LX", "0 0")}, {NULL, NULL}, NULL, true}
};

/* A coordinate of the start of a wire, from "X Y) (xy X Y". */
static int64_t map_start(const char *wire, size_t number)
{
    const char *at = number == 0U ? wire : strchr(wire, ' ');
    return at == NULL ? 0 : (int64_t)strtol(at, NULL, 10) * 1000000;
}

/* A label on the middle of a wire of each direction, with other wires around it.
 * The label must be in the state of the wire that it touches. */
static void test_lines(void)
{
    static const char *const wires[] = {"0 0) (xy 20 0", "10 -10) (xy 10 10",
        "0 -10) (xy 20 10", "20 -10) (xy 0 10", "20 0) (xy 0 0"};
    for (size_t i = 0U; i < sizeof wires / sizeof wires[0]; ++i) {
        for (size_t side = 0U; side < 2U; ++side) {
            const Report report = {"unconnected_wire_endpoint", "KiCad", "w1",
                                   "", 0, 0};
            const int put = snprintf(many, sizeof many,
                "(wire (pts (xy %s)) (uuid \"w1\"))"
                WIRE("w2", "0 1", "3 1") WIRE("w3", "1 -10", "1 -5")
                WIRE("w4", "-9 0", "-5 0") WIRE("w5", "12 0", "30 0")
                WIRE("w6", "-40 -40", "-30 -10") WIRE("w7", "10 20", "10 30")
                LABEL("l1", "A", "%s"), wires[i], side == 0U ? "10 0" : "11 4");
            check((bool)(put > 0), "lines", "text");
            const Use use = {"a", "/r", "", many};
            CpSnapshot *s = side == 0U ? &left : &right;
            add_sheets(s, &use, 1U);
            add_finding(s, "/r", &report);
            s->items[0].x = map_start(wires[i], 0U);
            s->items[0].y = map_start(wires[i], 1U);
            settle(s, &use, 1U);
            check((bool)!is_lost(s, 0U), "lines", wires[i]);
        }
        expect_classes(wires[i], 1U, 1U, 0U);
    }
}

static void run_state(CpSnapshot *s, const StateCase *c, size_t side)
{
    const Use uses[FILES] = {{"a", "/r", c->top[side], ""},
        {"b", "/r/s", c->child[side] == NULL ? "" : c->child[side], ""}};
    const size_t count = c->child[side] == NULL ? 1U : (size_t)FILES;
    Report report = c->item;
    report.rule = c->rule;
    report.text = "KiCad";
    add_sheets(s, uses, count);
    add_finding(s, "/r", &report);
    settle(s, uses, count);
}

static void test_states(void)
{
    for (size_t i = 0U; i < sizeof state_cases / sizeof state_cases[0]; ++i) {
        const StateCase *c = &state_cases[i];
        run_state(&left, c, 0U);
        run_state(&right, c, 1U);
        const char *text = cp_snap_text(&right, right.findings[0].text);
        const bool lost = (bool)(is_lost(&left, 0U) || is_lost(&right, 0U));
        check((bool)(lost == (c->word != NULL)), c->label, text);
        if (c->word != NULL && !is_lost(&right, 0U)) {
            text = cp_snap_text(&left, left.findings[0].text);
        }
        check((bool)(c->word == NULL || strstr(text, c->word) != NULL),
              c->label, text);
        cp_compare_reset(&result, CP_COMPARE_DESIGN);
        cp_compare_findings(&left, &right, &work, &result);
        const size_t count = c->same ? 0U : 1U;
        check((bool)(result.classes[CP_FINDING_NEW] == count
                     && result.classes[CP_FINDING_FIXED] == count), c->label,
              "new and fixed");
        /* The same files are the same finding, if the net is sure. */
        run_state(&right, c, 0U);
        expect_classes(c->label, is_lost(&left, 0U) ? 1U : 0U,
                       is_lost(&left, 0U) ? 1U : 0U, 0U);
    }
    run_case(&left, &rule_cases[7], 0U, false);
    left.findings[0].state = 0U;
    run_case(&right, &rule_cases[7], 0U, false);
    expect_classes("an earlier expectation", 1U, 1U, 0U);
}

/* Another file gives the known UUIDs: the source of an upgrade, or the project of
 * the person for a preview. KiCad can name a new object of the net or an old one,
 * and the other sheet has an object at the same place. */
static void test_new_ids(void)
{
    static const char old_file[] = "(kicad_sch (version 20260306) "
        WIRE("w1", "0 0", "9 0") ")";
    static const Report names[] = {{"wire_dangling", "KiCad", "w1", "", 0, 0},
                                   {"wire_dangling", "KiCad", "w2", "", 0, 0}};
    const Use uses[FILES] = {{"a", "/r", SHEET_FILE(LABEL("l1", "X", "0 0")), ""},
        {"b", "/r/s", WIRE("w1", "0 0", "9 0") WIRE("w2", "0 0", "0 9"), ""}};
    check((bool)(cp_marks_read(&marks, old_file, sizeof old_file - 1U)
                 == CP_KLIB_OK), "new UUIDs", "marks");
    known_ids = &marks;
    add_sheets(&left, uses, (size_t)FILES);
    add_finding(&left, "/r", &names[0]);
    settle(&left, uses, (size_t)FILES);
    add_sheets(&right, uses, (size_t)FILES);
    add_finding(&right, "/r", &names[1]);
    settle(&right, uses, (size_t)FILES);
    known_ids = NULL;
    check((bool)(!is_lost(&left, 0U)
                 && cp_text_is(cp_snap_text(&left, left.findings[0].state),
                               cp_snap_text(&right, right.findings[0].state))),
          "new UUIDs", "another object of the net");
}

/* The largest number of findings, each with the longest list. */
static void test_item_limit(void)
{
    enum { NETS = CP_SNAP_MAX_FINDINGS / 8, EACH = 8 };
    const Use use = {"a", "/r", "", many};
    size_t used = 0U;
    add_sheets(&left, &use, 1U);
    for (size_t i = 0U; i < (size_t)(NETS * (EACH + 1)); ++i) {
        const size_t net = i / (size_t)(EACH + 1);
        const size_t own = i % (size_t)(EACH + 1);
        char id[32];
        const int put = snprintf(&many[used], sizeof many - used,
            LABEL("l%05zu", "L%zu", "%zu %zu"), net, own, net, i);
        used += put > 0 && (size_t)put < sizeof many - used ? (size_t)put : 0U;
        (void)snprintf(id, sizeof id, "l%05zu", i);
        const Report report = {"label_dangling", "KiCad", id, "", (int)own,
                               (int)net};
        if (own < (size_t)EACH) {
            add_finding(&left, "/r", &report);
        }
    }
    check((bool)(left.finding_count == (size_t)CP_SNAP_MAX_FINDINGS), "limit",
          "findings");
    settle(&left, &use, 1U);
    check((bool)(left.finding_count == (size_t)NETS
                 && left.item_count == (size_t)(NETS * (EACH + 1))), "limit",
          "one finding for each net");
}

/* Nets that cannot be followed */

static void expect_lost(const char *label, const Use *uses, size_t count,
                        const Report *report)
{
    CpSnapshot *const sides[] = {&left, &right};
    for (size_t i = 0U; i < 2U; ++i) {
        add_sheets(sides[i], uses, count);
        add_finding(sides[i], "/r", report);
        settle(sides[i], uses, count);
        check((bool)(is_lost(sides[i], 0U) && sides[i]->item_count == 1U
                     && strstr(cp_snap_text(sides[i],
                                            sides[i]->findings[0].text),
                               report->text) != NULL), label, "lost");
    }
    expect_classes(label, 1U, 1U, 0U);
}

static void test_lost(void)
{
    static const Report label = {"label_dangling", "KiCad", "l1", "", 0, 0};
    static const Report far = {"label_dangling", "KiCad", "l1", "", 3, 3};
    static const Report pin = {"pin_not_driven", "KiCad", "",
                               "Symbol U1 Pin 1 [N]", 0, 0};
    static const Report mark = {"no_connect_dangling", "KiCad", "", "", 0, 0};
    static const char named[] = LABEL("l1", "LX", "0 0");
    static const char plain[] = "(label \"LX\" (at 0 0 0))";
    const Use damaged = {"a", "/r", "(label \"LX\"", named};
    const Use good = {"a", "/r", named, ""};
    const Use pins = {"a", "/r", U("s1", "IN", "U1", "0 0"), ""};
    const Use uses[FILES] = {{"a", "/r", "", ""}, {"b", "/r/s", plain, ""}};
    const Use half[FILES] = {pins, damaged};
    expect_lost("damaged sheet", &damaged, 1U, &label);
    expect_lost("damaged sheet, pin", &damaged, 1U, &pin);
    expect_lost("another place", &good, 1U, &far);
    expect_lost("no mark", &pins, 1U, &mark);
    /* The label has no UUID, and the report has another sheet. */
    expect_lost("child without a UUID", uses, (size_t)FILES, &label);
    /* A damaged sheet can be a part of each net. */
    const Use split[FILES] = {half[0], {"b", "/r/s", "(label \"LX\"", named}};
    expect_lost("damaged child", split, (size_t)FILES, &pin);
}

/* Findings that keep the items of KiCad: another rule, and the second name of a net,
 * which has a reader of its own. A rule of a net must have an item. */
static void test_kept(void)
{
    static const Report rows[] = {
        {"endpoint_off_grid", "KiCad", "l1", "grid", 0, 0},
        {"multiple_net_names", "KiCad", "l1", "names", 0, 0}};
    const Use use = {"a", "/r", LABEL("l1", "LX", "0 0"), ""};
    for (size_t i = 0U; i < 2U; ++i) {
        add_sheets(&left, &use, 1U);
        add_finding(&left, "/r", &rows[i]);
        settle(&left, &use, 1U);
        expect_items(&left, "kept", rows[i].item);
        check((bool)!is_lost(&left, 0U), "kept", rows[i].rule);
    }
    /* A second name at an unknown place gives a review too. */
    add_sheets(&left, &use, 1U);
    add_finding(&left, "/r", &rows[1]);
    add_item(&left, &(Report){"", "", "l9", "", 40, 40});
    settle(&left, &use, 1U);
    check(is_lost(&left, 0U), "names", "lost");
    add_sheets(&left, &use, 1U);
    CpSnapFinding *finding = cp_snap_add_finding(&left);
    finding->rule = cp_snap_store(&left, "label_dangling");
    settle(&left, &use, 1U);
    check((bool)(left.finding_count == 1U && left.item_count == 0U
                 && is_lost(&left, 0U)), "kept", "no item");
    cp_members_start(NULL, &left);
    cp_members_start(&members, NULL);
}

int main(void)
{
    test_rules();
    test_sentence();
    test_many_members();
    test_many_findings();
    test_long_name();
    test_moved();
    test_pins();
    test_definitions();
    test_functions();
    test_far_wire();
    test_power_symbol();
    test_sheets();
    test_two_uses();
    test_states();
    test_lines();
    test_new_ids();
    test_item_limit();
    test_lost();
    test_kept();
    if (failures != 0) {
        return 1;
    }
    return puts("PASS net members") < 0 ? 1 : 0;
}
