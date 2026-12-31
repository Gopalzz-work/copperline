#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/finding_state.h"
#include "../src/net_members.h"
#include "../src/project_files.h"
#include "../src/rule_inputs.h"
#include "../src/snapshot_compare.h"
#include "../src/text.h"

/* One project has a finding of each rule of KiCad. Each change of the project
 * changes some inputs, and exactly the findings of the rules that read them must
 * be new. The table of docs/schematic-check.md must have the same inputs. */
enum { TEXT_CAP = 65536, DOC_CAP = 262144, CELL_CAP = 512 };

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRvMap map; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpNetMembers members; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpNetPlaces places; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpFindingStates states; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot left; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot right; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCompareWork work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpComparison result; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpJsonPull pull; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char buffer[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char doc[DOC_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

/* The project */

#define PIN(type, name, number) "(pin " type " line (at 0 0 0) (length 0)" \
    " (name \"" name "\") (number \"" number "\"))"
#define FIELD(name, value) "(property \"" name "\" \"" value "\" (at 0 0 0))"
#define UNIT(id, unit, at, fields) "(symbol (lib_name \"AMP\") (lib_id \"X:AMP\")" \
    " (at " at " 0) (unit " unit ") (uuid \"" id "\")" \
    FIELD("Reference", "U1") fields " (instances (project \"p\" (path \"/r\"" \
    " (reference \"U1\") (unit " unit ")))))"
#define POWER(id, reference, value, at) "(symbol (lib_id \"PW\") (at " at " 0)" \
    " (unit 1) (uuid \"" id "\")" FIELD("Reference", reference) \
    FIELD("Value", value) ")"
#define WIRE(id, from, to) "(wire (pts (xy " from ") (xy " to ")) (uuid \"" id "\"))"
#define LABEL(kind, id, name, at) "(" kind " \"" name "\" (at " at " 0) (uuid \"" \
    id "\"))"
#define SHEET(id, name, at) "(sheet (at " at ") (size 9 9) (uuid \"" id "\")" \
    FIELD("Sheetname", name) FIELD("Sheetfile", "b") " (instances (project \"p\"" \
    " (path \"/r\" (page \"2\")))))"
#define HEAD "(kicad_sch (version 20260306) (title_block (title \"T\")) (lib_symbols "

static const char root[] = HEAD
    "(symbol \"AMP\" " FIELD("ki_fp_filters", "SO*")
    " (symbol \"AMP_0_1\" (text \"note\" (at 0 0 0))"
    " (polyline (pts (xy 0 0) (xy 1 2))))"
    " (symbol \"AMP_1_1\" " PIN("input", "N", "1") PIN("power_in", "GND", "2") ")"
    " (symbol \"AMP_2_1\" " PIN("input", "M", "3") ")"
    " (symbol \"AMP_3_1\" " PIN("input", "K", "4") "))"
    "(symbol \"PW\" (power global) (symbol \"PW_1_1\" " PIN("power_in", "V", "1")
    ")) (symbol \"R\" (symbol \"R_1_1\" " PIN("passive", "~", "1") ")))"
    UNIT("s1", "1", "0 0", FIELD("Value", "V") FIELD("Footprint", "L:SOIC")
        FIELD("Netclass", "Fast") FIELD(" Bad", "x") FIELD("Note", "${A} ${B}"))
    UNIT("s2", "2", "0 127", FIELD("Value", "V") FIELD("Footprint", "L:DIP"))
    WIRE("w1", "0 0", "12.7 0") LABEL("label", "l1", "SIG", "12.7 0")
    LABEL("global_label", "l2", "SIG", "25.4 0")
    "(no_connect (at 12.7 0) (uuid \"m1\"))"
    "(bus (pts (xy 0 50.8) (xy 12.7 50.8)) (uuid \"b1\"))"
    LABEL("label", "l3", "D[0..1]", "0 50.8")
    "(bus_entry (at 12.7 50.8) (size 2.54 2.54) (uuid \"e1\"))"
    LABEL("global_label", "l4", "Q1", "50.8 0") LABEL("label", "l5", "q1", "63.5 0")
    POWER("p1", "#PWR1", "VCC", "76.2 0") POWER("p2", "#PWR2", "vcc", "88.9 0")
    SHEET("h1", "One", "0 254") SHEET("h2", "one", "50.8 254")
    WIRE("w8", "0.5 101.6", "12.7 101.6")
    "(symbol (lib_id \"R\") (at 127 127 0) (unit 1) (uuid \"s9\")"
    FIELD("Reference", "R9") FIELD("Value", "10k") ")"
    "(text \"far\" (at 0 190 0) (uuid \"t9\")))";
static const char project[] = "{\"net_settings\":{\"classes\":[{\"name\":\"Default\"},"
    "{\"name\":\"Old\",\"clearance\":0.2}]},\"text_variables\":{\"B\":\"x\"},"
    "\"board\":{\"a\":[1]}}";
static const char table[] = "(sym_lib_table (version 7) (lib (name \"X\")"
    " (type \"KiCad\") (uri \"${KIPRJMOD}/x.kicad_sym\") (options \"\"))"
    " (lib (name \"Z\") (type \"KiCad\") (uri \"${KIPRJMOD}/z.kicad_sym\")))";
static const char footprints[] = "(fp_lib_table (version 7) (lib (name \"L\")"
    " (type \"KiCad\") (uri \"${KIPRJMOD}/lib/L.pretty\") (options \"\")))";

/* The files of the project. Only the tables say which one is a library. */
static const char *const names[] = {"a.kicad_sch", "x.kicad_sym", "z.kicad_sym",
    "lib/L.pretty/SOIC.kicad_mod", "p-backups/p-1.zip", "README.md",
    "copperline-schematic.json", "lib/L.pretty2/SOIC.kicad_mod"};
static CpCopyList files; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

typedef struct {
    const char *sheet;
    const char *project;
    const char *table;
    const char *footprints;
    const char *digest;
    const char *text;
    /* The name of a file with another content, or NULL. */
    const char *file;
} Project;


typedef struct {
    const char *uuid;
    const char *text;
    double x;
    double y;
} Item;

typedef struct {
    const char *rule;
    Item items[2];
} Case;

#define PIN_1 {"", "Symbol U1 Pin 1 [N, Input, Line]", 0.0, 0.0}
#define SYMBOL_1 {"s1", "Symbol U1 [AMP]", 0.0, 0.0}
#define NO_ITEM {NULL, NULL, 0.0, 0.0}
#define AT(id, x, y) {id, "", x, y}

static const Case cases[] = {
    {"bus_to_net_conflict", {AT("b1", 0.0, 50.8), NO_ITEM}},
    {"bus_to_bus_conflict", {AT("l3", 0.0, 50.8), NO_ITEM}},
    {"net_not_bus_member", {AT("e1", 12.7, 50.8), NO_ITEM}},
    {"no_connect_connected", {PIN_1, NO_ITEM}},
    {"no_connect_dangling", {AT("m1", 12.7, 0.0), NO_ITEM}},
    {"label_dangling", {AT("l1", 12.7, 0.0), NO_ITEM}},
    {"wire_dangling", {AT("w1", 0.0, 0.0), NO_ITEM}},
    {"pin_not_connected", {PIN_1, NO_ITEM}},
    {"pin_to_pin", {PIN_1, NO_ITEM}},
    {"pin_not_driven", {PIN_1, NO_ITEM}},
    {"power_pin_not_driven", {PIN_1, NO_ITEM}},
    {"multiple_net_names", {AT("l1", 12.7, 0.0), NO_ITEM}},
    {"isolated_pin_label", {AT("l1", 12.7, 0.0), NO_ITEM}},
    {"unconnected_wire_endpoint", {AT("w1", 0.0, 0.0), NO_ITEM}},
    {"hier_label_mismatch", {AT("l1", 12.7, 0.0), NO_ITEM}},
    {"label_multiple_wires",
     {AT("l1", 12.7, 0.0), AT("w1", 0.0, 0.0)}},
    {"four_way_junction", {AT("w1", 0.0, 0.0), PIN_1}},
    {"same_local_global_label",
     {AT("l2", 25.4, 0.0), AT("l1", 12.7, 0.0)}},
    {"same_local_global_power",
     {AT("l2", 25.4, 0.0), AT("l1", 12.7, 0.0)}},
    {"different_unit_net", {PIN_1, NO_ITEM}},
    {"duplicate_pins", {PIN_1, NO_ITEM}},
    {"ground_pin_not_ground", {PIN_1, NO_ITEM}},
    {"missing_unit", {SYMBOL_1, NO_ITEM}},
    {"missing_input_pin", {SYMBOL_1, NO_ITEM}},
    {"missing_bidi_pin", {SYMBOL_1, NO_ITEM}},
    {"missing_power_pin", {SYMBOL_1, NO_ITEM}},
    {"stacked_pin_name", {PIN_1, NO_ITEM}},
    {"endpoint_off_grid", {AT("w8", 0.5, 101.6), NO_ITEM}},
    {"duplicate_sheet_names",
     {AT("h1", 0.0, 254.0), AT("h2", 50.8, 254.0)}},
    {"similar_labels",
     {AT("l4", 50.8, 0.0), AT("l5", 63.5, 0.0)}},
    {"similar_power",
     {{"", "Symbol #PWR1 Pin 1 [VCC, Power input, Line]", 76.2, 0.0},
      {"", "Symbol #PWR2 Pin 1 [vcc, Power input, Line]", 88.9, 0.0}}},
    {"similar_label_and_power",
     {AT("l4", 50.8, 0.0),
      {"", "Symbol #PWR2 Pin 1 [vcc, Power input, Line]", 88.9, 0.0}}},
    {"single_global_label", {AT("l4", 50.8, 0.0), NO_ITEM}},
    /* KiCad gives a field a random UUID. */
    {"field_name_whitespace", {SYMBOL_1, AT("random", 0.0, 0.0)}},
    {"different_unit_footprint",
     {SYMBOL_1, {"s2", "Symbol U1 [AMP]", 0.0, 127.0}}},
    {"undefined_netclass", {SYMBOL_1, NO_ITEM}},
    {"footprint_filter", {SYMBOL_1, NO_ITEM}},
    {"footprint_link_issues", {SYMBOL_1, NO_ITEM}},
    {"lib_symbol_issues", {SYMBOL_1, NO_ITEM}},
    {"lib_symbol_mismatch", {SYMBOL_1, NO_ITEM}},
    {"unresolved_variable", {SYMBOL_1, NO_ITEM}},
    {"generic-warning", {SYMBOL_1, NO_ITEM}},
    {"generic-error", {SYMBOL_1, NO_ITEM}},
    {"simulation_model_issue", {SYMBOL_1, NO_ITEM}},
    {"bus_definition_conflict", {AT("b1", 0.0, 50.8), NO_ITEM}},
    {"bus_entry_needed", {AT("b1", 0.0, 50.8), NO_ITEM}},
    {"duplicate_reference", {SYMBOL_1, NO_ITEM}},
    {"extra_units", {SYMBOL_1, NO_ITEM}},
    {"unannotated", {SYMBOL_1, NO_ITEM}},
    {"unit_value_mismatch", {SYMBOL_1, NO_ITEM}}
};

enum { CASES = sizeof cases / sizeof cases[0] };

static void add_item(CpSnapshot *s, const Item *own)
{
    CpSnapItem *item = own->uuid == NULL ? NULL : cp_snap_add_item(s);
    if (item != NULL) {
        item->uuid = cp_snap_store(s, own->uuid);
        item->text = cp_snap_store(s, own->text);
        item->x = (int64_t)(own->x * 10.0 + 0.5) * 100000;
        item->y = (int64_t)(own->y * 10.0 + 0.5) * 100000;
    }
}

static void add_finding(CpSnapshot *s, const Case *c, const char *text)
{
    CpSnapFinding *finding = cp_snap_add_finding(s);
    finding->rule = cp_snap_store(s, c->rule);
    finding->severity = cp_snap_store(s, "error");
    finding->sheet = cp_snap_store(s, "/r");
    finding->text = cp_snap_store(s, text);
    for (size_t i = 0U; i < 2U; ++i) {
        add_item(s, &c->items[i]);
    }
}

static void start(CpSnapshot *s, const Project *p)
{
    cp_snap_reset(s);
    s->has_findings = true;
    s->digest = cp_snap_store(s, p->digest);
    CpSnapSheet *sheet = cp_snap_add_sheet(s);
    sheet->path = cp_snap_store(s, "/r");
    sheet->name = sheet->path;
    sheet->file = cp_snap_store(s, "a");
}

/* The steps of the command. */
static void settle(CpSnapshot *s, const Project *p)
{
    const CpNetSheet own = {s, &map, NULL, &places, 0U};
    const size_t length = strlen(p->sheet);
    cp_project_read(&states.objects.project, p->project, strlen(p->project), &pull);
    files.count = sizeof names / sizeof names[0];
    for (size_t i = 0U; i < files.count; ++i) {
        check(cp_copy(files.names[i], sizeof files.names[i], names[i]), "files",
              names[i]);
        files.hashes[i] = p->file != NULL && cp_text_is(names[i], p->file)
            ? 8U : 7U;
    }
    cp_project_tool(&states.objects.project, 5U);
    cp_project_table(&states.objects.project, CP_TABLE_SYMBOLS, p->table,
                     strlen(p->table), &files);
    cp_project_table(&states.objects.project, CP_TABLE_FOOTPRINTS, p->footprints,
                     strlen(p->footprints), &files);
    cp_members_start(&members, s);
    cp_findings_start(&states, s);
    for (size_t step = 0U; step < 2U; ++step) {
        const bool second = (bool)(step == 1U);
        cp_findings_text(&states, "a", p->sheet, length, second);
        if (cp_rv_names_read(&map, p->sheet, length) != CP_KLIB_OK) {
            cp_members_lose(&members, s, "a");
            cp_findings_lose(&states);
        } else {
            cp_net_read_places(&own);
            if (cp_members_need(&members, s, "a", second)) {
                cp_members_sheet(&members, &own, "a", second);
            }
            cp_findings_read(&states, &own, "a", second);
        }
        if (!second) {
            cp_members_join(&members, s);
            cp_findings_join(&states, s);
        }
    }
    cp_findings_finish(&states, s);
    cp_members_finish(&members, s);
    cp_findings_explain(s, doc, sizeof doc);
    cp_order_findings(s, &work);
    check((bool)!s->overflow, "settle", "overflow");
}

static void read_project(CpSnapshot *s, const Project *p)
{
    start(s, p);
    for (size_t i = 0U; i < (size_t)CASES; ++i) {
        add_finding(s, &cases[i], p->text);
    }
    settle(s, p);
}

static void compare(void)
{
    cp_compare_reset(&result, CP_COMPARE_DESIGN);
    cp_compare_findings(&left, &right, &work, &result);
}

static bool is_new(const char *rule)
{
    for (size_t i = 0U; i < result.stored; ++i) {
        if (result.items[i].kind == CP_DIFF_FINDING_NEW
            && cp_text_is(result.items[i].subject, rule)) {
            return true;
        }
    }
    return false;
}

/* Changes */

typedef enum {
    IN_SHEET = 0,
    IN_PROJECT = 1,
    IN_TABLE = 2,
    IN_TEXT = 3,
    /* now is the name of the file. */
    IN_FILE = 4,
    IN_FOOTPRINTS = 5
} Where;

/* The rules of each function of KiCad 10.0.9. These lists are from its source and
 * not from the table of the program. */
/* CONNECTION_GRAPH::RunERC examines the objects of a net. */
#define NET_RULES " no_connect_connected no_connect_dangling label_dangling" \
    " wire_dangling pin_not_connected pin_to_pin pin_not_driven" \
    " power_pin_not_driven multiple_net_names isolated_pin_label" \
    " unconnected_wire_endpoint hier_label_mismatch label_multiple_wires" \
    " four_way_junction same_local_global_label same_local_global_power "
#define BUS_RULES " bus_to_net_conflict bus_to_bus_conflict net_not_bus_member "
/* TestMultUnitPinConflicts, TestDuplicatePinNets and TestGroundPins read the nets
 * of the placed pins. */
#define PART_RULES " different_unit_net duplicate_pins ground_pin_not_ground "
/* TestMissingUnits reads the placed units, and the pins of the other units. */
#define UNIT_RULES " missing_unit missing_input_pin missing_bidi_pin" \
    " missing_power_pin "
/* TestTextVars resolves the texts of the symbol and of its definition. */
#define TEXT_RULES " unresolved_variable generic-warning generic-error "
/* TestLibSymbolIssues reads the row and the library of the symbol. */
#define LIBRARY_RULES " lib_symbol_issues lib_symbol_mismatch "
/* A rule with the inputs "all files" is new after each change. */
#define ALL_RULES " simulation_model_issue bus_definition_conflict" \
    " bus_entry_needed duplicate_reference extra_units unannotated" \
    " unit_value_mismatch "

/* rules has each rule for which KiCad reads the changed text. also has the rules
 * that need a review because one input of Copperline has more than KiCad reads.
 * inputs says only which inputs the change is a test of. */
typedef struct {
    const char *label;
    Where where;
    const char *old;
    const char *now;
    const char *rules;
    const char *also;
    unsigned inputs;
} Change;

static const Change changes[] = {
    {"another label on the wire", IN_SHEET, "(no_connect",
     LABEL("label", "l9", "X", "0 0") "(no_connect",
     NET_RULES PART_RULES, "", CP_INPUT_NETS | CP_INPUT_PART},
    {"another name of the bus", IN_SHEET, "D[0..1]", "D[0..2]", BUS_RULES, "",
     CP_INPUT_NETS},
    {"a wire at the second unit", IN_SHEET, "(no_connect",
     WIRE("w9", "0 127", "12.7 127") "(no_connect", PART_RULES, "",
     CP_INPUT_PART},
    {"another placed unit", IN_SHEET, "(unit 2)))))", "(unit 3)))))",
     PART_RULES UNIT_RULES " stacked_pin_name ", "",
     CP_INPUT_UNITS | CP_INPUT_PART},
    {"one more unit in the definition", IN_SHEET, "(symbol \"AMP_3_1\" ",
     "(symbol \"AMP_4_1\" " PIN("input", "J", "5") ") (symbol \"AMP_3_1\" ",
     UNIT_RULES " lib_symbol_mismatch ", PART_RULES " stacked_pin_name ",
     CP_INPUT_PINS | CP_INPUT_DEFINITION},
    {"another type of a pin that is not placed", IN_SHEET,
     PIN("input", "K", "4"), PIN("power_in", "K", "4"),
     " missing_input_pin missing_power_pin lib_symbol_mismatch ",
     PART_RULES " missing_unit missing_bidi_pin stacked_pin_name ",
     CP_INPUT_PINS | CP_INPUT_DEFINITION},
    /* The two changes cancel each other in a plain sum of hashes. */
    {"two pins exchange their types", IN_SHEET,
     PIN("input", "N", "1") PIN("power_in", "GND", "2"),
     PIN("power_in", "N", "1") PIN("input", "GND", "2"),
     NET_RULES " ground_pin_not_ground lib_symbol_mismatch ",
     " different_unit_net duplicate_pins stacked_pin_name " UNIT_RULES,
     CP_INPUT_NETS | CP_INPUT_PART | CP_INPUT_PINS | CP_INPUT_DEFINITION},
    {"a text of the definition that is a word", IN_SHEET,
     FIELD("ki_fp_filters", "SO*"),
     FIELD("ki_fp_filters", "SO*") FIELD("Type", "hide"),
     " lib_symbol_mismatch ", "", CP_INPUT_DEFINITION},
    {"another footprint filter", IN_SHEET, "SO*", "DIP*",
     " lib_symbol_mismatch footprint_filter ", "",
     CP_INPUT_DEFINITION | CP_INPUT_FILTERS},
    {"another text in the definition", IN_SHEET, "\"note\"", "\"nota\"",
     TEXT_RULES " lib_symbol_mismatch ", "",
     CP_INPUT_DEFINITION | CP_INPUT_SYMBOL_TEXTS},
    {"another order of the points", IN_SHEET, "(xy 0 0) (xy 1 2)",
     "(xy 1 2) (xy 0 0)", " lib_symbol_mismatch ", "", CP_INPUT_DEFINITION},
    {"a hidden text in the definition", IN_SHEET, "\"note\" (at 0 0 0)",
     "\"note\" (at 0 0 0) (effects (hide yes))", " lib_symbol_mismatch ", "",
     CP_INPUT_DEFINITION},
    /* TestOffGridEndpoints */
    {"the other end of a line", IN_SHEET, "12.7 101.6", "12.9 101.6",
     " endpoint_off_grid ", "", CP_INPUT_ENDS},
    /* TestSimilarLabels, and RunERC for a global label that is alone */
    {"another local name", IN_SHEET, "\"q1\"", "\"q2\"", " similar_labels ", "",
     CP_INPUT_NAME},
    {"another global name", IN_SHEET, "\"Q1\"", "\"Q3\"",
     " similar_labels similar_label_and_power single_global_label ", "",
     CP_INPUT_NAME},
    {"another name of a power symbol", IN_SHEET, "\"vcc\"", "\"Vcc\"",
     " similar_power similar_label_and_power ", "", CP_INPUT_NAME},
    /* TestDuplicateSheetNames. A variable of a part can have the name of a field of
     * a sheet or of a title block. */
    {"another name of a sheet", IN_SHEET, "\"one\"", "\"ONE\"",
     " duplicate_sheet_names ", TEXT_RULES, CP_INPUT_NAME | CP_INPUT_TEXTS},
    {"another title", IN_SHEET, "\"T\"", "\"B\"", "", TEXT_RULES,
     CP_INPUT_TEXTS},
    /* TestFieldNameWhitespace */
    {"another name of a field", IN_SHEET, "\" Bad\"", "\"Bad \"",
     " field_name_whitespace ", TEXT_RULES,
     CP_INPUT_FIELD_NAMES | CP_INPUT_TEXTS},
    /* TestMultiunitFootprints, TestFootprintFilters, TestFootprintLinkIssues */
    {"another footprint", IN_SHEET, "L:SOIC", "L:SOT",
     " different_unit_footprint footprint_filter footprint_link_issues ",
     TEXT_RULES, CP_INPUT_FOOTPRINT | CP_INPUT_TEXTS},
    {"another footprint of the second unit", IN_SHEET, "L:DIP", "L:SOT",
     " different_unit_footprint ", "", CP_INPUT_FOOTPRINT},
    /* TestMissingNetclasses */
    {"another net class of a part", IN_SHEET, "\"Fast\"", "\"Slow\"",
     " undefined_netclass ", TEXT_RULES, CP_INPUT_CLASS | CP_INPUT_TEXTS},
    {"another net class of the project", IN_PROJECT, "\"Old\"", "\"New\"",
     " undefined_netclass ", "", CP_INPUT_CLASSES},
    {"another library", IN_SHEET, "(lib_id \"X:AMP\") (at 0 0 0)",
     "(lib_id \"Y:AMP\") (at 0 0 0)", LIBRARY_RULES, TEXT_RULES,
     CP_INPUT_LIBRARY_ID | CP_INPUT_TEXTS},
    {"another value", IN_SHEET, FIELD("Value", "V") FIELD("Footprint", "L:SOIC"),
     FIELD("Value", "W") FIELD("Footprint", "L:SOIC"), TEXT_RULES, "",
     CP_INPUT_TEXTS},
    {"another variable in a text", IN_SHEET, "${A} ${B}",
     "${A} ${C}", TEXT_RULES, "", CP_INPUT_TEXTS},
    {"a variable goes away", IN_PROJECT, "\"B\":\"x\"", "", TEXT_RULES, "",
     CP_INPUT_TEXTS},
    {"another value of a variable", IN_PROJECT, "\"B\":\"x\"", "\"B\":\"y\"",
     TEXT_RULES, "", CP_INPUT_TEXTS},
    {"a new variable", IN_PROJECT, "\"B\":\"x\"", "\"B\":\"x\",\"A\":\"\"",
     TEXT_RULES, "", CP_INPUT_TEXTS},
    {"the library of the symbol", IN_FILE, NULL, "x.kicad_sym", LIBRARY_RULES, "",
     CP_INPUT_LIBRARIES},
    {"the library of the footprint", IN_FILE, NULL, "lib/L.pretty/SOIC.kicad_mod",
     " footprint_link_issues ", "", CP_INPUT_LIBRARIES},
    {"a library outside the project", IN_TABLE, "${KIPRJMOD}/x", "/home/x",
     LIBRARY_RULES, "", CP_INPUT_LIBRARIES},
    {"another table of the footprints", IN_FOOTPRINTS, "\"L\"", "\"M\"",
     " footprint_link_issues ", "", CP_INPUT_LIBRARIES},
    {"another text of KiCad", IN_TEXT, NULL, NULL,
     " generic-warning generic-error ", "", CP_INPUT_WORDS},
    /* A new save by KiCad makes these changes. */
    {"a backup", IN_FILE, NULL, "p-backups/p-1.zip", "", "", 0U},
    {"new empty fields in the definition", IN_SHEET,
     FIELD("ki_fp_filters", "SO*"), FIELD("ki_fp_filters", "SO*")
     FIELD("Datasheet", "") FIELD("Description", "~")
     "(in_bom yes) (on_board yes) (embedded_fonts no)", "", "", 0U},
    {"another order in the definition", IN_SHEET,
     PIN("input", "N", "1") PIN("power_in", "GND", "2"),
     PIN("power_in", "GND", "2") PIN("input", "N", "1"), "", "", 0U},
    {"another form of the power symbol", IN_SHEET, "(power global)", "(power)",
     "", "", 0U},
    {"a new empty field of the part", IN_SHEET, FIELD("Note", "${A} ${B}"),
     FIELD("Note", "${A} ${B}") FIELD("Datasheet", ""), "", "", 0U},
    /* No table names these files, or no part of the finding uses the library. */
    {"a file of notes", IN_FILE, NULL, "README.md", "", "", 0U},
    {"the manifest of Copperline", IN_FILE, NULL, "copperline-schematic.json", "",
     "", 0U},
    {"the library of another symbol", IN_FILE, NULL, "z.kicad_sym", "", "", 0U},
    {"a directory with a longer name", IN_FILE, NULL,
     "lib/L.pretty2/SOIC.kicad_mod", "", "", 0U},
    /* These changes are far away. */
    {"a value far away", IN_SHEET, "\"10k\"", "\"22k\"", "", "", 0U},
    {"a text far away", IN_SHEET, "\"far\"", "\"away\"", "", "", 0U},
    {"a variable without a use", IN_PROJECT, "\"B\":\"x\"",
     "\"B\":\"x\",\"D\":\"1\"", "", "", 0U},
    {"a rule of a net class", IN_PROJECT, "0.2", "0.3", "", "", 0U},
    {"a power symbol of one sheet", IN_SHEET, "(power global)", "(power local)",
     "", "", 0U},
    {"another annotation", IN_SHEET, "\"R9\"", "\"R10\"", "", "", 0U},
    {"another part far away", IN_SHEET, "(text \"far\"",
     "(symbol (lib_id \"R\") (at 254 127 0) (unit 1) (uuid \"s8\")"
     FIELD("Reference", "R8") ")(text \"far\"", "", "", 0U}
};

enum { CHANGES = sizeof changes / sizeof changes[0] };

/* Replace each place of the text. */
static const char *replace(const char *text, const char *old, const char *now) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t used = 0U;
    size_t count = 0U;
    const char *at = text;
    while (*at != '\0' && used + strlen(now) + 1U < sizeof buffer) {
        const bool same = (bool)(strncmp(at, old, strlen(old)) == 0);
        const char *from = same ? now : at;
        const size_t length = same ? strlen(now) : 1U;
        memcpy(&buffer[used], from, length);
        used += length;
        at += same ? strlen(old) : 1U;
        count += same ? 1U : 0U;
    }
    buffer[used] = '\0';
    check((bool)(count == 1U && *at == '\0'), "change", old);
    return buffer;
}

static Project make(const Change *c)
{
    Project p = {root, project, table, footprints, "fnv1a64:0000000000000001",
                 "KiCad", NULL};
    if (c == NULL) {
        return p;
    }
    p.digest = "fnv1a64:0000000000000002";
    p.sheet = c->where == IN_SHEET ? replace(root, c->old, c->now) : root;
    p.project = c->where == IN_PROJECT ? replace(project, c->old, c->now)
                                       : project;
    p.table = c->where == IN_TABLE ? replace(table, c->old, c->now) : table;
    p.text = c->where == IN_TEXT ? "Other" : "KiCad";
    p.file = c->where == IN_FILE ? c->now : NULL;
    p.footprints = c->where == IN_FOOTPRINTS
        ? replace(footprints, c->old, c->now) : footprints;
    return p;
}

/* The list has a space before and after each word. */
static bool has_rule(const char *list, const char *rule) // NOLINT(bugprone-easily-swappable-parameters)
{
    char word[64];
    const int length = snprintf(word, sizeof word, " %s ", rule);
    return (bool)(length > 0 && (size_t)length < sizeof word
                  && strstr(list, word) != NULL);
}

static void test_changes(void)
{
    static unsigned tested[CASES];
    const Project base = make(NULL);
    read_project(&left, &base);
    for (size_t k = 0U; k < (size_t)CHANGES; ++k) {
        const Change *c = &changes[k];
        const Project other = make(c);
        read_project(&right, &other);
        compare();
        for (size_t i = 0U; i < (size_t)CASES; ++i) {
            const char *rule = cases[i].rule;
            const bool all = has_rule(ALL_RULES, rule);
            const bool read = (bool)(all || has_rule(c->rules, rule)
                                     || has_rule(c->also, rule));
            check((bool)(is_new(rule) == read), c->label, rule);
            tested[i] |= all ? (unsigned)CP_INPUT_PROJECT : 0U;
            tested[i] |= read && !all
                ? c->inputs & cp_rule_inputs(rule)->inputs : 0U;
        }
    }
    for (size_t i = 0U; i < (size_t)CASES; ++i) {
        check((bool)(tested[i] == cp_rule_inputs(cases[i].rule)->inputs),
              "an input without a change", cases[i].rule);
    }
}

/* The same project gives the same findings, also if the inputs are not sure. */
static void test_same(void)
{
    const Project base = make(NULL);
    Project lost = base;
    read_project(&left, &base);
    read_project(&right, &base);
    compare();
    check((bool)(result.classes[CP_FINDING_UNCHANGED] == right.finding_count
                 && result.count == 0U), "same project", "all unchanged");
    lost.sheet = "(kicad_sch (version 20260306) (label";
    read_project(&left, &lost);
    read_project(&right, &lost);
    compare();
    check((bool)(result.count == 0U), "same damaged project", "all unchanged");
    for (size_t i = 0U; i < right.finding_count; ++i) {
        check(cp_finding_is_unsure(&right, &right.findings[i]), "damaged",
              cp_snap_text(&right, right.findings[i].rule));
    }
    lost.digest = "fnv1a64:0000000000000002";
    read_project(&right, &lost);
    compare();
    check((bool)(result.classes[CP_FINDING_NEW] == right.finding_count),
          "damaged project", "all new");
}

/* Each rule is one time in the list and in the cases. */
static void test_rules(void)
{
    size_t silent = 0U;
    size_t installed = 0U;
    size_t unknown = 0U;
    for (size_t i = 0U; i < cp_rule_inputs_count(); ++i) {
        const CpRuleInputs *own = cp_rule_inputs_at(i);
        size_t count = 0U;
        for (size_t k = 0U; k < (size_t)CASES; ++k) {
            count += cp_text_is(cases[k].rule, own->rule) ? 1U : 0U;
        }
        silent += own->silent ? 1U : 0U;
        installed += (own->inputs & (unsigned)CP_INPUT_LIBRARIES) != 0U
            ? 1U : 0U;
        unknown += !own->silent
            && (own->inputs & (unsigned)CP_INPUT_PROJECT) != 0U ? 1U : 0U;
        check((bool)(count == 1U && cp_rule_inputs(own->rule) == own),
              "rule", own->rule);
        check((bool)(own->objects <= (unsigned)CP_OBJECT_PER_FINDING
                     && own->inputs != 0U), "row", own->rule);
    }
    /* The classes of docs/schematic-check.md. The other 40 rules are complete. */
    check((bool)(cp_rule_inputs_count() == (size_t)CASES && CASES == 50
                 && silent == 6U && installed == 3U && unknown == 1U),
          "rules", "number");
    check((bool)(cp_rule_inputs_at(cp_rule_inputs_count()) == NULL
                 && cp_rule_input_name((size_t)CP_INPUT_COUNT)[0] == '\0'
                 && cp_rule_inputs("a_new_rule")->inputs
                     == (unsigned)CP_INPUT_PROJECT
                 && cp_rule_inputs(NULL)->inputs == (unsigned)CP_INPUT_PROJECT),
          "rules", "unknown");
}

/* Texts */

typedef struct {
    const char *label;
    const char *text;
    const char *project;
    /* A part of the reason, or NULL. */
    const char *reason;
} TextCase;

static const TextCase texts[] = {
    {"a name", "${A}", "{}", NULL},
    {"a name in the project", "${A}", "{\"text_variables\":{\"A\":\"1\"}}", NULL},
    {"no variables", "${A}", "{\"text_variables\":null}", NULL},
    {"an open name", "${A", "{}", NULL},
    {"a statement", "${ERC_ERROR U1: look}", "{}", NULL},
    {"another part", "${U2:VALUE}", "{}", "only KiCad knows"},
    {"a name in a name", "${A${B}}", "{}", "only KiCad knows"},
    {"an expression", "@{1+1}", "{}", "only KiCad knows"},
    {"a net", "${NET_NAME}", "{}", "only KiCad knows"},
    {"a function", "${PIN_NAME(1)}", "{}", "only KiCad knows"},
    {"a value with a variable", "${A}",
     "{\"text_variables\":{\"A\":\"${U2:VALUE}\"}}", "only KiCad knows"},
    {"a value that is no text", "${A}", "{\"text_variables\":{\"A\":1}}",
     "over a limit"},
    {"variables that are no object", "${A}", "{\"text_variables\":[]}",
     "over a limit"},
    {"a damaged project", "${A}", "{", "over a limit"},
    {"a damaged project without a variable", "A", "{", NULL}
};

static void read_text(CpSnapshot *s, const TextCase *c, const char *rule)
{
    static char sheet[1024];
    Project p = make(NULL);
    const Case own = {rule, {AT("t1", 0.0, 0.0), NO_ITEM}};
    (void)snprintf(sheet, sizeof sheet, HEAD ") (text_box \"%s\" (at 0 0 0)"
                   " (uuid \"t1\")))", c->text);
    p.sheet = sheet;
    p.project = c->project;
    start(s, &p);
    add_finding(s, &own, "KiCad");
    settle(s, &p);
}

static void test_texts(void)
{
    for (size_t i = 0U; i < sizeof texts / sizeof texts[0]; ++i) {
        const TextCase *c = &texts[i];
        read_text(&right, c, "unresolved_variable");
        const char *text = cp_snap_text(&right, right.findings[0].text);
        const bool sure = (bool)!cp_finding_is_unsure(&right,
                                                      &right.findings[0]);
        check((bool)(sure == (c->reason == NULL)), c->label, text);
        check((bool)(c->reason == NULL || strstr(text, c->reason) != NULL),
              c->label, text);
    }
    /* The net classes are not known. */
    read_text(&right, &texts[sizeof texts / sizeof texts[0] - 1U],
              "undefined_netclass");
    check(cp_finding_is_unsure(&right, &right.findings[0]), "net classes",
          "damaged project");
}

/* Project files with another form of the net classes. */
static void test_classes(void)
{
    static const char *const good[] = {"{\"net_settings\":{\"classes\":null}}",
        "{\"net_settings\":{\"classes\":[]}}", "{\"net_settings\":{\"a\":1}}"};
    static const char *const bad[] = {"[]", "{\"net_settings\":[]}",
        "{\"net_settings\":{\"classes\":1}}",
        "{\"net_settings\":{\"classes\":[1]}}",
        "{\"net_settings\":{\"classes\":[{\"name\":1}]}}"};
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        cp_project_read(&states.objects.project, good[i], strlen(good[i]), &pull);
        check((bool)(!states.objects.project.lost
                     && states.objects.project.classes == 0U), "classes", good[i]);
    }
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        cp_project_read(&states.objects.project, bad[i], strlen(bad[i]), &pull);
        check(states.objects.project.lost, "classes refused", bad[i]);
    }
}

