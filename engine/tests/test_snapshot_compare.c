#include <stdio.h>
#include "../src/snapshot_compare.h"
#include "../src/status.h"
#include "../src/text.h"

/* A small design with a two-unit part, a sheet used two times and a stacked
 * pin. Each test changes one side only. */
static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot left; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot right; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCompareWork work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpComparison result; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

static void set(CpSnapshot *s, CpSnapText *target, const char *text)
{
    *target = cp_snap_store(s, text);
}

static void add_sheet(CpSnapshot *s, const char *path, const char *name)
{
    CpSnapSheet *sheet = cp_snap_add_sheet(s);
    if (sheet != NULL) {
        set(s, &sheet->path, path);
        set(s, &sheet->name, name);
        set(s, &sheet->file, "a.kicad_sch");
    }
}

static void add_component(CpSnapshot *s, const char *reference, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *path)
{
    CpSnapComponent *item = cp_snap_add_component(s);
    CpSnapUnit *unit = cp_snap_add_unit(s);
    CpSnapField *field = cp_snap_add_field(s);
    if (item == NULL || unit == NULL || field == NULL) {
        check(false, "fixture", reference);
        return;
    }
    set(s, &item->reference, reference);
    set(s, &item->value, "1k");
    set(s, &item->footprint, "F:1");
    set(s, &item->library, "L:R");
    set(s, &unit->path, path);
    unit->number = 1U;
    set(s, &field->name, "MPN");
    set(s, &field->value, "X1");
}

static void add_pin(CpSnapshot *s, size_t component, size_t net, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *number)
{
    CpSnapPin *pin = cp_snap_add_pin(s);
    if (pin != NULL && net < s->net_count) {
        pin->component = component;
        pin->net = net;
        set(s, &pin->number, number);
        set(s, &pin->type, "passive");
        s->nets[net].pins++;
    }
}

static void add_net(CpSnapshot *s, const char *name)
{
    CpSnapNet *net = cp_snap_add_net(s);
    if (net != NULL) {
        set(s, &net->name, name);
        set(s, &net->net_class, "Default");
    }
}

/* Net 0 has R1.1, R2.1, R3.1. Net 1 has R1.2, R2.2. Net 2 has U1.A1 and R3.2.
 * Net 3 has U1.9 alone. */
static void build(CpSnapshot *s)
{
    cp_snap_reset(s);
    s->all_fields = true;
    s->has_findings = true;
    add_sheet(s, "/r", "");
    add_sheet(s, "/r/a", "A");
    add_sheet(s, "/r/b", "B");
    add_component(s, "R1", "/r/1");
    add_component(s, "R2", "/r/a/2");
    add_component(s, "R3", "/r/b/2");
    add_component(s, "U1", "/r/u1");
    CpSnapUnit *unit = cp_snap_add_unit(s);
    if (unit != NULL) {
        set(s, &unit->path, "/r/a/u2");
        unit->number = 2U;
    }
    add_net(s, "VCC");
    add_net(s, "OUT \xc3\xa9");
    add_net(s, "Net-(U1-A1)");
    add_net(s, "unconnected-(U1-Pad9)");
    add_pin(s, 0U, 0U, "1");
    add_pin(s, 1U, 0U, "1");
    add_pin(s, 2U, 0U, "1");
    add_pin(s, 0U, 1U, "2");
    add_pin(s, 1U, 1U, "2");
    add_pin(s, 3U, 2U, "A1");
    add_pin(s, 2U, 2U, "2");
    add_pin(s, 3U, 3U, "9");
    check(!s->overflow, "fixture", "size");
}

static void reset(void)
{
    build(&left);
    build(&right);
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
}

static void compare(void)
{
    cp_compare_design(&left, &right, &work, &result);
}

static size_t count(CpDiffKind kind)
{
    size_t found = 0U;
    for (size_t i = 0U; i < result.stored; ++i) {
        found += result.items[i].kind == kind ? 1U : 0U;
    }
    return found;
}

