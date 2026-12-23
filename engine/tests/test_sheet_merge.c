#include <stdio.h>
#include <string.h>
#include "../src/sheet_merge.h"
#include "../src/text.h"

/* The merge of three revisions of a sheet. Each case changes one base text and
 * gives the complete bytes of the result. */
enum { TEXT_CAP = 262144, RANDOM_RUNS = 400, PARTS = 14, KNOBS = 7 };

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMergeList list; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpMergeChoices choices; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char texts[4][TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char output[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpError error; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        (void)fprintf(stderr, "FAIL %s: %s\n", label, detail);
    }
}

#define SHEET_ID "10000000-0000-4000-8000-000000000001"
#define R1_ID "20000000-0000-4000-8000-000000000001"
#define R2_ID "20000000-0000-4000-8000-000000000002"
#define WIRE_ID "30000000-0000-4000-8000-000000000001"

#define R1_AT "\t\t(at 100 50 0)\n"
#define R1_VALUE "\t\t(property \"Value\" \"10k\"\n\t\t\t(at 102 51 0)\n\t\t)\n"
#define R1_MPN "\t\t(property \"MPN\" \"RC0603-10K\"\n\t\t\t(at 100 50 0)\n\t\t)\n"
#define R1_PIN "\t\t(pin \"1\"\n\t\t\t(uuid \"21000000-0000-4000-8000-000000000001\")\n\t\t)\n"
#define R2 "\t(symbol\n\t\t(lib_id \"Device:R\")\n\t\t(at 120 50 0)\n\t\t(unit 1)\n" \
    "\t\t(uuid \"" R2_ID "\")\n" \
    "\t\t(property \"Reference\" \"R2\"\n\t\t\t(at 122 49 0)\n\t\t)\n" \
    "\t\t(property \"Value\" \"4k7\"\n\t\t\t(at 122 51 0)\n\t\t)\n" \
    "\t\t(instances\n\t\t\t(project \"demo\"\n\t\t\t\t(path \"/" SHEET_ID "\"\n" \
    "\t\t\t\t\t(reference \"R2\")\n\t\t\t\t\t(unit 1)\n\t\t\t\t)\n\t\t\t)\n\t\t)\n\t)\n"
#define WIRE "\t(wire\n\t\t(pts\n\t\t\t(xy 100 50) (xy 120 50)\n\t\t)\n" \
    "\t\t(stroke\n\t\t\t(width 0)\n\t\t\t(type default)\n\t\t)\n" \
    "\t\t(uuid \"" WIRE_ID "\")\n\t)\n"
#define LABEL "\t(label \"OUT\"\n\t\t(at 110 50 0)\n" \
    "\t\t(uuid \"30000000-0000-4000-8000-000000000002\")\n\t)\n"
#define CHILD_PIN "\t\t(pin \"OUT\" output\n\t\t\t(at 200 60 0)\n" \
    "\t\t\t(uuid \"40000000-0000-4000-8000-000000000002\")\n\t\t)\n"
#define DEF_R "\t\t(symbol \"Device:R\"\n\t\t\t(pin_numbers\n\t\t\t\t(hide yes)\n\t\t\t)\n\t\t)\n"
#define DEF_C "\t\t(symbol \"Device:C\"\n\t\t\t(pin_names\n\t\t\t\t(offset 0.254)\n\t\t\t)\n\t\t)\n"
#define R3(lib) "\t(symbol\n\t\t(lib_id \"" lib "\")\n\t\t(at 140 50 0)\n" \
    "\t\t(uuid \"20000000-0000-4000-8000-000000000003\")\n\t)\n"

static const char base[] =
    "(kicad_sch\n\t(version 20250114)\n\t(generator \"copperline\")\n"
    "\t(generator_version \"10.0\")\n\t(uuid \"" SHEET_ID "\")\n"
    "\t(paper \"A4\")\n\t(title_block\n\t\t(title \"Demo\")\n"
    "\t\t(comment 1 \"One\")\n\t)\n\t(lib_symbols\n" DEF_R "\t)\n"
    WIRE LABEL
    "\t(symbol\n\t\t(lib_id \"Device:R\")\n" R1_AT "\t\t(unit 1)\n"
    "\t\t(in_bom yes)\n\t\t(dnp no)\n\t\t(future_statement \"\\\"x\\\"\" 1.50)\n"
    "\t\t(uuid \"" R1_ID "\")\n"
    "\t\t(property \"Reference\" \"R1\"\n\t\t\t(at 102 49 0)\n\t\t)\n"
    R1_VALUE
    "\t\t(property \"Footprint\" \"R:R_0603\"\n\t\t\t(at 100 50 0)\n\t\t)\n"
    R1_MPN
    "\t\t(property \"Note\" \"\xC2\xB5 a \\\\ b\"\n\t\t\t(at 100 50 0)\n\t\t)\n"
    R1_PIN
    "\t\t(instances\n\t\t\t(project \"demo\"\n\t\t\t\t(path \"/" SHEET_ID "\"\n"
    "\t\t\t\t\t(reference \"R1\")\n\t\t\t\t\t(unit 1)\n\t\t\t\t)\n\t\t\t)\n"
    "\t\t)\n\t)\n" R2
    "\t(symbol\n\t\t(lib_id \"power:GND\")\n\t\t(at 90 90 0)\n"
    "\t\t(uuid \"20000000-0000-4000-8000-000000000009\")\n"
    "\t\t(property \"Reference\" \"#PWR01\")\n"
    "\t\t(property \"Value\" \"GND\")\n\t)\n"
    "\t(sheet\n\t\t(at 180 50)\n\t\t(size 20 20)\n"
    "\t\t(uuid \"40000000-0000-4000-8000-000000000001\")\n"
    "\t\t(property \"Sheetname\" \"Child\")\n"
    "\t\t(property \"Sheetfile\" \"child.kicad_sch\")\n" CHILD_PIN "\t)\n"
    "\t(future_object 7   \"keep\"\n"
    "\t\t(uuid \"50000000-0000-4000-8000-000000000001\"))\n"
    "\t(embedded_fonts no)\n)\n";