/* Libraries */

#define ROW(type, uri) "(sym_lib_table (lib (name \"X\") (type \"" type \
    "\") (uri \"" uri "\")))"

static bool read_library(const char *text, const char *identifier,
                         uint64_t *hash)
{
    CpProjectInputs *own = &states.objects.project;
    cp_project_read(own, "{}", 2U, &pull);
    cp_project_table(own, CP_TABLE_SYMBOLS, text, strlen(text), &files);
    *hash = CP_HASH_START;
    return cp_project_library(own, CP_TABLE_SYMBOLS,
                              cp_project_library_name(identifier), hash);
}

/* found says that a change of the file lib/x.kicad_sym is a change of the library
 * X. sure says that Copperline can read all of the library. */
static void test_tables(void)
{
    static const struct {
        const char *text;
        bool sure;
        bool found;
    } rows[] = {{ROW("KiCad", "${KIPRJMOD}/lib/x.kicad_sym"), true, true},
        {ROW("KiCad", "${KIPRJMOD}/LIB/X.kicad_sym"), true, true},
        {ROW("KiCad", "${KIPRJMOD}/lib"), true, true},
        {ROW("KiCad", "${KIPRJMOD}/li"), true, false},
        {ROW("KiCad", "${KIPRJMOD}/lib/x"), true, false},
        {ROW("KiCad", "${KICAD10_SYMBOL_DIR}/x.kicad_sym"), true, false},
        {ROW("KiCad", "${KICAD10_FOOTPRINT_DIR}/x.pretty"), true, false},
        {"(sym_lib_table)", true, false},
        {ROW("KiCad", "${KICAD10_SYMBOL_DIR}/../x.kicad_sym"), false, false},
        {ROW("KiCad", "${KIPRJMOD}/../x.kicad_sym"), false, false},
        {ROW("KiCad", "${KIPRJMOD}/./lib/x.kicad_sym"), false, false},
        {ROW("KiCad", "${KIPRJMOD}/lib//x.kicad_sym"), false, false},
        {ROW("KiCad", "${KIPRJMOD}/lib/"), false, false},
        {ROW("KiCad", "${KIPRJMOD}/${LIB}/x.kicad_sym"), false, false},
        {ROW("KiCad", "${KIPRJMOD}/lib\\\\x.kicad_sym"), false, false},
        {ROW("KiCad", "${KIPRJMOD}/\xC3\xA9.kicad_sym"), false, false},
        {ROW("KiCad", "${KICAD10_3RD_PARTY}/x.kicad_sym"), false, false},
        {ROW("KiCad", "${MY_LIB}/x.kicad_sym"), false, false},
        {ROW("KiCad", "/x.kicad_sym"), false, false},
        {ROW("Legacy", "${KIPRJMOD}/lib/x.kicad_sym"), false, true},
        {ROW("Table", "${KIPRJMOD}/more"), false, false},
        {"(sym_lib_table (lib (uri", false, false}, {"", false, false},
        {"(fp_lib_table)", false, false},
        {"(sym_lib_table (lib (uri ())))", false, false}};
    files.count = 1U;
    check(cp_copy(files.names[0], sizeof files.names[0], "lib/x.kicad_sym"),
          "table", "file");
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        uint64_t before = 0U;
        uint64_t after = 0U;
        files.hashes[0] = 1U;
        check((bool)(read_library(rows[i].text, "X:a", &before) == rows[i].sure),
              "table", rows[i].text);
        files.hashes[0] = 2U;
        (void)read_library(rows[i].text, "X:a", &after);
        check((bool)((before != after) == rows[i].found), "library",
              rows[i].text);
    }
}