/* Exactly these differences, and nothing else. */
static void expect(CpDiffKind kind, size_t number, const char *label)
{
    check((bool)(count(kind) == number && result.count == number), label,
          cp_diff_name(result.count > 0U ? result.items[0].kind : kind));
}

static const CpDifference *first(void)
{
    return &result.items[0];
}

static void test_equal(void)
{
    reset();
    compare();
    check((bool)(result.count == 0U
                 && result.compared[CP_PART_COMPONENTS] == 4U
                 && result.compared[CP_PART_CONNECTIVITY] == 8U
                 && result.compared[CP_PART_HIERARCHY] == 3U
                 && result.compared[CP_PART_FIELDS] == 4U), "equal", "counts");
    /* The order of the lists has no meaning. */
    const CpSnapPin pin = right.pins[0];
    right.pins[0] = right.pins[6];
    right.pins[6] = pin;
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
    compare();
    check(result.count == 0U, "equal", "another order");
}

/* R1 and R2 change their names. All connections stay. */
static void test_annotation(void)
{
    reset();
    set(&right, &right.components[0].reference, "R2");
    set(&right, &right.components[1].reference, "R1");
    set(&right, &right.nets[2].name, "Net-(R3-Pad2)");
    compare();
    expect(CP_DIFF_REFERENCE, 2U, "annotation is not rewiring");
    check(result.blocking == 0U, "annotation", "it is a note in a check");
    cp_compare_reset(&result, CP_COMPARE_UPGRADE);
    compare();
    check(result.blocking == 2U, "annotation", "an upgrade must not do it");
}

static void test_moved_pin(void)
{
    reset();
    right.pins[1].net = 1U;
    compare();
    expect(CP_DIFF_PIN_MOVED, 1U, "moved pin");
    check((bool)(cp_text_is(first()->pins, "R2 1")
                 && cp_text_is(first()->expected, "VCC")
                 && cp_text_is(first()->actual, "OUT \xc3\xa9")
                 && result.blocking == 1U), "moved pin", first()->pins);
}

/* A label on the wrong net: pins change places and no net is open, so the
 * electrical rules check has nothing to report. */
static void test_swapped_nets(void)
{
    reset();
    right.pins[5].net = 1U;
    right.pins[4].net = 2U;
    compare();
    expect(CP_DIFF_PIN_MOVED, 2U, "swapped nets");
}

static void test_split_and_join(void)
{
    reset();
    add_net(&right, "VCC_2");
    right.pins[2].net = 4U;
    compare();
    expect(CP_DIFF_NET_SPLIT, 1U, "split");
    check(cp_text_is(first()->pins, "R3 1"), "split", first()->pins);
    reset();
    right.pins[3].net = 0U;
    right.pins[4].net = 0U;
    compare();
    expect(CP_DIFF_NET_JOINED, 1U, "joined");
    check((bool)(first()->pin_count == 2U
                 && cp_text_is(first()->pins, "R1 2\nR2 2")), "joined",
          first()->pins);
}

static void test_pins(void)
{
    reset();
    right.pin_count--;
    compare();
    expect(CP_DIFF_PIN_MISSING, 1U, "missing pin");
    check(cp_text_is(first()->subject, "U1 9"), "missing pin",
          first()->subject);
    reset();
    left.pin_count--;
    compare();
    expect(CP_DIFF_PIN_EXTRA, 1U, "extra pin");
    reset();
    right.pins[7].no_connect = true;
    compare();
    expect(CP_DIFF_NO_CONNECT, 1U, "no-connect");
    reset();
    set(&right, &right.pins[5].type, "input");
    compare();
    expect(CP_DIFF_PIN_DEFINITION, 1U, "pin type");
    reset();
    set(&right, &right.pins[5].function, "IN");
    compare();
    check(result.count == 0U, "pin function", "one side does not state it");
    /* "1" and "01" are two pins. */
    reset();
    set(&right, &right.pins[0].number, "01");
    compare();
    check((bool)(count(CP_DIFF_PIN_MISSING) == 1U
                 && count(CP_DIFF_PIN_EXTRA) == 1U && result.count == 2U),
          "pin number", "it is text");
}

