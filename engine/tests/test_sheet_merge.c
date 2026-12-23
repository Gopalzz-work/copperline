#include <stdio.h>
#include <string.h>
#include "../src/sheet_merge.h"
#include "../src/text.h"

/* The merge of three revisions of a sheet. Each case changes one base text and
 * gives the complete bytes of the result. */
enum { TEXT_CAP = 65536, RANDOM_RUNS = 400, PARTS = 12, KNOBS = 6 };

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
    char copy[TEXT_CAP];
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
     ONE(DEF_R, ""), ONE(R2, R2 R3("Device:R")), CP_MERGE_UNDECIDED, 1U,
     CP_MERGE_CURRENT, CP_MERGE_SYMBOL, CP_MERGE_ADDED, "", true, false},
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

/* With three files, show the changes and write the result to the output. */
static int merge_files(char **paths)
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
    return strcmp(output, texts[1]) == 0 ? 0 : 3;
}

int main(int argc, char **argv)
{
    if (argc == 4) {
        return merge_files(&argv[1]);
    }
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        test_case(&cases[i]);
    }
    if (failures != 0) {
        (void)fprintf(stderr, "%d failures\n", failures);
    }
    return failures == 0 ? 0 : 1;
}