/* Only the library with the name of the identifier counts. */
static void test_library_names(void)
{
    static const struct {
        const char *identifier;
        bool sure;
    } rows[] = {{"X:a", false}, {"X{colon}Y:a", false}, {"Device:R", true},
                {"X", true}, {":a", true}, {"", true}};
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        uint64_t hash = 0U;
        check((bool)(read_library(ROW("KiCad", "/x.kicad_sym"),
                                  rows[i].identifier, &hash) == rows[i].sure),
              "library name", rows[i].identifier);
    }
}

/* A variable in the footprint can have the name of each library. */
static void test_footprint_variable(void)
{
    static const Change change = {"", IN_SHEET, "L:SOIC", "${FP}", "", "", 0U};
    static const Case link = {"footprint_link_issues", {SYMBOL_1, NO_ITEM}};
    Project p = make(&change);
    CpSnapshot *const sides[2] = {&left, &right};
    for (size_t i = 0U; i < 2U; ++i) {
        p.file = i == 0U ? NULL : "lib/L.pretty/SOIC.kicad_mod";
        start(sides[i], &p);
        add_finding(sides[i], &link, "KiCad");
        settle(sides[i], &p);
    }
    compare();
    check(is_new("footprint_link_issues"), "footprint variable", "library");
}

/* These files are no design, also for a finding that is not sure. */
static void test_unread_files(void)
{
    static const struct {
        const char *name;
        bool unread;
    } rows[] = {{"p-backups/p-2026-12-25_100000.zip", true},
        {"~p.kicad_sch.lck", true}, {"fp-info-cache", true},
        {"p.kicad_prl", true}, {"copperline-schematic.json", true},
        {"copperline-pins.json", true}, {"copperline-toolchain.json", true},
        {"copperline-upgrade.json", true}, {"copperline-review/U1.svg", true},
        {"p.requests/0001.json", true}, {"sub/p.requests/9999.json", true},
        {".requests/0001.json", false}, {"requests/0001.json", false},
        {"p.requests/001.json", false}, {"p.requests/0001.lib", false},
        {"p.requests/a/0001.json", false}, {"0001.json", false},
        {"p.requests/0001.new", true}, {"p.requests/0001.new-1", false},
        {"p.obligations.jsonl", true}, {"sub/p.obligations.jsonl", true},
        {".obligations.jsonl", false}, {"obligations.jsonl", false},
        {"p.obligations.json", false}, {"p.obligations.jsonl/a.lib", false},
        {"p.layout-profile.json", true}, {"sub/p.layout-profile.json", true},
        {"p.layout-profile.jsonl", false}, {"layout-profile.json", false},
        {"p.routes.json", true}, {"sub/p.routes.json", true},
        {"p.routes.jsonl", false}, {"routes.json", false}, {".routes.json", false},
        {"p.routes.json/a.lib", false},
        {"p.review.json", true}, {"sub/p.review.json", true},
        {"p.review.json.lib", false}, {"p.review", false},
        {"p.decisions/0001.json", true}, {"p.decisions/0001.json.sig", true},
        {"p.decisions/0001.new-3", true}, {"sub/p.decisions/0001.json", true},
        {"p.decisions/0001.new-x", false}, {"p.decisions/0001.sig", false},
        {"p.decisions/model.lib", false}, {"decisions/0001.json", false},
        {"copperline-constraints.json", true},
        {"sub/copperline-constraints.json", false},
        {"p.kicad_pcb.copperline-stage/copy", true},
        {"sub/copy-1.copperline-stage/copy", true},
        {"p.copperline-stage/model.lib", false}, {"copy", false},
        {"copperline-review/a/b.svg", false}, {"copperline-review/.svg", false},
        {"", false}, {"/", false}, {"sub/", false},
        /* KiCad can read these files if a text names them. */
        {"copperline-review/model.lib", false}, {"model.lib", false},
        {"copperline-generated.kicad_sym", false}, {"README.md", false},
        {"sub/copperline-schematic.json", false}, {"a.svg", false},
        {"p.kicad_sch", false}, {"p-backups/a.kicad_sch", false}};
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        check((bool)(cp_project_file_is_unread(rows[i].name) == rows[i].unread),
              "unread file", rows[i].name);
    }
    check((bool)!cp_project_file_is_unread(NULL), "unread file", "none");
}