static void test_names(void)
{
    reset();
    set(&right, &right.nets[0].name, "+5V");
    compare();
    expect(CP_DIFF_NET_NAME, 1U, "renamed net");
    check(result.blocking == 0U, "renamed net", "level");
    /* Two labels changed places. No pin lost its connection. */
    reset();
    set(&right, &right.nets[0].name, "OUT \xc3\xa9");
    set(&right, &right.nets[1].name, "VCC");
    compare();
    expect(CP_DIFF_NET_NAME_MOVED, 2U, "two labels changed places");
    check(result.blocking == 2U, "moved name", "level");
    reset();
    set(&right, &right.nets[0].name, "Net-(R1-Pad1)");
    set(&right, &right.nets[2].name, "VCC");
    compare();
    expect(CP_DIFF_NET_NAME_MOVED, 2U, "a label moved to an unnamed net");
    /* A label can have the form of a name from KiCad. U7 has no pin here. */
    static const char *const labels[] = {"Net-(U7-A1)", "Net-(R)", "Net-(U10-A1)",
                                         "unconnected-(U7-Pad1)"};
    for (size_t i = 0U; i < sizeof labels / sizeof labels[0]; ++i) {
        reset();
        set(&right, &right.nets[2].name, labels[i]);
        compare();
        expect(CP_DIFF_NET_NAME, 1U, labels[i]);
    }
    reset();
    set(&right, &right.nets[2].name, "SENSE");
    compare();
    expect(CP_DIFF_NET_NAME, 1U, "an automatic name became a real one");
    reset();
    set(&right, &right.nets[0].net_class, "Power");
    compare();
    expect(CP_DIFF_NET_CLASS, 1U, "net class");
    reset();
    set(&right, &right.sheets[1].name, "Other");
    set(&right, &right.sheets[2].file, "b.kicad_sch");
    compare();
    check((bool)(count(CP_DIFF_SHEET_NAME) == 1U
                 && count(CP_DIFF_SHEET_FILE) == 1U && result.count == 2U),
          "sheet", "name and file");
}

static void test_components(void)
{
    reset();
    set(&right, &right.components[0].value, "10k");
    set(&right, &right.components[1].footprint, "F:2");
    set(&right, &right.components[2].library, "Other:R");
    right.components[3].fitted = false;
    right.components[0].in_bom = false;
    right.components[1].on_board = false;
    set(&right, &right.fields[2].value, "X2");
    compare();
    check((bool)(count(CP_DIFF_VALUE) == 1U && count(CP_DIFF_FOOTPRINT) == 1U
                 && count(CP_DIFF_LIBRARY) == 1U
                 && count(CP_DIFF_FITTED) == 1U && count(CP_DIFF_BOM) == 1U
                 && count(CP_DIFF_BOARD_USE) == 1U
                 && count(CP_DIFF_FIELD_VALUE) == 1U && result.count == 7U
                 && result.blocking == 7U), "component", "values");
    reset();
    set(&right, &right.fields[2].name, "Part");
    compare();
    check((bool)(count(CP_DIFF_FIELD_MISSING) == 1U
                 && count(CP_DIFF_FIELD_EXTRA) == 1U && result.count == 2U),
          "component", "field name");
    left.all_fields = false;
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
    compare();
    expect(CP_DIFF_FIELD_MISSING, 1U, "an expectation of some fields");
    reset();
    set(&right, &right.units[4].path, "/r/a/u3");
    compare();
    expect(CP_DIFF_UNITS, 1U, "unit identity");
    reset();
    right.units[4].number = 3U;
    compare();
    expect(CP_DIFF_UNITS, 1U, "unit number");
}