typedef struct {
    const char *from;
    const char *to;
} Edit;

/* Replace the first copy of each text. */
static void apply(char *out, const char *text, const Edit edits[2],
                  const char *label)
{
    static char copy[TEXT_CAP];
    (void)snprintf(out, TEXT_CAP, "%s", text);
    for (size_t i = 0U; i < 2U; ++i) {
        if (edits[i].from == NULL) {
            continue;
        }
        char *at = strstr(out, edits[i].from);
        check((bool)(at != NULL), label, "edit");
        if (at == NULL) {
            return;
        }
        (void)snprintf(copy, sizeof copy, "%s", &at[strlen(edits[i].from)]);
        (void)snprintf(at, (size_t)TEXT_CAP - (size_t)(at - out), "%s%s",
                       edits[i].to, copy);
    }
}

static bool merge(const char *baseline, const char *current,
                  const char *proposed, CpMergeChoices *decided)
{
    const CpMergeText b = {baseline, strlen(baseline)};
    const CpMergeText c = {current, strlen(current)};
    const CpMergeText p = {proposed, strlen(proposed)};
    size_t length = 0U;
    list.count = 0U;
    list.omitted = 0U;
    cp_error_clear(&error);
    if (!cp_sheet_merge("root.kicad_sch", &b, &c, &p, decided,
                        cp_merge_work(), &list, output, sizeof output - 1U,
                        &length, &error)) {
        output[0] = '\0';
        return false;
    }
    output[length] = '\0';
    return true;
}

typedef struct {
    const char *name;
    Edit current[2];
    Edit proposed[2];
    /* The result is the base text with these changes. */
    Edit result[2];
    CpMergeDecision decision;
    size_t count;
    CpMergeSource source;
    CpMergeClass class_of;
    CpMergeAction action;
    const char *attribute;
    bool decide;
    bool kept;
} Case;

#define NONE {{NULL, NULL}, {NULL, NULL}}
#define ONE(from, to) {{from, to}, {NULL, NULL}}
#define VALUE(to) ONE("\"10k\"", to)
#define MOVE(to) ONE(R1_AT, to)
#define TAIL "\t(embedded_fonts no)\n"

