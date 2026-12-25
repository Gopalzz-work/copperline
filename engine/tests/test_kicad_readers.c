#include <stdio.h>
#include <string.h>
#include "../src/erc_report.h"
#include "../src/index_sort.h"
#include "../src/inspect.h"
#include "../src/netlist_read.h"
#include "../src/snapshot.h"
#include "../src/text.h"
#include "../src/xml_read.h"

/* The files that KiCad 10.0.8 writes, in short form. The sheet "Channel" is
 * used two times, U1 has one unit on the root sheet and one on Channel A. */
#define ROOT "/10000000-0000-4000-8000-000000000000"
#define SIDE_A "/20000000-0000-4000-8000-00000000000a"
#define SIDE_B "/20000000-0000-4000-8000-00000000000b"
#define UNIT_1 "30000000-0000-4000-8000-000000000001"
#define UNIT_2 "30000000-0000-4000-8000-000000000002"
#define PART_R "30000000-0000-4000-8000-000000000003"
#define VERSION "10.0.8"

static const char netlist[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<export version=\"E\">\n"
    "<design><source>/work/copy/dual.kicad_sch</source><date>2026</date>"
    "<tool>Eeschema 10.0.8-10.0.8~ubuntu24.04.1</tool>"
    "<sheet number=\"1\" name=\"/\" tstamps=\"/\"><title_block><title/>"
    "<source>dual.kicad_sch</source></title_block></sheet>"
    "<sheet number=\"2\" name=\"/A/\" tstamps=\"" SIDE_A "/\"/>"
    "<sheet number=\"3\" name=\"/B/\" tstamps=\"" SIDE_B "/\"/></design>"
    "<components><comp ref=\"R101\"><value>4k7 \xce\xa9</value>"
    "<footprint>Resistor_SMD:R_0603</footprint>"
    "<fields><field name=\"Footprint\">Resistor_SMD:R_0603</field>"
    "<field name=\"MPN\">A &amp; B</field><field name=\"Empty\"/></fields>"
    "<libsource lib=\"Device\" part=\"R\" description=\"\"/>"
    "<property name=\"dnp\"/><property name=\"exclude_from_board\"/>"
    "<sheetpath names=\"/A/\" tstamps=\"" SIDE_A "/\"/>"
    "<tstamps>" PART_R "</tstamps></comp>"
    "<comp ref=\"R201\"><value>1k</value>"
    "<libsource lib=\"Device\" part=\"R\" description=\"\"/>"
    "<property name=\"exclude_from_bom\"/>"
    "<tstamps>" PART_R "</tstamps></comp>"
    "<comp ref=\"U1\"><value>LM358</value>"
    "<libsource lib=\"Amplifier\" part=\"LM358\" description=\"\"/>"
    "<tstamps>" UNIT_1 " " UNIT_2 "</tstamps></comp></components>"
    "<libparts/><libraries/><nets>"
    "<net code=\"1\" name=\"/A/IN\" class=\"Default\">"
    "<node ref=\"R101\" pin=\"1\" pintype=\"passive\"/>"
    "<node ref=\"R201\" pin=\"2\" pintype=\"passive\"/>"
    "<node ref=\"U1\" pin=\"A1\" pinfunction=\"+\" pintype=\"input\"/>"
    "<node ref=\"U1\" pin=\"A1\" pinfunction=\"+\" pintype=\"input\"/></net>"
    "<net code=\"2\" name=\"unconnected-(R101-Pad2)\" class=\"Default\">"
    "<node ref=\"R101\" pin=\"2\" pintype=\"passive+no_connect\"/></net>"
    "</nets></export>\n";

static const char report[] =
    "{\"$schema\":\"https://schemas.kicad.org/erc.v1.json\","
    "\"coordinate_units\":\"mm\",\"date\":\"2026\",\"ignored_checks\":["
    "{\"description\":\"Four way\",\"key\":\"four_way_junction\"}],"
    "\"included_severities\":[\"error\",\"warning\",\"exclusion\"],"
    "\"kicad_version\":\"10.0.8\",\"sheets\":["
    "{\"path\":\"/\",\"uuid_path\":\"" ROOT "\",\"violations\":[]},"
    "{\"path\":\"/A/\",\"uuid_path\":\"" ROOT SIDE_A "\",\"violations\":["
    "{\"description\":\"Pin not connected\",\"items\":[{\"description\":"
    "\"Symbol R101\",\"pos\":{\"x\":1.27,\"y\":0.508},\"uuid\":\"" PART_R
    "\"}],\"severity\":\"error\",\"type\":\"pin_not_connected\"},"
    "{\"comment\":\"known\",\"description\":\"Library\",\"excluded\":true,"
    "\"items\":[],\"severity\":\"warning\",\"type\":\"lib_symbol_issues\"}]},"
    "{\"violations\":[],\"uuid_path\":\"" ROOT SIDE_B "\",\"path\":\"/B/\"}],"
    "\"source\":\"dual.kicad_sch\"}\n";

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpContext context; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSnapshot snapshot; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpNetlistWork netlist_work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpErcWork erc_work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char changed[16384]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

/* Replace the first occurrence. */
static size_t replace(const char *text, const char *from, const char *to)
{
    const char *at = strstr(text, from);
    if (at == NULL) {
        check(false, "replace", from);
        return 0U;
    }
    const size_t head = (size_t)(at - text);
    const size_t middle = strlen(to);
    const size_t tail = strlen(at + strlen(from));
    if (head + middle + tail + 1U > sizeof changed) {
        check(false, "replace", "size");
        return 0U;
    }
    memcpy(changed, text, head);
    memcpy(&changed[head], to, middle);
    memcpy(&changed[head + middle], at + strlen(from), tail + 1U);
    return head + middle + tail;
}

static void add_sheet(const char *path, const char *name, const char *file)
{
    CpSheetRecord *sheet = &context.sheets[context.sheet_count];
    check((bool)(cp_copy(sheet->path, sizeof sheet->path, path)
                 && cp_copy(sheet->name, sizeof sheet->name, name)
                 && cp_copy(sheet->file, sizeof sheet->file, file)),
          "fixture", name);
    context.sheet_count++;
}

static void add_part(const char *reference, const char *library, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *uuid, int sheet, unsigned unit) // NOLINT(bugprone-easily-swappable-parameters)
{
    ParsedPart *part = &context.parts[context.part_count];
    check((bool)(cp_copy(part->reference, sizeof part->reference, reference)
                 && cp_copy(part->library_id, sizeof part->library_id, library)
                 && cp_copy(part->uuid, sizeof part->uuid, uuid)),
          "fixture", reference);
    part->unit = unit;
    context.part_sheet[context.part_count] = sheet;
    context.part_count++;
}

static void make_project(void)
{
    context.sheet_count = 0U;
    context.part_count = 0U;
    add_sheet(ROOT, "", "dual.kicad_sch");
    add_sheet(ROOT SIDE_A, "A", "channel.kicad_sch");
    add_sheet(ROOT SIDE_B, "B", "channel.kicad_sch");
    add_part("U1", "Amplifier:LM358", UNIT_1, 0, 1U);
    add_part("#PWR01", "power:GND", UNIT_1, 0, 1U);
    add_part("R201", "Device:R", PART_R, 2, 1U);
    add_part("U1", "Amplifier:LM358", UNIT_2, 1, 2U);
    add_part("R101", "Device:R", PART_R, 1, 1U);
}

static bool hierarchy(CpError *error)
{
    cp_error_clear(error);
    return cp_netlist_hierarchy(&context, &snapshot, &netlist_work, error);
}

static const char *stored(CpSnapText text)
{
    return cp_snap_text(&snapshot, text);
}

/* Index order */

static int by_value(const void *values, size_t left, size_t right) // NOLINT(bugprone-easily-swappable-parameters)
{
    const int *v = values;
    return v[left] - v[right];
}

static void test_sort(void)
{
    const int values[9] = {5, 1, 4, 1, 9, 0, 7, 3, 2};
    size_t order[9];
    for (size_t count = 0U; count <= 9U; ++count) {
        cp_index_order(order, count, by_value, values);
        bool sorted = true;
        for (size_t i = 1U; i < count; ++i) {
            sorted = (bool)(sorted
                && values[order[i - 1U]] <= values[order[i]]);
        }
        check(sorted, "sort", "order");
    }
}

/* XML */

static CpXmlEvent last_event(const char *text, size_t length)
{
    static CpXmlReader reader; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    if (!cp_xml_init(&reader, text, length)) {
        return CP_XML_MALFORMED;
    }
    CpXmlEvent event = CP_XML_OPEN;
    while (event < CP_XML_END) {
        event = cp_xml_next(&reader);
        if (event == CP_XML_OPEN) {
            char value[64];
            if (reader.attribute_count > 0U
                && !cp_xml_decode(&reader, &reader.attributes[0].value, value,
                                  sizeof value)) {
                return CP_XML_MALFORMED;
            }
        }
    }
    return event;
}

static void test_xml(void)
{
    static const char *const good[] = {"<a/>", " <a> t </a>\n",
        "<?xml version=\"1.0\"?><a b='1' c=\"&lt;&#x3A9;&#65;\"><b/>x</a>",
        "<a b=\"1\"  ></a >"};
    static const char *const bad[] = {"", "<a>", "<a></b>", "</a>",
        "<a/><b/>", "<a/>text", "text<a/>", "<a b=1/>", "<a b=\"1/>",
        "<!DOCTYPE a><a/>", "<a><!-- c --></a>", "<a><![CDATA[x]]></a>",
        "<a b=\"&other;\"/>", "<a b=\"&#0;\"/>", "<a b=\"&#xD800;\"/>",
        "<a b=\"&#x110000;\"/>", "<a b=\"<\"/>", "<a b=\"1\" b=\"2\"/>",
        "<a b=\"\xff\"/>", "<a", "<", "<a b", "<a b=", "< a/>", "<a>&</a>x",
        "<a b = \"1\"/>"};
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        check(last_event(good[i], strlen(good[i])) == CP_XML_END, "xml good",
              good[i]);
    }
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check(last_event(bad[i], strlen(bad[i])) == CP_XML_MALFORMED,
              "xml bad", bad[i]);
    }
    check(last_event("<a>\0</a>", 8U) == CP_XML_MALFORMED, "xml bad", "null");
    char deep[(CP_XML_MAX_DEPTH + 1) * 3 + 1];
    for (size_t i = 0U; i <= (size_t)CP_XML_MAX_DEPTH; ++i) {
        memcpy(&deep[i * 3U], "<a>", 3U);
    }
    check(last_event(deep, sizeof deep - 1U) == CP_XML_LIMIT, "xml", "depth");
}