/* Limits of the reader */

static void test_limits(void)
{
    static char text[(size_t)CP_PROJECT_MAX_VARIABLES * 32U];
    size_t used = 0U;
    used += (size_t)snprintf(text, sizeof text, "{\"text_variables\":{");
    for (size_t i = 0U; i <= (size_t)CP_PROJECT_MAX_VARIABLES; ++i) {
        used += (size_t)snprintf(&text[used], sizeof text - used,
                                 "%s\"V%zu\":\"\"", i == 0U ? "" : ",", i);
    }
    (void)snprintf(&text[used], sizeof text - used, "}}");
    cp_project_read(&states.objects.project, text, strlen(text), &pull);
    check(states.objects.project.lost, "limit", "variables");
    used = (size_t)snprintf(text, sizeof text, "(sym_lib_table");
    for (size_t i = 0U; i <= (size_t)CP_PROJECT_MAX_LIBRARIES; ++i) {
        used += (size_t)snprintf(&text[used], sizeof text - used, " (lib)");
    }
    (void)snprintf(&text[used], sizeof text - used, ")");
    uint64_t hash = 0U;
    check((bool)!read_library(text, "Device:R", &hash), "limit", "libraries");
    used = (size_t)snprintf(text, sizeof text, "(kicad_sch (lib_symbols");
    for (size_t i = 0U; i <= (size_t)CP_RV_MAX_DEFINITIONS; ++i) {
        used += (size_t)snprintf(&text[used], sizeof text - used,
                                 " (symbol \"S%zu\")", i);
    }
    (void)snprintf(&text[used], sizeof text - used, "))");
    cp_objects_start(&states.objects);
    cp_objects_sort(&states.objects);
    cp_objects_read(&states.objects, "a", text, strlen(text));
    check(states.objects.lost, "limit", "definitions");
}