/* A replaced part has a new UUID, also with the same reference. */
static void test_replaced(void)
{
    reset();
    set(&right, &right.units[0].path, "/r/new");
    compare();
    check((bool)(count(CP_DIFF_COMPONENT_MISSING) == 1U
                 && count(CP_DIFF_COMPONENT_EXTRA) == 1U
                 && result.count == 2U && result.blocking == 2U), "replaced",
          "component");
    reset();
    set(&right, &right.sheets[2].path, "/r/c");
    compare();
    check((bool)(count(CP_DIFF_SHEET_MISSING) == 1U
                 && count(CP_DIFF_SHEET_EXTRA) == 1U), "replaced", "sheet");
}

static void test_nothing(void)
{
    cp_snap_reset(&left);
    cp_snap_reset(&right);
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
    compare();
    check((bool)(result.count == 0U && result.compared[CP_PART_COMPONENTS] == 0U
                 && result.compared[CP_PART_CONNECTIVITY] == 0U), "nothing",
          "an empty comparison counts nothing");
    cp_compare_design(NULL, &right, &work, &result);
    cp_compare_findings(NULL, &right, &work, &result);
    cp_compare_drawings(NULL, &right, &work, &result);
    check(result.count == 0U, "nothing", "a missing side");
}

/* Findings */

static void add_finding(CpSnapshot *s, const char *rule, const char *first_id, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *second_id, int64_t x)
{
    CpSnapFinding *finding = cp_snap_add_finding(s);
    if (finding == NULL) {
        check(false, "fixture", rule);
        return;
    }
    set(s, &finding->rule, rule);
    set(s, &finding->severity, "error");
    set(s, &finding->sheet, "/r");
    set(s, &finding->text, "Text");
    const char *const ids[2] = {first_id, second_id};
    for (size_t i = 0U; i < 2U; ++i) {
        CpSnapItem *item = ids[i] == NULL ? NULL : cp_snap_add_item(s);
        if (item != NULL) {
            set(s, &item->uuid, ids[i]);
            item->x = x;
        }
    }
}

static void findings_reset(void)
{
    cp_snap_reset(&left);
    cp_snap_reset(&right);
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
}

static void compare_findings(void)
{
    cp_compare_findings(&left, &right, &work, &result);
}

/* The number stays 2, but one finding is new and one is fixed. */
static void test_finding_identity(void)
{
    findings_reset();
    add_finding(&left, "pin", "a", "b", 1);
    add_finding(&left, "pin", "c", NULL, 1);
    add_finding(&right, "pin", "d", NULL, 1);
    add_finding(&right, "pin", "b", "a", 1);
    compare_findings();
    check((bool)(result.classes[CP_FINDING_NEW] == 1U
                 && result.classes[CP_FINDING_FIXED] == 1U
                 && result.classes[CP_FINDING_UNCHANGED] == 1U
                 && count(CP_DIFF_FINDING_NEW) == 1U
                 && count(CP_DIFF_FINDING_FIXED) == 1U
                 && result.blocking == 1U), "finding", "identity, not number");
}

/* One symbol that is off the grid, at the pin that KiCad names in this run. */
static void add_off_grid(CpSnapshot *s, const char *rule, const char *id, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *text, int64_t x)
{
    add_finding(s, rule, id, NULL, x);
    set(s, &s->items[s->item_count - 1U].text, text);
}

static void expect_findings(size_t same, size_t other, const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    compare_findings();
    check((bool)(result.classes[CP_FINDING_UNCHANGED] == same
                 && result.classes[CP_FINDING_NEW] == other
                 && result.classes[CP_FINDING_FIXED] == other), "off grid",
          name);
}