/* Netlist */

static bool read_netlist(const char *text, size_t length, CpError *error)
{
    make_project();
    return (bool)(hierarchy(error)
                  && cp_netlist_read(text, length, VERSION, &snapshot,
                                     &netlist_work, error));
}

static void expect_netlist(const char *from, const char *to, // NOLINT(bugprone-easily-swappable-parameters)
                           CpStatus status, const char *reason)
{
    CpError error;
    const size_t length = replace(netlist, from, to);
    const bool good = read_netlist(changed, length, &error);
    if (reason == NULL) {
        check(good, "netlist accepts", to);
    } else {
        check((bool)(!good && error.status == status
                     && cp_text_is(error.reason, reason)), reason, to);
    }
}

static void test_netlist_values(void)
{
    CpError error;
    check(read_netlist(netlist, sizeof netlist - 1U, &error), "netlist",
          error.reason);
    check((bool)(snapshot.component_count == 3U && snapshot.net_count == 2U
                 && snapshot.pin_count == 4U && snapshot.all_fields),
          "netlist", "counts");
    const CpSnapComponent *r = &snapshot.components[0];
    check((bool)(cp_text_is(stored(r->reference), "R101")
                 && cp_text_is(stored(r->value), "4k7 \xce\xa9")
                 && cp_text_is(stored(r->library), "Device:R")
                 && cp_text_is(stored(r->footprint), "Resistor_SMD:R_0603")
                 && !r->fitted && r->in_bom && !r->on_board),
          "netlist", "component");
    check((bool)(r->fields.count == 2U
                 && cp_text_is(stored(snapshot.fields[r->fields.start].value),
                               "A & B")
                 && cp_text_is(stored(
                     snapshot.fields[r->fields.start + 1U].value), "")),
          "netlist", "fields");
    const CpSnapComponent *other = &snapshot.components[1];
    check((bool)(other->fitted && !other->in_bom && other->on_board
                 && cp_text_is(stored(snapshot.units[other->units.start].path),
                               ROOT SIDE_B "/" PART_R)),
          "netlist", "the second use of a sheet has its own identity");
    check(snapshot.components[2].units.count == 2U, "netlist", "units");
    check(snapshot.nets[0].pins == 3U, "netlist", "a repeated pin counts once");
    const CpSnapPin *mark = &snapshot.pins[snapshot.pin_count - 1U];
    check((bool)(mark->no_connect
                 && cp_text_is(stored(mark->type), "passive")),
          "netlist", "no-connect mark");
}