/* A definition that cannot be read, or that has many groups in each other. */
static void test_definitions(void)
{
    static const struct {
        const char *body;
        bool lost;
    } rows[] = {{"(a)", false}, {"(pin input line (name hide) hide)", false},
        {"(a (b c", true}, {"((a))", true}, {"(\"a\")", true},
        {"(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a(a"
         "))))))))))))))))))))))))))))))))))", true}};
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        static char text[512];
        (void)snprintf(text, sizeof text,
                       "(kicad_sch (lib_symbols (symbol \"A\" %s)))",
                       rows[i].body);
        cp_objects_start(&states.objects);
        cp_objects_sort(&states.objects);
        cp_objects_read(&states.objects, "a", text, strlen(text));
        check((bool)(states.objects.lost == rows[i].lost), "definition",
              rows[i].body);
    }
}

/* With aliases in the project file, a member of a group can have each name of the
 * sheet, because the check does not have the aliases. */
static void test_aliases(void)
{
#define BUS_AND(more) HEAD ") (bus (pts (xy 0 0) (xy 12.7 0)) (uuid \"b1\"))" \
    LABEL("label", "l1", "U{USB}", "0 0") LABEL("label", "l2", "Q", "50.8 0") \
    more ")"
    static const char before[] = BUS_AND("");
    static const char after[] = BUS_AND(LABEL("label", "l3", "Q", "63.5 0"));
    const Case own = {"bus_to_net_conflict", {AT("b1", 0.0, 0.0), NO_ITEM}};
    for (size_t i = 0U; i < 2U; ++i) {
        CpSnapshot *const sides[2] = {&left, &right};
        for (size_t k = 0U; k < 2U; ++k) {
            Project p = make(NULL);
            p.sheet = k == 0U ? before : after;
            p.digest = k == 0U ? p.digest : "fnv1a64:0000000000000002";
            start(sides[k], &p);
            if (i == 1U) {
                check(cp_snap_add_setting(sides[k], "bus_aliases", "1"),
                      "aliases", "setting");
            }
            add_finding(sides[k], &own, "KiCad");
            settle(sides[k], &p);
        }
        compare();
        check((bool)(is_new("bus_to_net_conflict") == (i == 1U)), "aliases",
              i == 0U ? "not in the project" : "in the project");
    }
#undef BUS_AND
}