static const Case cases[] = {
    {"nothing", NONE, NONE, NONE, CP_MERGE_UNDECIDED, 0U, CP_MERGE_CURRENT,
     CP_MERGE_OTHER, CP_MERGE_CHANGED, "", false, false},
    {"value of the proposal", NONE, VALUE("\"22k\""), VALUE("\"22k\""),
     CP_MERGE_UNDECIDED, 1U, CP_MERGE_PROPOSED, CP_MERGE_VALUE,
     CP_MERGE_CHANGED, "Value", false, false},
    {"keep the value", NONE, VALUE("\"22k\""), NONE, CP_MERGE_KEEP, 1U,
     CP_MERGE_PROPOSED, CP_MERGE_VALUE, CP_MERGE_CHANGED, "Value", false,
     false},
    {"value of the person", VALUE("\"33k\""), NONE, VALUE("\"33k\""),
     CP_MERGE_UNDECIDED, 1U, CP_MERGE_CURRENT, CP_MERGE_VALUE,
     CP_MERGE_CHANGED, "Value", true, false},
    {"take back the value", VALUE("\"33k\""), NONE, NONE, CP_MERGE_TAKE, 1U,
     CP_MERGE_CURRENT, CP_MERGE_VALUE, CP_MERGE_CHANGED, "Value", true, false},
    {"equal values", VALUE("\"22k\""), VALUE("\"22k\""), VALUE("\"22k\""),
     CP_MERGE_UNDECIDED, 1U, CP_MERGE_AGREED, CP_MERGE_VALUE,
     CP_MERGE_CHANGED, "Value", false, false},
    {"value conflict", VALUE("\"33k\""), VALUE("\"22k\""), VALUE("\"33k\""),
     CP_MERGE_UNDECIDED, 1U, CP_MERGE_CONFLICT, CP_MERGE_VALUE,
     CP_MERGE_CHANGED, "Value", true, false},
    {"value conflict, take", VALUE("\"33k\""), VALUE("\"22k\""),
     VALUE("\"22k\""), CP_MERGE_TAKE, 1U, CP_MERGE_CONFLICT, CP_MERGE_VALUE,
     CP_MERGE_CHANGED, "Value", true, false},
    {"position of the person", MOVE("\t\t(at 105 55 90)\n"), NONE,
     MOVE("\t\t(at 105 55 90)\n"), CP_MERGE_UNDECIDED, 1U, CP_MERGE_CURRENT,
     CP_MERGE_GEOMETRY, CP_MERGE_CHANGED, "at", false, false},
    {"position of both", MOVE("\t\t(at 105 55 90)\n"),
     MOVE("\t\t(at 1 2 0)\n"), MOVE("\t\t(at 105 55 90)\n"),
     CP_MERGE_UNDECIDED, 1U, CP_MERGE_CURRENT, CP_MERGE_GEOMETRY,
     CP_MERGE_CHANGED, "at", false, true},
    {"position of a locked symbol",
     MOVE("\t\t(at 100 50 0)\n\t\t(locked yes)\n"), MOVE("\t\t(at 1 2 0)\n"),
     MOVE("\t\t(at 100 50 0)\n\t\t(locked yes)\n"), CP_MERGE_UNDECIDED, 2U,
     CP_MERGE_CONFLICT, CP_MERGE_GEOMETRY, CP_MERGE_CHANGED, "at", true,
     false},
    {"form of a number", MOVE("\t\t(at 100.0000 50.0 0)\n"), NONE,
     MOVE("\t\t(at 100.0000 50.0 0)\n"), CP_MERGE_UNDECIDED, 0U,
     CP_MERGE_CURRENT, CP_MERGE_OTHER, CP_MERGE_CHANGED, "", false, false},
    {"explicit default", ONE("\t\t(in_bom yes)\n", ""), NONE,
     ONE("\t\t(in_bom yes)\n", ""), CP_MERGE_UNDECIDED, 0U, CP_MERGE_CURRENT,
     CP_MERGE_OTHER, CP_MERGE_CHANGED, "", false, false},
    {"new reference",
     {{"\"Reference\" \"R1\"", "\"Reference\" \"R7\""},
      {"(reference \"R1\")", "(reference \"R7\")"}}, NONE,
     {{"\"Reference\" \"R1\"", "\"Reference\" \"R7\""},
      {"(reference \"R1\")", "(reference \"R7\")"}}, CP_MERGE_UNDECIDED, 1U,
     CP_MERGE_CURRENT, CP_MERGE_REFERENCE, CP_MERGE_CHANGED, "reference",
     false, false},
    {"reference conflict", ONE("(reference \"R1\")", "(reference \"R7\")"),
     ONE("(reference \"R1\")", "(reference \"R8\")"),
     ONE("(reference \"R1\")", "(reference \"R7\")"), CP_MERGE_UNDECIDED, 1U,
     CP_MERGE_CONFLICT, CP_MERGE_REFERENCE, CP_MERGE_CHANGED, "reference",
     true, false},
    {"field of another instance", ONE("\"Reference\" \"R1\"",
     "\"Reference\" \"R9\""), NONE, ONE("\"Reference\" \"R1\"",
     "\"Reference\" \"R9\""), CP_MERGE_UNDECIDED, 0U, CP_MERGE_CURRENT,
     CP_MERGE_OTHER, CP_MERGE_CHANGED, "", false, false},
    {"part number of the person", ONE("RC0603-10K", "OTHER"), NONE,
     ONE("RC0603-10K", "OTHER"), CP_MERGE_UNDECIDED, 1U, CP_MERGE_CURRENT,
     CP_MERGE_PART_NUMBER, CP_MERGE_CHANGED, "MPN", true, false},
    {"part number removed by the person", ONE(R1_MPN, ""), NONE,
     ONE(R1_MPN, ""), CP_MERGE_UNDECIDED, 1U, CP_MERGE_CURRENT,
     CP_MERGE_PART_NUMBER, CP_MERGE_REMOVED, "MPN", true, false},
    {"part number put back", ONE(R1_MPN, ""), NONE, NONE, CP_MERGE_TAKE, 1U,
     CP_MERGE_CURRENT, CP_MERGE_PART_NUMBER, CP_MERGE_REMOVED, "MPN", true,
     false},
    {"part number removed by the proposal", NONE, ONE(R1_MPN, ""),
     ONE(R1_MPN, ""), CP_MERGE_UNDECIDED, 1U, CP_MERGE_PROPOSED,
     CP_MERGE_PART_NUMBER, CP_MERGE_REMOVED, "MPN", false, false},
    {"new field of the proposal", NONE,
     ONE(R1_MPN, R1_MPN "\t\t(property \"Tolerance\" \"1%\"\n\t\t)\n"),
     ONE(R1_MPN, R1_MPN "\t\t(property \"Tolerance\" \"1%\"\n\t\t)\n"),
     CP_MERGE_UNDECIDED, 1U, CP_MERGE_PROPOSED, CP_MERGE_FIELD,
     CP_MERGE_ADDED, "Tolerance", false, false},
    {"empty field", ONE(R1_MPN, R1_MPN "\t\t(property \"Datasheet\" \"\")\n"),
     NONE, ONE(R1_MPN, R1_MPN "\t\t(property \"Datasheet\" \"\")\n"),
     CP_MERGE_UNDECIDED, 0U, CP_MERGE_CURRENT, CP_MERGE_OTHER,
     CP_MERGE_CHANGED, "", false, false},
    {"not fitted", ONE("(dnp no)", "(dnp yes)"), NONE,
     ONE("(dnp no)", "(dnp yes)"), CP_MERGE_UNDECIDED, 1U, CP_MERGE_CURRENT,
     CP_MERGE_FITTED, CP_MERGE_ADDED, "dnp", true, false},
    {"not in the list", NONE, ONE("(in_bom yes)", "(in_bom no)"),
     ONE("(in_bom yes)", "(in_bom no)"), CP_MERGE_UNDECIDED, 1U,
     CP_MERGE_PROPOSED, CP_MERGE_USE, CP_MERGE_ADDED, "in_bom", false, false},
    {"alternate pin", NONE, ONE("(pin \"1\"\n", "(pin \"1\"\n\t\t\t(alternate \"X\")\n"),
     ONE("(pin \"1\"\n", "(pin \"1\"\n\t\t\t(alternate \"X\")\n"),
     CP_MERGE_UNDECIDED, 1U, CP_MERGE_PROPOSED, CP_MERGE_SYMBOL,
     CP_MERGE_ADDED, "pin 1.alternate", false, false},
    {"value of a power symbol", ONE("\"GND\"", "\"AGND\""), NONE,
     ONE("\"GND\"", "\"AGND\""), CP_MERGE_UNDECIDED, 1U, CP_MERGE_CURRENT,
     CP_MERGE_WIRING, CP_MERGE_CHANGED, "Value", false, false},
    {"symbol removed by the person", ONE(R2, ""), NONE, ONE(R2, ""),
     CP_MERGE_UNDECIDED, 1U, CP_MERGE_CURRENT, CP_MERGE_SYMBOL,
     CP_MERGE_REMOVED, "", true, false},
    {"symbol removed and changed", ONE(R2, ""), ONE("\"4k7\"", "\"5k1\""),
     ONE(R2, ""), CP_MERGE_UNDECIDED, 1U, CP_MERGE_CONFLICT, CP_MERGE_SYMBOL,
     CP_MERGE_REMOVED, "", true, false},
    {"symbol removed by the proposal", NONE, ONE(R2, ""), ONE(R2, ""),
     CP_MERGE_UNDECIDED, 1U, CP_MERGE_PROPOSED, CP_MERGE_SYMBOL,
     CP_MERGE_REMOVED, "", false, false},
    {"symbol moved and removed", ONE("(at 120 50 0)", "(at 1 1 0)"),
     ONE(R2, ""), ONE(R2, ""), CP_MERGE_UNDECIDED, 1U, CP_MERGE_PROPOSED,
     CP_MERGE_SYMBOL, CP_MERGE_REMOVED, "", false, false},
    {"symbol changed and removed", ONE("\"4k7\"", "\"5k1\""), ONE(R2, ""),
     ONE("\"4k7\"", "\"5k1\""), CP_MERGE_UNDECIDED, 1U, CP_MERGE_CONFLICT,
     CP_MERGE_SYMBOL, CP_MERGE_CHANGED, "", true, false},
    {"symbol changed and removed, take", ONE("\"4k7\"", "\"5k1\""),
     ONE(R2, ""), ONE(R2, ""), CP_MERGE_TAKE, 1U, CP_MERGE_CONFLICT,
     CP_MERGE_SYMBOL, CP_MERGE_CHANGED, "", true, false},
    {"symbol of the person", ONE(R2, R2 R3("Device:R")), NONE,
     ONE(R2, R2 R3("Device:R")), CP_MERGE_UNDECIDED, 1U, CP_MERGE_CURRENT,
     CP_MERGE_SYMBOL, CP_MERGE_ADDED, "", true, false},
    {"symbol of the proposal", NONE,
     {{R2, R3("Device:C") R2}, {DEF_R, DEF_C DEF_R}},
     {{"\t(sheet\n", R3("Device:C") "\t(sheet\n"}, {DEF_R, DEF_R DEF_C}},
     CP_MERGE_UNDECIDED, 2U, CP_MERGE_PROPOSED, CP_MERGE_SYMBOL,
     CP_MERGE_ADDED, "", false, false},
    {"definition of the person", ONE("(hide yes)", "(hide no)"), NONE,
     ONE("(hide yes)", "(hide no)"), CP_MERGE_UNDECIDED, 1U, CP_MERGE_CURRENT,
     CP_MERGE_DEFINITION, CP_MERGE_CHANGED, "", true, false},
    {"definition that a symbol uses", ONE(R2, R2 R3("Device:R")),
     ONE(DEF_R, ""), ONE(R2, R2 R3("Device:R")), CP_MERGE_UNDECIDED, 2U,
     CP_MERGE_CURRENT, CP_MERGE_SYMBOL, CP_MERGE_ADDED, "", true, false},
    {"kind of a label", ONE("(label \"OUT\"", "(global_label \"OUT\""), NONE,
     ONE("(label \"OUT\"", "(global_label \"OUT\""), CP_MERGE_UNDECIDED, 1U,
     CP_MERGE_CURRENT, CP_MERGE_WIRING, CP_MERGE_CHANGED, "", false, false},
    {"kind of a label, take",
     ONE("(label \"OUT\"", "(global_label \"OUT\""), NONE, NONE, CP_MERGE_TAKE,
     1U, CP_MERGE_CURRENT, CP_MERGE_WIRING, CP_MERGE_CHANGED, "", false,
     false},
    {"kind and text of a label", ONE("(label \"OUT\"", "(global_label \"OUT\""),
     ONE("(label \"OUT\"", "(label \"IN\""),
     ONE("(label \"OUT\"", "(label \"IN\""), CP_MERGE_TAKE, 1U,
     CP_MERGE_CONFLICT, CP_MERGE_WIRING, CP_MERGE_CHANGED, "", true, false},
    {"wire of the person", ONE("(xy 120 50)", "(xy 120 60)"), NONE,
     ONE("(xy 120 50)", "(xy 120 60)"), CP_MERGE_UNDECIDED, 1U,
     CP_MERGE_CURRENT, CP_MERGE_WIRING, CP_MERGE_CHANGED, "pts", false,
     false},
    {"label", ONE("label \"OUT\"", "label \"A\""),
     ONE("label \"OUT\"", "label \"B\""), ONE("label \"OUT\"", "label \"A\""),
     CP_MERGE_UNDECIDED, 1U, CP_MERGE_CONFLICT, CP_MERGE_WIRING,
     CP_MERGE_CHANGED, "label", true, false},
    {"sheet pin", NONE, ONE(CHILD_PIN, ""), ONE(CHILD_PIN, ""),
     CP_MERGE_UNDECIDED, 1U, CP_MERGE_PROPOSED, CP_MERGE_WIRING,
     CP_MERGE_REMOVED, "pin", false, false},
    {"name of a sheet pin", NONE, ONE("(pin \"OUT\" output", "(pin \"IN\" input"),
     ONE("(pin \"OUT\" output", "(pin \"IN\" input"), CP_MERGE_UNDECIDED, 1U,
     CP_MERGE_PROPOSED, CP_MERGE_WIRING, CP_MERGE_CHANGED, "pin", false,
     false},
    {"file of a sheet", ONE("child.kicad_sch", "other.kicad_sch"), NONE,
     ONE("child.kicad_sch", "other.kicad_sch"), CP_MERGE_UNDECIDED, 1U,
     CP_MERGE_CURRENT, CP_MERGE_SHEET, CP_MERGE_CHANGED, "Sheetfile", true,
     false},
    {"title", ONE("\"Demo\"", "\"Mine\""), ONE("\"One\"", "\"Two\""),
     {{"\"Demo\"", "\"Mine\""}, {"\"One\"", "\"Two\""}}, CP_MERGE_UNDECIDED,
     2U, CP_MERGE_CURRENT, CP_MERGE_NOTE, CP_MERGE_CHANGED, "title", false,
     false},
    {"unknown statement", ONE("1.50)", "2.50)"), VALUE("\"22k\""),
     {{"1.50)", "2.50)"}, {"\"10k\"", "\"22k\""}}, CP_MERGE_UNDECIDED, 2U,
     CP_MERGE_CURRENT, CP_MERGE_OTHER, CP_MERGE_CHANGED, "future_statement",
     false, false}};