/* A field of the user is a property with a value. A statement of KiCad has a
 * name only, so the order and the value of the field have no effect. */
static void test_netlist_statements(void)
{
    static const char mark[] = "<property name=\"exclude_from_bom\"/>";
    static const struct {
        const char *text;
        bool fitted;
        bool in_bom;
        bool on_board;
    } forms[] = {
        {"<property name=\"dnp\" value=\"\"/>", true, true, true},
        {"<property value=\"1\" name=\"exclude_from_bom\"/>", true, true, true},
        {"<property name=\"exclude_from_board\" value=\"yes\"/>", true, true,
         true},
        {"<property name=\"dnp\"/><property name=\"dnp\" value=\"0\"/>", false,
         true, true},
        {"<property name=\"exclude_from_bom\" value=\"0\"/>"
         "<property name=\"exclude_from_bom\"/>", true, false, true},
        {"<property name=\"exclude_from_board\"/>"
         "<property name=\"exclude_from_board\" value=\"\"/>", true, true,
         false}};
    for (size_t i = 0U; i < sizeof forms / sizeof forms[0]; ++i) {
        const CpSnapComponent *part = &snapshot.components[1];
        expect_netlist(mark, forms[i].text, CP_STATUS_OK, NULL);
        check((bool)(part->fitted == forms[i].fitted
                     && part->in_bom == forms[i].in_bom
                     && part->on_board == forms[i].on_board), "statement",
              forms[i].text);
    }
}