/* Two files with an object, a definition that is absent, and an object without a
 * UUID in the file. */
static void test_objects(void)
{
    static const struct {
        const char *body;
        const char *more;
        const char *name;
        const char *reason;
    } rows[] = {
        {"(text \"A\" (uuid \"t1\"))", "", "", NULL},
        {"(text \"A\" (uuid \"t1\"))", "(text \"A\" (uuid \"t1\"))", "",
         "equal UUIDs"},
        {"(text \"A\")", "", "", "cannot find this"},
        {"(symbol (lib_id \"Q\") (uuid \"t1\"))", "", "", "only KiCad knows"},
        /* The place and the reference are sufficient for a part. */
        {"(symbol (lib_id \"P\") (at 0 0 0) (unit 1) (property \"Reference\""
         " \"U1\" (at 0 0 0)))", "", "Symbol U1 [P]", NULL}};
    for (size_t i = 0U; i < sizeof rows / sizeof rows[0]; ++i) {
        static char sheet[1024];
        Project p = make(NULL);
        const Case own = {"generic-error",
            {{"t1", rows[i].name, 0.0, 0.0}, NO_ITEM}};
        (void)snprintf(sheet, sizeof sheet, HEAD
            "(symbol \"P\" (symbol \"P_1_1\"))) %s %s)", rows[i].body,
            rows[i].more);
        p.sheet = sheet;
        start(&right, &p);
        add_finding(&right, &own, "KiCad");
        settle(&right, &p);
        const char *text = cp_snap_text(&right, right.findings[0].text);
        check((bool)(cp_finding_is_unsure(&right, &right.findings[0])
                     == (rows[i].reason != NULL)), "object", text);
        check((bool)(rows[i].reason == NULL
                     || strstr(text, rows[i].reason) != NULL), "object", text);
    }
}