static void test_case(const Case *test)
{
    apply(texts[1], base, test->current, test->name);
    apply(texts[2], base, test->proposed, test->name);
    apply(texts[3], base, test->result, test->name);
    check(merge(base, texts[1], texts[2], NULL), test->name, error.reason);
    check((bool)(list.count == test->count), test->name, "count");
    const CpMergeItem *item = &list.items[0];
    if (list.count > 0U && test->count > 0U) {
        check((bool)(item->source == test->source), test->name,
              cp_merge_source_name(item->source));
        check((bool)(item->class_of == test->class_of), test->name,
              cp_merge_class_name(item->class_of));
        check((bool)(item->action == test->action), test->name, "action");
        check(cp_text_is(item->attribute, test->attribute), test->name,
              item->attribute);
        check((bool)(cp_merge_needs_decision(item) == test->decide),
              test->name, "decision");
        check((bool)(item->position_kept == test->kept), test->name, "kept");
    }
    if (test->decision != CP_MERGE_UNDECIDED) {
        choices.count = 1U;
        choices.items[0].decision = test->decision;
        choices.items[0].used = false;
        (void)cp_copy(choices.items[0].id, sizeof choices.items[0].id,
                      item->id);
        check(merge(base, texts[1], texts[2], &choices), test->name,
              error.reason);
        check(choices.items[0].used, test->name, "used");
    }
    check((bool)(strcmp(output, texts[3]) == 0), test->name, output);
    /* The result with the same proposal has no other change. */
    check(merge(texts[2], output, texts[2], NULL), test->name, "again");
}