static void test_netlist_refusals(void)
{
    static const struct {
        const char *from;
        const char *to;
        const char *reason;
    } tool[] = {
        {"dual.kicad_sch</source><date>", "other.kicad_sch</source><date>",
         "netlist_other_source"},
        {"Eeschema 10.0.8-", "Eeschema 10.0.80-", "netlist_other_release"},
        {"Eeschema 10.0.8-", "Eeschema 9.0.8-", "netlist_other_release"},
        {"Eeschema 10.0.8-", "Tool 10.0.8-", "netlist_other_release"},
        {"<sheet number=\"3\" name=\"/B/\" tstamps=\"" SIDE_B "/\"/>", "",
         "netlist_sheets_differ"},
        {"tstamps=\"" SIDE_B "/\"/></design>",
         "tstamps=\"" SIDE_A "/\"/></design>", "netlist_sheets_differ"},
        {"tstamps=\"" SIDE_B "/\"/></design>",
         "tstamps=\"" SIDE_B "\"/></design>", "netlist_sheets_differ"},
        {"<comp ref=\"R201\"", "<comp ref=\"R999\"", "netlist_parts_differ"},
        {"<comp ref=\"R201\"", "<comp ref=\"R101\"", "netlist_parts_differ"},
        {UNIT_1 " " UNIT_2, UNIT_1 " " PART_R, "netlist_parts_differ"},
        {"<node ref=\"R201\"", "<node ref=\"R999\"", "netlist_parts_differ"},
        {"export version=\"E\"", "export version=\"F\"", "netlist_malformed"},
        {"<export version", "<import version", "netlist_malformed"},
        {"<net code=\"1\" name=\"/A/IN\"", "<net code=\"1\"",
         "netlist_malformed"},
        {"pin=\"A1\"", "pin=\"\"", "netlist_malformed"},
        {"</nets></export>", "</nets>", "netlist_malformed"},
        {"<nets>", "<nets><net name=\"\" class=\"\"><other/></net>",
         "netlist_malformed"}};
    for (size_t i = 0U; i < sizeof tool / sizeof tool[0]; ++i) {
        expect_netlist(tool[i].from, tool[i].to, CP_STATUS_TOOL,
                       tool[i].reason);
    }
    expect_netlist("name=\"unconnected-(R101-Pad2)\" class=\"Default\">",
        "name=\"X\" class=\"Default\"><node ref=\"U1\" pin=\"A1\""
        " pintype=\"input\"/>", CP_STATUS_GATE, "pin_on_two_nets");
    expect_netlist("<node ref=\"R201\"", "<node  ref=\"R201\"", CP_STATUS_OK,
                   NULL);
    CpError error;
    static const char header[] = "<export version=\"E\"></export>";
    check((bool)(!read_netlist(header, sizeof header - 1U, &error)
                 && cp_text_is(error.reason, "netlist_partial")), "netlist",
          "an empty document is partial");
    check(!read_netlist(netlist, 0U, &error), "netlist", "an empty file");
    check(!read_netlist(netlist, sizeof netlist / 2U, &error), "netlist",
          "a truncated file");
}