/* Without a UUID in the file, KiCad names a random pin of the symbol. */
static void test_off_grid(void)
{
    static const char rule[] = "endpoint_off_grid";
    static const char *const pins[] = {"Symbol TP1 Pin 1 [~, Passive, Line]",
        "Symbol TP1 Pin 2 [~, Passive, Line]", "Symbol TP1 Pin 10 [A, Input, Line]",
        "Symbol TP1"};
    for (size_t i = 0U; i < 4U; ++i) {
        for (size_t k = 0U; k < 4U; ++k) {
            findings_reset();
            add_off_grid(&left, rule, "", pins[i], (int64_t)i);
            add_off_grid(&right, rule, "", pins[k], (int64_t)k);
            expect_findings(1U, 0U, "another pin of the symbol");
        }
    }
    findings_reset();
    add_off_grid(&left, rule, "", pins[0], 1);
    add_off_grid(&right, rule, "", "Symbol TP2 Pin 1 [~, Passive, Line]", 1);
    expect_findings(0U, 1U, "another symbol at the same place");
    findings_reset();
    add_off_grid(&left, rule, "", pins[0], 1);
    add_off_grid(&right, rule, "", "Symbol TP10 Pin 1 [~, Passive, Line]", 1);
    expect_findings(0U, 1U, "a longer name");
    findings_reset();
    add_off_grid(&left, rule, "a", pins[0], 1);
    add_off_grid(&right, rule, "b", pins[1], 2);
    expect_findings(0U, 1U, "pins with a UUID");
    findings_reset();
    add_off_grid(&left, rule, "", "Horizontal Wire, length 5 mm", 1);
    add_off_grid(&right, rule, "", "Horizontal Wire, length 5 mm", 2);
    expect_findings(0U, 1U, "a wire at another place");
    findings_reset();
    add_off_grid(&left, "pin_not_connected", "", pins[0], 1);
    add_off_grid(&right, "pin_not_connected", "", pins[1], 2);
    expect_findings(0U, 1U, "another rule");
}

/* A second symbol off the grid is new, in each order of the findings. */
static void test_off_grid_order(void)
{
    static const char rule[] = "endpoint_off_grid";
    findings_reset();
    add_off_grid(&left, rule, "", "Symbol U1 Pin 3 [~, Input, Line]", 9);
    add_off_grid(&left, rule, "", "Symbol R1 Pin 1 [~, Passive, Line]", 5);
    add_off_grid(&left, rule, "", "Horizontal Wire", 7);
    add_off_grid(&right, rule, "", "Horizontal Wire", 7);
    add_off_grid(&right, rule, "", "Symbol R1 Pin 2 [~, Passive, Line]", 1);
    add_off_grid(&right, rule, "", "Symbol U1 Pin 1 [~, Input, Line]", 2);
    add_off_grid(&right, rule, "", "Symbol U1 Pin 5 [~, Input, Line]", 3);
    compare_findings();
    check((bool)(result.classes[CP_FINDING_UNCHANGED] == 3U
                 && result.classes[CP_FINDING_NEW] == 1U
                 && result.classes[CP_FINDING_FIXED] == 0U), "off grid",
          "one more symbol");
}

/* The report and the digest of a preview have the text and the position. */
static void test_off_grid_text(void)
{
    findings_reset();
    add_off_grid(&left, "endpoint_off_grid", "",
                 "Symbol TP1 Pin 2 [~, Passive, Line]", 4);
    add_off_grid(&left, "endpoint_off_grid", "a",
                 "Symbol TP1 Pin 2 [~, Passive, Line]", 4);
    add_off_grid(&left, "endpoint_off_grid", "", "Horizontal Wire", 4);
    add_off_grid(&left, "pin_not_connected", "",
                 "Symbol TP1 Pin 2 [~, Passive, Line]", 4);
    cp_findings_settle(&left);
    cp_findings_settle(NULL);
    check((bool)(cp_text_is(cp_snap_text(&left, left.items[0].text),
                            "Symbol TP1") && left.items[0].x == 0),
          "off grid", "only the symbol is named");
    for (size_t i = 1U; i < 4U; ++i) {
        check((bool)(!cp_text_is(cp_snap_text(&left, left.items[i].text),
                                 "Symbol TP1") && left.items[i].x == 4),
              "off grid", "another item stays");
    }
}