/* Labels without a UUID: KiCad names another one in each run. */
static void test_label_pairs(void)
{
    static const char *const bodies[] = {
        "(global_label \"S\" (at 0 0 0)) (global_label \"S\" (at 0 10 0)"
        " (uuid \"g2\")) (label \"S\" (at 10 0 0)) (label \"S\" (at 10 10 0))"
        " (label \"T\" (at 20 0 0)) (global_label \"T\" (at 30 0 0))",
        /* A power symbol has the name too, so the choice of KiCad stays. */
        "(global_label \"S\" (at 0 0 0)) (global_label \"S\" (at 0 10 0)"
        " (uuid \"g2\")) (label \"S\" (at 10 0 0)) (label \"S\" (at 10 10 0))"
        POWER("p1", "#PWR1", "S", "50 0")};
    for (size_t i = 0U; i < 2U; ++i) {
        static char sheet[4096];
        Project p = make(NULL);
        const Case first = {"same_local_global_label",
            {AT("x1", 0.0, 0.0), AT("x2", 10.0, 10.0)}};
        const Case second = {"same_local_global_label",
            {AT("g2", 0.0, 10.0), AT("x3", 10.0, 0.0)}};
        const Case other = {"same_local_global_label",
            {AT("x4", 30.0, 0.0), AT("x5", 20.0, 0.0)}};
        (void)snprintf(sheet, sizeof sheet, HEAD
            "(symbol \"PW\" (power global) (symbol \"PW_1_1\" "
            PIN("power_in", "V", "1") "))) %s)", bodies[i]);
        p.sheet = sheet;
        start(&left, &p);
        add_finding(&left, &first, "KiCad");
        add_finding(&left, &other, "KiCad");
        settle(&left, &p);
        start(&right, &p);
        add_finding(&right, &other, "KiCad");
        add_finding(&right, &second, "KiCad");
        settle(&right, &p);
        compare();
        check((bool)(result.classes[CP_FINDING_NEW] == i), "labels without a UUID",
              i == 0U ? "the same finding" : "a power symbol");
    }
}