static void test_hierarchy(void)
{
    CpError error;
    make_project();
    check(cp_copy(context.parts[2].reference,
                  sizeof context.parts[2].reference, "R101"), "fixture", "R");
    check((bool)(!hierarchy(&error) && error.status == CP_STATUS_GATE
                 && cp_text_is(error.reason, "duplicate_reference")),
          "hierarchy", "two parts with one reference");
    make_project();
    check(cp_copy(context.parts[2].reference,
                  sizeof context.parts[2].reference, "R?"), "fixture", "R?");
    check((bool)(!hierarchy(&error)
                 && cp_text_is(error.reason, "unannotated_reference")),
          "hierarchy", "a part without a number");
    make_project();
    check(cp_copy(context.parts[3].library_id,
                  sizeof context.parts[3].library_id, "Device:R"),
          "fixture", "library");
    check((bool)(!hierarchy(&error)
                 && cp_text_is(error.reason, "duplicate_reference")),
          "hierarchy", "one reference with two library symbols");
}

/* Electrical rules report */

static bool read_report(const char *text, size_t length, CpError *error)
{
    make_project();
    return (bool)(hierarchy(error)
                  && cp_erc_read(text, length, VERSION, &snapshot, &erc_work,
                                 error));
}

static void expect_report(const char *from, const char *to, // NOLINT(bugprone-easily-swappable-parameters)
                          const char *reason)
{
    CpError error;
    const size_t length = replace(report, from, to);
    const bool good = read_report(changed, length, &error);
    if (reason == NULL) {
        check(good, "report accepts", to);
    } else {
        check((bool)(!good && error.status == CP_STATUS_TOOL
                     && !snapshot.has_findings
                     && cp_text_is(error.reason, reason)), reason, to);
    }
}

static void test_report_values(void)
{
    CpError error;
    check(read_report(report, sizeof report - 1U, &error), "report",
          error.reason);
    check((bool)(snapshot.has_findings && snapshot.finding_count == 2U
                 && snapshot.item_count == 1U && snapshot.ignored_count == 1U),
          "report", "counts");
    const CpSnapFinding *first = &snapshot.findings[0];
    check((bool)(cp_text_is(stored(first->rule), "pin_not_connected")
                 && cp_text_is(stored(first->severity), "error")
                 && cp_text_is(stored(first->sheet), ROOT SIDE_A)
                 && !first->excluded && snapshot.findings[1].excluded),
          "report", "finding");
    check((bool)(snapshot.items[0].x == 1270000
                 && snapshot.items[0].y == 508000), "report", "position");
}