/* The text with CRLF line ends. */
static void with_returns(char *out, const char *text)
{
    size_t used = 0U;
    for (size_t i = 0U; text[i] != '\0' && used + 3U < (size_t)TEXT_CAP; ++i) {
        if (text[i] == '\n') {
            out[used++] = '\r';
        }
        out[used++] = text[i];
    }
    out[used] = '\0';
}

static void test_line_ends(void)
{
    static const Edit proposed[2] = {{"\t(sheet\n", R3("Device:R") "\t(sheet\n"},
                                     {"\"10k\"", "\"22k\""}};
    apply(texts[0], base, proposed, "line ends");
    with_returns(texts[1], base);
    with_returns(texts[2], texts[0]);
    check(merge(base, texts[1], texts[0], NULL), "line ends", error.reason);
    check((bool)(strcmp(output, texts[2]) == 0), "line ends", "CRLF");
    check(merge(texts[1], base, texts[2], NULL), "line ends", error.reason);
    check((bool)(strcmp(output, texts[0]) == 0), "line ends", "LF");
}

/* Both sides added the file, so each difference needs a decision. */
static void test_new_file(void)
{
    static const Edit current[2] = {{"\"10k\"", "\"33k\""}, {R2, ""}};
    static const Edit proposed[2] = {{R1_AT, "\t\t(at 1 2 0)\n"}, {LABEL, ""}};
    apply(texts[1], base, current, "new file");
    apply(texts[2], base, proposed, "new file");
    check(merge("", texts[1], texts[2], NULL), "new file", error.reason);
    check((bool)(strcmp(output, texts[1]) == 0), "new file", "text");
    size_t conflicts = 0U;
    for (size_t i = 0U; i < list.count; ++i) {
        if (list.items[i].source != CP_MERGE_AGREED) {
            check(cp_merge_needs_decision(&list.items[i]), "new file",
                  list.items[i].attribute);
            conflicts++;
        }
    }
    check((bool)(conflicts == 4U), "new file", "count");
}

/* KiCad gives a UUID to each object without one. */
static void test_new_uuids(void)
{
    static const Edit without[2] = {
        {"\t\t(uuid \"" WIRE_ID "\")\n", ""},
        {"\t\t\t(uuid \"21000000-0000-4000-8000-000000000001\")\n", ""}};
    static const Edit changed[2] = {{"\"10k\"", "\"22k\""}, {NULL, NULL}};
    apply(texts[1], base, without, "UUID");
    apply(texts[2], texts[1], changed, "UUID");
    apply(texts[3], base, changed, "UUID");
    check(merge(texts[1], base, texts[2], NULL), "UUID", error.reason);
    check((bool)(list.count == 1U), "UUID", "count");
    check((bool)(strcmp(output, texts[3]) == 0), "UUID", "text");
}

/* A group of positions is one item, and one decision is for all of them. */
static void test_positions(void)
{
    static const Edit both[2] = {{R1_AT, "\t\t(at 1 2 0)\n"},
                                 {"(at 102 51 0)", "(at 3 4 0)"}};
    apply(texts[1], base, both, "positions");
    check(merge(base, texts[1], base, NULL), "positions", error.reason);
    check((bool)(list.count == 1U), "positions", "count");
    choices.count = 1U;
    choices.items[0].decision = CP_MERGE_TAKE;
    (void)cp_copy(choices.items[0].id, sizeof choices.items[0].id,
                  list.items[0].id);
    check(merge(base, texts[1], base, &choices), "positions", error.reason);
    check((bool)(strcmp(output, base) == 0), "positions", "text");
}

/* The person removed a symbol and its definition. A taken symbol needs the
 * definition, although nobody decided about it. */
static void test_definition(void)
{
    static const Edit both[2] = {{"\t(sheet\n", R3("Device:C") "\t(sheet\n"},
                                 {DEF_R, DEF_R DEF_C}};
    apply(texts[0], base, both, "definition");
    check(merge(texts[0], base, texts[0], NULL), "definition", error.reason);
    check((bool)(strcmp(output, base) == 0 && list.count == 2U), "definition",
          "keep");
    choices.count = 1U;
    choices.items[0].decision = CP_MERGE_TAKE;
    (void)cp_copy(choices.items[0].id, sizeof choices.items[0].id,
                  list.items[0].id);
    check(merge(texts[0], base, texts[0], &choices), "definition",
          error.reason);
    check((bool)(strcmp(output, texts[0]) == 0), "definition", output);
    check((bool)(list.items[1].overruled
                 && !cp_merge_needs_decision(&list.items[1])), "definition",
          "overruled");
}

/* Variants of one instance, in the form of KiCad 10.0.8. They have only what is
 * different from the symbol. */