/* The documentation */

/* Copy one cell of a row of a table, without the spaces at its ends. */
static const char *read_cell(const char *at, char cell[CELL_CAP])
{
    size_t used = 0U;
    while (*at == ' ') {
        at++;
    }
    while (*at != '|' && *at != '\n' && *at != '\0'
           && used + 1U < (size_t)CELL_CAP) {
        cell[used] = *at;
        used++;
        at++;
    }
    while (used > 0U && cell[used - 1U] == ' ') {
        used--;
    }
    cell[used] = '\0';
    return *at == '|' ? &at[1] : at;
}

static void write_inputs(const CpRuleInputs *rule, char out[CELL_CAP])
{
    size_t used = 0U;
    out[0] = '\0';
    for (size_t bit = 0U; bit < (size_t)CP_INPUT_COUNT; ++bit) {
        if ((rule->inputs & (1U << (unsigned)bit)) != 0U) {
            used += (size_t)snprintf(&out[used], (size_t)CELL_CAP - used, "%s%s",
                                     used == 0U ? "" : ", ",
                                     cp_rule_input_name(bit));
        }
    }
}

/* Each name between marks in the first cell is a rule. */
static void check_row(const char *cell, const char *inputs, bool seen[]) // NOLINT(bugprone-easily-swappable-parameters)
{
    char name[CELL_CAP];
    char expected[CELL_CAP];
    const char *at = strchr(cell, '`');
    while (at != NULL) {
        const char *end = strchr(&at[1], '`');
        if (end == NULL) {
            break;
        }
        const size_t length = (size_t)(end - at) - 1U;
        memcpy(name, &at[1], length);
        name[length] = '\0';
        const CpRuleInputs *own = cp_rule_inputs(name);
        write_inputs(own, expected);
        check((bool)(own->rule[0] != '\0'), "documentation: no rule", name);
        check(cp_text_is(inputs, expected), name, expected);
        for (size_t i = 0U; i < cp_rule_inputs_count(); ++i) {
            const bool same = (bool)(cp_rule_inputs_at(i) == own);
            check((bool)(!same || !seen[i]), "documentation: two times", name);
            seen[i] = (bool)(seen[i] || same);
        }
        at = strchr(&end[1], '`');
    }
}

static void test_documentation(void)
{
    static bool seen[CASES];
    FILE *file = fopen("docs/schematic-check.md", "rb");
    check((bool)(file != NULL), "documentation", "open");
    if (file == NULL) {
        return;
    }
    const size_t length = fread(doc, 1U, sizeof doc - 1U, file);
    doc[length] = '\0';
    check((bool)(fclose(file) == 0 && length + 1U < sizeof doc),
          "documentation", "read");
    const char *at = strstr(doc, "| Rule | What KiCad shows | Inputs |");
    check((bool)(at != NULL), "documentation", "table");
    at = at == NULL ? NULL : strchr(at, '\n');
    at = at == NULL ? NULL : strchr(&at[1], '\n');
    while (at != NULL && at[1] == '|') {
        char rule[CELL_CAP];
        char cell[CELL_CAP];
        char inputs[CELL_CAP];
        const char *next = read_cell(&at[2], rule);
        next = read_cell(next, cell);
        next = read_cell(next, inputs);
        check_row(rule, inputs, seen);
        at = strchr(next, '\n');
    }
    for (size_t i = 0U; i < cp_rule_inputs_count(); ++i) {
        check(seen[i], "documentation: no row", cp_rule_inputs_at(i)->rule);
    }
}

int main(void)
{
    test_rules();
    test_same();
    test_changes();
    test_texts();
    test_classes();
    test_tables();
    test_library_names();
    test_footprint_variable();
    test_unread_files();
    test_limits();
    test_definitions();
    test_aliases();
    test_objects();
    test_label_pairs();
    test_documentation();
    if (failures != 0) {
        return 1;
    }
    return puts("PASS rule inputs") < 0 ? 1 : 0;
}