static void test_report_refusals(void)
{
    static const char *const cases[][3] = {
        {"erc.v1.json", "erc.v2.json", "erc_schema"},
        {"\"mm\"", "\"in\"", "erc_schema"},
        {"\"10.0.8\"", "\"10.0.9\"", "erc_other_release"},
        {"\"source\":\"dual", "\"source\":\"other", "erc_other_source"},
        {"\"warning\",\"exclusion\"", "\"exclusion\"", "erc_partial"},
        {",\"exclusion\"]", "]", "erc_partial"},
        {",\"source\":\"dual.kicad_sch\"", "", "erc_partial"},
        {",{\"violations\":[],\"uuid_path\":\"" ROOT SIDE_B
         "\",\"path\":\"/B/\"}", "", "erc_partial"},
        {"\"uuid_path\":\"" ROOT SIDE_B "\"",
         "\"uuid_path\":\"" ROOT SIDE_A "\"", "erc_sheets_differ"},
        {"\"uuid_path\":\"" ROOT SIDE_B "\"", "\"uuid_path\":\"" ROOT "/x\"",
         "erc_sheets_differ"},
        {"\"type\":\"pin_not_connected\"", "\"kind\":\"pin_not_connected\"",
         "erc_malformed"},
        {"\"type\":\"pin_not_connected\"", "\"type\":\"\"", "erc_malformed"},
        {"\"severity\":\"error\"", "\"severity\":\"Fehler\"", "erc_malformed"},
        {"\"x\":1.27,", "", "erc_malformed"},
        {"\"x\":1.27,", "\"x\":\"1.27\",", "erc_malformed"},
        {"\"x\":1.27,", "\"x\":1e9,", "erc_malformed"},
        {"\"key\":\"four_way_junction\"", "\"id\":\"four_way_junction\"",
         "erc_malformed"},
        {"\"date\":\"2026\"", "\"source\":\"dual.kicad_sch\"",
         "erc_malformed"},
        {"\"kicad_version\"", "{", "erc_malformed"},
        {"\"violations\":[]}", "\"violations\":{}}", "erc_malformed"},
        {"\"excluded\":true", "\"excluded\":\"true\"", "erc_malformed"}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        expect_report(cases[i][0], cases[i][1], cases[i][2]);
    }
    CpError error;
    check(!read_report(report, sizeof report / 2U, &error), "report",
          "a truncated file");
    check(!read_report(report, 0U, &error), "report", "an empty file");
    check((bool)(!read_report("{}", 2U, &error)
                 && cp_text_is(error.reason, "erc_partial")), "report",
          "an empty object");
}

/* A KiCad in another language gives the same identities. */
static void test_report_language(void)
{
    expect_report("\"Pin not connected\"", "\"Pin nicht verbunden \xc3\xbc\"",
                  NULL);
    check(cp_text_is(stored(snapshot.findings[0].rule), "pin_not_connected"),
          "language", "the rule key is not translated");
    expect_report("\"description\":\"Four way\",", "", NULL);
    expect_report("\"date\":\"2026\"", "\"new_member\":{\"a\":[1,2]}", NULL);
}

static bool read_settings(const char *text, CpError *error)
{
    cp_error_clear(error);
    cp_snap_reset(&snapshot);
    return cp_erc_settings(text, strlen(text), &snapshot, &erc_work, error);
}