#define UNIT "(reference \"R1\")\n\t\t\t\t\t(unit 1)\n"
#define VARIANT(name, text) "\t\t\t\t\t(variant\n\t\t\t\t\t\t(name \"" name \
    "\")\n\t\t\t\t\t\t" text "\n\t\t\t\t\t)\n"
#define VARIANT_FIELD(name, value) "(field\n\t\t\t\t\t\t\t(name \"" name \
    "\")\n\t\t\t\t\t\t\t(value \"" value "\")\n\t\t\t\t\t\t)"

typedef struct {
    const char *name;
    const char *baseline;
    const char *current;
    const char *proposed;
    const char *result;
    const char *attribute;
    size_t count;
    CpMergeSource source;
    bool decide;
} VariantCase;

static const VariantCase variants[] = {
    {"not fitted", "", VARIANT("Low", "(dnp yes)"), "",
     VARIANT("Low", "(dnp yes)"), "variant Low", 1U, CP_MERGE_CURRENT, true},
    {"fitted only here", VARIANT("Low", VARIANT_FIELD("Note", "a")),
     VARIANT("Low", "(dnp no)\n" VARIANT_FIELD("Note", "a")),
     VARIANT("Low", VARIANT_FIELD("Note", "a")),
     VARIANT("Low", "(dnp no)\n" VARIANT_FIELD("Note", "a")), "variant Low",
     1U, CP_MERGE_CURRENT, true},
    {"fitted again", VARIANT("Low", "(dnp yes)" VARIANT_FIELD("Note", "a")),
     VARIANT("Low", VARIANT_FIELD("Note", "a")),
     VARIANT("Low", "(dnp yes)" VARIANT_FIELD("Note", "a")),
     VARIANT("Low", VARIANT_FIELD("Note", "a")), "variant Low", 1U,
     CP_MERGE_CURRENT, true},
    {"not in the list", "", VARIANT("Low", "(in_bom no)"), "",
     VARIANT("Low", "(in_bom no)"), "variant Low", 1U, CP_MERGE_CURRENT, true},
    {"not in the simulation", "", VARIANT("Low", "(exclude_from_sim yes)"), "",
     VARIANT("Low", "(exclude_from_sim yes)"), "variant Low", 1U,
     CP_MERGE_CURRENT, true},
    {"no position file", "", VARIANT("Low", "(in_pos_files no)"), "",
     VARIANT("Low", "(in_pos_files no)"), "variant Low", 1U, CP_MERGE_CURRENT,
     true},
    {"value", "", VARIANT("Low", VARIANT_FIELD("Value", "22k")), "",
     VARIANT("Low", VARIANT_FIELD("Value", "22k")), "variant Low", 1U,
     CP_MERGE_CURRENT, true},
    {"note", "", VARIANT("Low", VARIANT_FIELD("Note", "a")), "",
     VARIANT("Low", VARIANT_FIELD("Note", "a")), "variant Low", 1U,
     CP_MERGE_CURRENT, false},
    {"other order", VARIANT("A", "(dnp yes)") VARIANT("B", "(in_bom no)"),
     VARIANT("B", "(in_bom no)") VARIANT("A", "(dnp yes)"),
     VARIANT("A", "(dnp yes)") VARIANT("B", "(on_board no)"),
     VARIANT("B", "(on_board no)") VARIANT("A", "(dnp yes)"), "variant B", 1U,
     CP_MERGE_PROPOSED, false},
    {"new first variant", VARIANT("B", "(in_bom no)"),
     VARIANT("A", "(dnp yes)") VARIANT("B", "(in_bom no)"),
     VARIANT("B", "(on_board no)"),
     VARIANT("A", "(dnp yes)") VARIANT("B", "(on_board no)"), "variant A", 2U,
     CP_MERGE_CURRENT, true},
    {"conflict", VARIANT("A", "(dnp yes)"), VARIANT("A", "(in_bom no)"),
     VARIANT("A", "(on_board no)"), VARIANT("A", "(in_bom no)"), "variant A",
     1U, CP_MERGE_CONFLICT, true}};

static void put_variant(char *out, const char *text, const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    static char unit[4096];
    const Edit edits[2] = {{UNIT, unit}, {NULL, NULL}};
    (void)snprintf(unit, sizeof unit, "%s%s", UNIT, text);
    apply(out, base, edits, name);
}

static void test_variants(void)
{
    for (size_t i = 0U; i < sizeof variants / sizeof variants[0]; ++i) {
        const VariantCase *test = &variants[i];
        static char expected[TEXT_CAP];
        put_variant(texts[0], test->baseline, test->name);
        put_variant(texts[1], test->current, test->name);
        put_variant(texts[2], test->proposed, test->name);
        put_variant(expected, test->result, test->name);
        check(merge(texts[0], texts[1], texts[2], NULL), "variant",
              error.reason);
        check((bool)(list.count == test->count
                     && list.items[0].source == test->source
                     && cp_text_is(list.items[0].attribute, test->attribute)
                     && cp_merge_needs_decision(&list.items[0])
                         == test->decide), "variant", test->name);
        check((bool)(strcmp(output, expected) == 0), "variant", output);
    }
}

/* A person decides from the texts of an item, so a difference at each place of
 * a text of each length must be in them. */