static void test_finding_repeated(void)
{
    findings_reset();
    add_finding(&left, "pin", "a", NULL, 1);
    add_finding(&right, "pin", "a", NULL, 1);
    add_finding(&right, "pin", "a", NULL, 1);
    compare_findings();
    check((bool)(result.classes[CP_FINDING_NEW] == 1U
                 && result.classes[CP_FINDING_UNCHANGED] == 1U), "finding",
          "a second equal finding is new");
}

static void test_finding_moved(void)
{
    findings_reset();
    add_finding(&left, "pin", "a", NULL, 1);
    add_finding(&right, "pin", "a", NULL, 2);
    add_finding(&left, "pin", "", NULL, 1);
    add_finding(&right, "pin", "", NULL, 2);
    compare_findings();
    check((bool)(result.classes[CP_FINDING_MOVED] == 1U
                 && result.classes[CP_FINDING_NEW] == 1U
                 && result.classes[CP_FINDING_FIXED] == 1U), "finding",
          "a moved item needs a UUID");
    findings_reset();
    add_finding(&left, "pin", "a", NULL, 1);
    add_finding(&right, "pin", "a", NULL, 1);
    set(&right, &right.findings[0].severity, "warning");
    compare_findings();
    check(result.classes[CP_FINDING_NEW] == 1U, "finding", "severity");
    findings_reset();
    add_finding(&left, "pin", "a", NULL, 1);
    add_finding(&right, "pin", "a", NULL, 1);
    set(&right, &right.findings[0].sheet, "/r/a");
    compare_findings();
    check(result.classes[CP_FINDING_NEW] == 1U, "finding", "sheet instance");
    findings_reset();
    add_finding(&left, "pin", "a", NULL, 1);
    add_finding(&right, "pin", "a", NULL, 1);
    set(&right, &right.findings[0].text, "Anderer Text");
    compare_findings();
    check((bool)(result.count == 0U
                 && result.classes[CP_FINDING_UNCHANGED] == 1U), "finding",
          "a translated text");
}

static void test_settings(void)
{
    findings_reset();
    check((bool)(cp_snap_add_setting(&left, "a", "1")
                 && cp_snap_add_setting(&left, "b", "1")
                 && cp_snap_add_setting(&left, "c", "1")
                 && cp_snap_add_setting(&right, "d", "1")
                 && cp_snap_add_setting(&right, "c", "2")
                 && cp_snap_add_setting(&right, "a", "1")), "fixture",
          "setting");
    compare_findings();
    expect(CP_DIFF_RULE_SETTING, 3U, "settings of the rules check");
    check(result.blocking == 3U, "settings", "level");
    /* The report already has a rule that is ignored. */
    findings_reset();
    check((bool)(cp_snap_add_ignored(&right, "pin")
                 && cp_snap_add_setting(&right, "rule_severities.pin",
                                        "ignore")), "fixture", "ignored");
    compare_findings();
    expect(CP_DIFF_RULE_IGNORED, 1U, "one difference for an ignored rule");
}

static void test_exclusions(void)
{
    findings_reset();
    add_finding(&left, "pin", "a", NULL, 1);
    add_finding(&right, "pin", "a", NULL, 1);
    right.findings[0].excluded = true;
    compare_findings();
    expect(CP_DIFF_EXCLUSION_ADDED, 1U, "a new exclusion hides a finding");
    check((bool)(result.blocking == 1U
                 && result.classes[CP_FINDING_EXCLUDED] == 1U), "exclusion",
          "level");
    left.findings[0].excluded = true;
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
    compare_findings();
    check((bool)(result.count == 0U
                 && result.classes[CP_FINDING_EXCLUDED] == 1U), "exclusion",
          "a known exclusion");
    right.findings[0].excluded = false;
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
    compare_findings();
    expect(CP_DIFF_EXCLUSION_REMOVED, 1U, "an exclusion that ended");
    findings_reset();
    check((bool)(cp_snap_add_ignored(&right, "pin")
                 && cp_snap_add_ignored(&left, "wire")), "fixture", "rule");
    compare_findings();
    check((bool)(count(CP_DIFF_RULE_IGNORED) == 1U
                 && count(CP_DIFF_RULE_ACTIVE) == 1U
                 && result.blocking == 1U), "ignored rule", "level");
}