/* The defaults give no setting. Each other value gives one. */
static void test_settings(void)
{
    static const char *const defaults[] = {"{}", "{\"erc\":{}}",
        ("{\"erc\":{\"rule_severities\":{\"pin_to_pin\":\"warning\","
        "\"footprint_filter\":\"ignore\"},\"meta\":{\"a\":[1]}},"
        "\"schematic\":{\"connection_grid_size\":50}}"),
        "{\"schematic\":{\"bus_aliases\":{}}}", "{\"schematic\":{\"bus_aliases\":null}}",
        "{\"schematic\":{\"bus_aliases\":[1]}}"};
    static const struct {
        const char *text;
        const char *name;
        const char *value;
    } changes[] = {
        {"{\"erc\":{\"rule_severities\":{\"pin_to_pin\":\"ignore\"}}}",
         "rule_severities.pin_to_pin", "ignore"},
        {"{\"erc\":{\"rule_severities\":{\"new_rule\":\"error\"}}}",
         "rule_severities.new_rule", "error"},
        {"{\"schematic\":{\"connection_grid_size\":12.5}}",
         "connection_grid_size", "12.5"},
        {"{\"schematic\":{\"bus_aliases\":{\"A\":[\"B\"]}}}", "bus_aliases",
         "fnv1a64:b48c05546eacd081"},
        /* The order and the spaces of the file say nothing. */
        {"{\"schematic\":{\"bus_aliases\":{\"A\":[\"B\",\"C\"],\"D\":[]}}}",
         "bus_aliases", "fnv1a64:b990621108600797"},
        {"{\"schematic\":{\"bus_aliases\": { \"D\":[ ], \"A\":[\"C\", \"B\"] } }}",
         "bus_aliases", "fnv1a64:b990621108600797"},
        {"{\"schematic\":{\"bus_aliases\":{\"A\":[\"B\"],\"D\":[\"C\"]}}}",
         "bus_aliases", "fnv1a64:34b20b5ebff11362"},
        {"{\"schematic\":{\"bus_aliases\":{\"A\":[1],\"D\":2}}}",
         "bus_aliases", "fnv1a64:45d60b1d3311ecff"},
        /* Two aliases that exchange a member are another setting. */
        {"{\"schematic\":{\"bus_aliases\":{\"A\":[\"C\"],\"D\":[\"B\"]}}}",
         "bus_aliases", "fnv1a64:06fbc339494c05a2"}};
    static const char *const bad[] = {"", "[]", "{\"erc\":[]}",
        "{\"erc\":{},\"erc\":{}}", "{\"erc\":{\"pin_map\":[]}}",
        "{\"erc\":{\"pin_map\":[[0,0,0,0,0,0,1,0,0,0,0,3]]}}",
        "{\"erc\":{\"pin_map\":[[0,0,0,0,0,0,1,0,0,0,0,2,0]]}}",
        "{\"erc\":{\"rule_severities\":{\"pin_to_pin\":\"none\"}}}",
        "{\"erc\":{\"rule_severities\":{\"pin_to_pin\":0}}}",
        ("{\"erc\":{\"rule_severities\":{\"pin_to_pin\":\"warning\","
        "\"pin_to_pin\":\"ignore\"}}}"),
        "{\"schematic\":{\"connection_grid_size\":0}}",
        "{\"schematic\":{\"connection_grid_size\":\"50\"}}", "{\"erc\":{}"};
    CpError error;
    for (size_t i = 0U; i < sizeof defaults / sizeof defaults[0]; ++i) {
        check((bool)(read_settings(defaults[i], &error)
                     && snapshot.setting_count == 0U), "default settings",
              defaults[i]);
    }
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        const bool read = read_settings(changes[i].text, &error);
        check((bool)(read
                     && snapshot.setting_count == 1U
                     && cp_text_is(stored(snapshot.settings[0].name),
                                   changes[i].name)
                     && cp_text_is(stored(snapshot.settings[0].value),
                                   changes[i].value)), changes[i].name,
              stored(snapshot.settings[0].value));
    }
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check((bool)(!read_settings(bad[i], &error)
                     && error.status == CP_STATUS_INPUT
                     && cp_text_is(error.reason, "rule_settings_malformed")),
              "settings refused", bad[i]);
    }
}

static void test_positions(void)
{
    static const struct {
        const char *text;
        long long value;
    } good[] = {{"0", 0}, {"-0.0", 0}, {"1.27", 1270000},
        {"-2.5400", -2540000}, {"1e2", 100000000}, {"12.7e-1", 1270000},
        {"0.00005", 100}, {"0.00004", 0}, {"1.2699999999999999999", 1270000},
        {"1000000", 1000000000000}};
    static const char *const bad[] = {"", "-", "1.2.3", "1e", "1e+", "1e1234",
        "x", "1000001", "1e30", "99999999999999999999"};
    for (size_t i = 0U; i < sizeof good / sizeof good[0]; ++i) {
        int64_t value = 1;
        check((bool)(cp_erc_position(good[i].text, strlen(good[i].text),
                                     &value) && value == good[i].value),
              "position", good[i].text);
    }
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        int64_t value = 0;
        check(!cp_erc_position(bad[i], strlen(bad[i]), &value),
              "position refuses", bad[i]);
    }
}

int main(void)
{
    test_sort();
    test_xml();
    test_hierarchy();
    test_netlist_values();
    test_netlist_statements();
    test_netlist_refusals();
    test_report_values();
    test_report_refusals();
    test_report_language();
    test_settings();
    test_positions();
    if (failures > 0) {
        return 1;
    }
    return puts("KiCad reader tests passed") < 0 ? 1 : 0;
}