static void test_long_texts(void)
{
    static const char *const ends[3] = {"5 V", "6 V", "7 V"};
    static char note[3][4096];
    static const size_t places[] = {0U, 100U, 500U, 507U, 600U, 2000U};
    enum { PLACES = sizeof places / sizeof places[0], REST = 900 };
    for (size_t i = 0U; i < 2U * (size_t)PLACES; ++i) {
        const size_t place = places[i / 2U];
        for (size_t k = 0U; k < 3U; ++k) {
            const Edit edits[2] = {{TAIL, note[k]}, {NULL, NULL}};
            char fill[2100];
            char rest[REST + 1];
            memset(fill, 'x', sizeof fill);
            memset(rest, 'y', sizeof rest);
            fill[place] = '\0';
            rest[i % 2U == 0U ? 0 : REST] = '\0';
            (void)snprintf(note[k], sizeof note[k], "\t(text \"%s\xC2\xB5%s%s\""
                "\n\t\t(uuid \"60000000-0000-4000-8000-000000000001\")\n\t)\n"
                TAIL, fill, ends[k], rest);
            apply(texts[k], base, edits, "long text");
        }
        check(merge(texts[0], texts[1], texts[2], NULL), "long text",
              error.reason);
        const CpMergeItem *item = &list.items[0];
        check((bool)(list.count == 1U && strstr(item->baseline, ends[0]) != NULL
                     && strstr(item->current, ends[1]) != NULL
                     && strstr(item->proposed, ends[2]) != NULL),
              "long text", item->current);
        const bool more = (bool)(i % 2U != 0U);
        const bool cut = (bool)(place > 500U || (place == 500U && more));
        check((bool)((strncmp(item->current, "...", 3U) == 0) == cut
                     && (strcmp(&item->current[strlen(item->current) - 3U],
                                "...") == 0) == more),
              "long text", "the mark of a cut text");
    }
}

typedef struct {
    const char *name;
    Edit edit;
    const char *reason;
} Refusal;

static const Refusal refusals[] = {
    {"no end", {"\t(embedded_fonts no)\n)", ""}, "malformed_sheet"},
    {"other root", {"(kicad_sch", "(kicad_pcb"}, "malformed_sheet"},
    {"words after a group", {"\t\t(unit 1)\n", "\t\t(unit 1) x\n"},
     "malformed_sheet"},
    {"list as a keyword", {"\t\t(unit 1)\n", "\t\t((unit 1))\n"},
     "malformed_sheet"},
    {"two libraries", {"\t(lib_symbols\n", "\t(lib_symbols)\n\t(lib_symbols\n"},
     "malformed_sheet"},
    {"two UUIDs in one object", {"\t\t(unit 1)\n",
     "\t\t(uuid \"20000000-0000-4000-8000-000000000077\")\n"},
     "malformed_sheet"},
    {"two lists of instances", {"\t\t(unit 1)\n", "\t\t(instances)\n"},
     "malformed_sheet"},
    {"one UUID for two objects", {R2_ID, R1_ID}, "ambiguous_identity"},
    {"one UUID for two kinds", {WIRE_ID, R1_ID}, "ambiguous_identity"},
    {"one name for two definitions", {DEF_R, DEF_R DEF_R},
     "ambiguous_identity"},
    {"two title blocks", {"\t(paper \"A4\")\n",
     "\t(paper \"A4\")\n\t(title_block)\n"}, "ambiguous_identity"},
    {"other sheet", {SHEET_ID, "10000000-0000-4000-8000-000000000009"},
     "other_sheet"},
    {"other format", {"20250114", "20260101"}, "other_format"}};

static void test_refusals(void)
{
    static char many[TEXT_CAP];
    for (size_t i = 0U; i < sizeof refusals / sizeof refusals[0]; ++i) {
        const Refusal *test = &refusals[i];
        const Edit edits[2] = {test->edit, {NULL, NULL}};
        apply(texts[1], base, edits, test->name);
        check((bool)!merge(base, texts[1], base, NULL), test->name, "current");
        check(cp_text_is(error.reason, test->reason), test->name,
              error.reason);
        check((bool)!merge(base, base, texts[1], NULL), test->name,
              "proposed");
        check(cp_text_is(error.reason, test->reason), test->name,
              error.reason);
    }
    /* One symbol with too many statements. */
    size_t used = (size_t)snprintf(many, sizeof many,
        "(kicad_sch (version 1) (lib_symbols) (symbol");
    for (size_t i = 0U; i <= (size_t)CP_MERGE_OBJECT_ATTRIBUTES; ++i) {
        used += (size_t)snprintf(&many[used], sizeof many - used, " (a%zu)",
                                 i);
    }
    (void)snprintf(&many[used], sizeof many - used, "))");
    check((bool)!merge(many, many, many, NULL), "limit", "statements");
    check(cp_text_is(error.reason, "limit_exceeded"), "limit", error.reason);
}

/* Random edits. A sheet is a table of numbers: 0 is the baseline. */

typedef struct {
    unsigned knob[PARTS][KNOBS];
    /* The form in which another program writes the same statements. */
    bool resaved;
} Model;

enum { HAS_PART = 0, HAS_FIELD = 6 };

static unsigned next_random(void)
{
    static unsigned state = 20260717U;
    state = state * 1664525U + 1013904223U;
    return state >> 8U;
}

static size_t add(char *out, size_t used, const char *text)
{
    const size_t length = strlen(text);
    if (used + length < (size_t)TEXT_CAP) {
        (void)memcpy(&out[used], text, length + 1U);
    }
    return used + length;
}

static size_t render_part(char *out, size_t used, const Model *m, size_t part)
{
    char text[1024];
    const unsigned *k = m->knob[part];
    (void)snprintf(text, sizeof text,
        "\t(symbol\n\t\t(lib_id \"Device:R\")\n\t\t(at %zu%s %u 0)\n%s"
        "\t\t(dnp %s)\n\t\t(uuid \"60000000-0000-4000-8000-%012zu\")\n"
        "\t\t(property \"Reference\" \"R%zu\"\n\t\t)\n"
        "\t\t(property \"Value\" \"%uk\"\n\t\t\t(at %u 1 0)\n\t\t)\n",
        part, m->resaved ? ".00" : "", k[1], m->resaved
            ? "\t\t(exclude_from_sim no)\n\t\t(in_bom yes)\n" : "",
        k[2] % 2U == 0U ? "no" : "yes", part, part, k[3], k[4]);
    used = add(out, used, text);
    if (k[HAS_FIELD] != 0U) {
        (void)snprintf(text, sizeof text,
            "\t\t(property \"Extra\" \"%u\"\n\t\t)\n", k[HAS_FIELD]);
        used = add(out, used, text);
    }
    (void)snprintf(text, sizeof text,
        "\t\t(instances\n\t\t\t(project \"p\"\n\t\t\t\t(path \"/x\"\n"
        "\t\t\t\t\t(reference \"R%zu%u\")\n\t\t\t\t)\n\t\t\t)\n"
        "\t\t)\n\t)\n", part, k[5]);
    return add(out, used, text);
}