static void test_drawings(void)
{
    findings_reset();
    check((bool)(cp_snap_add_drawing(&left, "a.svg", "1")
                 && cp_snap_add_drawing(&left, "b.svg", "1")
                 && cp_snap_add_drawing(&left, "c.svg", "1")
                 && cp_snap_add_drawing(&right, "d.svg", "1")
                 && cp_snap_add_drawing(&right, "c.svg", "2")
                 && cp_snap_add_drawing(&right, "a.svg", "1")), "fixture",
          "drawings");
    cp_compare_drawings(&left, &right, &work, &result);
    check((bool)(count(CP_DIFF_DRAWING_MISSING) == 1U
                 && count(CP_DIFF_DRAWING_EXTRA) == 1U
                 && count(CP_DIFF_DRAWING_CHANGED) == 1U && result.count == 3U
                 && result.compared[CP_PART_DRAWINGS] == 2U), "drawings",
          "each kind");
}

static void test_bounds(void)
{
    static char text[CP_COMPARE_TEXT_CAP + 64]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    for (size_t i = 0U; i + 2U < sizeof text; i += 2U) {
        text[i] = (char)-61;
        text[i + 1U] = (char)-87;
    }
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
    for (size_t i = 0U; i < (size_t)CP_COMPARE_STORED + 5U; ++i) {
        (void)cp_compare_add(&result, CP_DIFF_VALUE, text, NULL, NULL);
    }
    check((bool)(result.count == (size_t)CP_COMPARE_STORED + 5U
                 && result.blocking == result.count
                 && result.stored == (size_t)CP_COMPARE_STORED - 1U), "bounds",
          "the counts are complete");
    size_t length = 0U;
    while (first()->subject[length] != '\0') {
        length++;
    }
    check((bool)(cp_utf8_valid(first()->subject, length)
                 && first()->subject[length - 1U] == '.'), "bounds",
          "a long text ends at a character");
}

/* A long list, where each second part has a pin on the next net. */
static void test_large(void)
{
    cp_snap_reset(&left);
    cp_snap_reset(&right);
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
    CpSnapshot *const sides[2] = {&left, &right};
    for (size_t i = 0U; i < 1000U; ++i) {
        char name[32];
        CpText out;
        cp_text_init(&out, name, sizeof name);
        cp_text_add(&out, "/r/");
        cp_text_uint(&out, i);
        for (size_t side = 0U; side < 2U; ++side) {
            add_component(sides[side], name, name);
            add_net(sides[side], name);
            add_pin(sides[side], i, i, "1");
            add_pin(sides[side], i, i, "2");
            add_pin(sides[side], i,
                    side == 1U && i % 2U == 1U ? i - 1U : i, "3");
        }
    }
    compare();
    check((bool)(result.count == 500U
                 && result.part_blocking[CP_PART_CONNECTIVITY] == 500U
                 && count(CP_DIFF_PIN_MOVED) == 500U), "large", "moves");
}

int main(void)
{
    test_equal();
    test_annotation();
    test_moved_pin();
    test_swapped_nets();
    test_split_and_join();
    test_pins();
    test_names();
    test_components();
    test_replaced();
    test_nothing();
    test_finding_identity();
    test_off_grid();
    test_off_grid_order();
    test_off_grid_text();
    test_finding_repeated();
    test_finding_moved();
    test_exclusions();
    test_settings();
    test_drawings();
    test_bounds();
    test_large();
    if (failures > 0) {
        return 1;
    }
    return puts("Snapshot comparison tests passed") < 0 ? 1 : 0;
}