/* The last parts are new, so 0 means that they are absent. */
static bool has_part(const Model *m, size_t part)
{
    return (bool)((m->knob[part][HAS_PART] == 0U) == (part + 4U < PARTS));
}

static void render(char *out, const Model *m)
{
    size_t used = add(out, 0U, "(kicad_sch\n\t(version 1)\n"
        "\t(uuid \"" SHEET_ID "\")\n\t(lib_symbols\n" DEF_R "\t)\n");
    for (size_t i = 0U; i < (size_t)PARTS; ++i) {
        used = has_part(m, i) ? render_part(out, used, m, i) : used;
    }
    (void)add(out, used, "\t(embedded_fonts no)\n)\n");
}

/* Give each statement to one side. A removed or new part has one owner. */
static void edit_models(Model *person, Model *first, Model *both, Model *all)
{
    for (size_t part = 0U; part < (size_t)PARTS; ++part) {
        const bool last = (bool)(part + 4U >= (size_t)PARTS);
        const unsigned owner = next_random() % 8U;
        for (size_t k = 0U; k < (size_t)KNOBS; ++k) {
            const unsigned value = k == (size_t)HAS_PART ? 1U
                : 1U + next_random() % 9U;
            unsigned side = next_random() % 6U;
            const bool whole = (bool)(owner < 3U || last);
            side = whole ? (last ? (part + 2U < (size_t)PARTS ? 0U : 2U)
                                 : owner) : side;
            if (side > 2U || (k == (size_t)HAS_PART) != (whole && k == 0U)
                || (whole && !last && k != 0U)) {
                continue;
            }
            all->knob[part][k] = value;
            person->knob[part][k] = side == 0U ? value : 0U;
            first->knob[part][k] = side == 1U ? value : 0U;
            both->knob[part][k] = side == 0U ? 0U : value;
        }
    }
}

/* The result has all edits, also when the proposal comes in two steps. */
static void test_random(void)
{
    static Model empty;
    static char start[TEXT_CAP];
    static char step[TEXT_CAP];
    char label[32];
    size_t changes = 0U;
    for (unsigned run = 0U; run < (unsigned)RANDOM_RUNS; ++run) {
        Model person = empty;
        Model first = empty;
        Model both = empty;
        Model all = empty;
        (void)snprintf(label, sizeof label, "random %u", run);
        edit_models(&person, &first, &both, &all);
        person.resaved = (bool)(run % 2U == 1U);
        render(start, &empty);
        render(texts[0], &person);
        render(texts[1], &first);
        render(texts[2], &both);
        render(texts[3], &all);
        check(merge(start, texts[0], start, NULL), label, error.reason);
        check((bool)(strcmp(output, texts[0]) == 0), label, "no proposal");
        check(merge(start, start, texts[2], NULL), label, error.reason);
        check((bool)(strcmp(output, texts[2]) == 0), label, "no person");
        check(merge(start, texts[0], texts[2], NULL), label, error.reason);
        for (size_t i = 0U; i < list.count; ++i) {
            check((bool)(list.items[i].source != CP_MERGE_CONFLICT), label,
                  "conflict");
        }
        changes += list.count;
        (void)strcpy(step, output);
        check((bool)(person.resaved || strcmp(step, texts[3]) == 0), label,
              "all edits");
        check(merge(texts[3], step, texts[3], NULL), label, error.reason);
        check((bool)(list.count == 0U), label, "meaning");
        check(merge(start, texts[0], texts[1], NULL), label, error.reason);
        (void)strcpy(texts[3], output);
        check(merge(texts[1], texts[3], texts[2], NULL), label, error.reason);
        check((bool)(strcmp(output, step) == 0), label, "two steps");
    }
    check((bool)(changes > (size_t)RANDOM_RUNS * 20U), "random", "changes");
}

static void show_items(void)
{
    for (size_t i = 0U; i < list.count; ++i) {
        const CpMergeItem *item = &list.items[i];
        (void)printf("%s %s %s %d %s %s [%s] %s\n  b %s\n  c %s\n  p %s\n",
                     item->id, cp_merge_source_name(item->source),
                     cp_merge_class_name(item->class_of), (int)item->action,
                     item->object, item->reference, item->attribute,
                     item->instance, item->baseline, item->current,
                     item->proposed);
    }
    (void)printf("%zu items, %zu omitted\n", list.count, list.omitted);
}

static bool load(const char *path, char *out)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    const size_t length = fread(out, 1U, (size_t)TEXT_CAP - 1U, file);
    out[length] = '\0';
    return (bool)(fclose(file) == 0);
}

/* With three files, show the changes. A fourth name gets the result. */
static int merge_files(char **paths, const char *result)
{
    for (size_t i = 0U; i < 3U; ++i) {
        if (!load(paths[i], texts[i])) {
            return 2;
        }
    }
    if (!merge(texts[0], texts[1], texts[2], NULL)) {
        (void)printf("%s: %s\n", error.reason, error.message);
        return 1;
    }
    show_items();
    if (result != NULL) {
        FILE *file = fopen(result, "wb");
        if (file == NULL || fputs(output, file) < 0 || fclose(file) != 0) {
            return 2;
        }
    }
    return strcmp(output, texts[1]) == 0 ? 0 : 3;
}

int main(int argc, char **argv)
{
    if (argc == 4 || argc == 5) {
        return merge_files(&argv[1], argc == 5 ? argv[4] : NULL);
    }
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        test_case(&cases[i]);
    }
    test_line_ends();
    test_new_file();
    test_new_uuids();
    test_positions();
    test_definition();
    test_variants();
    test_long_texts();
    test_refusals();
    test_random();
    if (failures != 0) {
        (void)fprintf(stderr, "%d failures\n", failures);
    }
    return failures == 0 ? 0 : 1;
}
