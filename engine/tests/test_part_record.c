/* Part record, record consistency, JSON tree, JSON writer and binding tests.
 * The working directory is the repository root. */
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "../src/json_tree.h"
#include "../src/json_write.h"
#include "../src/part_binding.h"
#include "../src/part_record.h"
#include "../src/status.h"
#include "../src/text.h"

enum { TEXT_CAP = CP_PART_MAX_BYTES + 2 };

static char g_base[TEXT_CAP];
static char g_text[TEXT_CAP];
static CpJsonTree g_tree;
static CpPartRecord g_record;
static CpPartIssues g_issues;
static CpPartLoadError g_error;
static CpPartBinding g_binding;
static CpPartBinding g_other;
static CpBindingChanges g_changes;

typedef struct {
    int failures;
    int checks;
} TestState;

static void check_cond(TestState *state, bool condition, const char *label)
{
    state->checks++;
    if (!condition) {
        state->failures++;
        (void)fprintf(stderr, "FAIL %s\n", label);
    }
}

static bool read_file(const char *path, char *out)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    size_t len = fread(out, 1U, TEXT_CAP - 1U, file);
    bool ok = (bool)(ferror(file) == 0);
    out[len] = '\0';
    return (bool)(fclose(file) == 0 && ok && len > 0U);
}

/* Copy base with the first occurrence of find replaced. */
static bool replace_text(const char *base, const char *find, const char *with)
{
    const char *at = strstr(base, find);
    if (at == NULL) {
        return false;
    }
    size_t head = (size_t)(at - base);
    int written = snprintf(g_text, sizeof g_text, "%.*s%s%s", (int)head, base,
                           with, at + strlen(find));
    return (bool)(written > 0 && (size_t)written < sizeof g_text);
}

static CpPartLoadStatus load(const char *text)
{
    return cp_part_record_load(text, strlen(text), &g_tree, &g_record,
                               &g_issues, &g_error);
}

static bool has_issue(const char *code, const char *path, const char *pin)
{
    for (size_t i = 0U; i < g_issues.stored; ++i) {
        const CpPartIssue *issue = &g_issues.items[i];
        if (strcmp(issue->code, code) == 0
            && (path == NULL || strcmp(issue->path, path) == 0)
            && strcmp(issue->pin, pin) == 0) {
            return true;
        }
    }
    return false;
}

typedef struct {
    const char *find;
    const char *with;
    const char *code;
    const char *path;
    const char *pin;
} Edit;

/* An invalid member stops the load and gives the reason and the path. */
static void test_invalid_members(TestState *state)
{
    static const Edit edits[] = {
        {"\"manufacturer\":", "\"note\": \"x\", \"manufacturer\":",
         "unsupported_field", "note", ""},
        {"\"title\":", "\"date\": \"x\", \"title\":", "unsupported_field",
         "source.date", ""},
        {"\"function\": \"OUT1\"", "\"function\": \"OUT1\", \"alt\": 1",
         "unsupported_field", "pins[0].alt", ""},
        {"\"terminal_count\":", "\"height_mm\": 1, \"terminal_count\":",
         "unsupported_field", "package.height_mm", ""},
        {"\"applicable\": false,", "\"applicable\": false, \"sha256\": \"0\",",
         "unsupported_field", "model.sha256", ""},
        {"\"applicable\": false,", "\"extra\": 1,", "unsupported_field",
         "model.extra", ""},
        {"\"recommended\":", "\"typical\": [], \"recommended\":",
         "unsupported_field", "ratings.typical", ""},
        {"\"orderable_id\":", "\"orderable_id\": \"A\", \"orderable_id\":",
         "duplicate_field", "orderable_id", ""},
        {"copperline.part.v1", "copperline.part.v2", "unsupported_schema",
         "schema", ""},
        {"\"terminal_count\": 8", "\"terminal_count\": 8.5", "invalid_value",
         "package.terminal_count", ""},
        {"\"terminal_count\": 8", "\"terminal_count\": \"8\"",
         "malformed_field", "package.terminal_count", ""},
        {"\"pitch_mm\": 1.27", "\"pitch_mm\": 1e999", "invalid_number",
         "package.pitch_mm", ""},
        {"\"pitch_mm\": 1.27", "\"pitch_mm\": -1", "invalid_value",
         "package.pitch_mm", ""},
        {"\"numbering\": \"counterclockwise\"", "\"numbering\": \"clockwise\"",
         "invalid_value", "package.numbering", ""},
        {"\"type\": \"output\"", "\"type\": \"analog\"", "invalid_value",
         "pins[0].type", ""},
        {"\"polarity\": \"none\"", "\"polarity\": \"plus\"", "invalid_value",
         "pins[0].polarity", ""},
        {"\"exposed_pad\": false", "\"exposed_pad\": 0", "malformed_field",
         "pins[0].exposed_pad", ""},
        {"\"unit\": 1", "\"unit\": 65", "invalid_value", "pins[0].unit", ""},
        {"\"number\": \"1\"", "\"number\": \"1,2\"", "invalid_value",
         "pins[0].number", ""},
        {"Copperline_Packages:SOIC8", "SOIC8", "invalid_value", "footprint",
         ""},
        {"Copperline_Packages:SOIC8", "Copperline_Packages:../SOIC8",
         "invalid_value", "footprint", ""},
        {"000000000001", "00000000000G", "invalid_value", "source.sha256", ""},
        {"\"unit\": \"V\"", "\"unit\": \"volt\"", "invalid_value",
         "ratings.recommended[0].unit", ""},
        {"\"manufacturer\": \"", "\"manufacturer\": \"\\u0001",
         "invalid_value", "manufacturer", ""}};
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        const Edit *e = &edits[i];
        bool edited = replace_text(g_base, e->find, e->with);
        check_cond(state, edited, e->with);
        check_cond(state, edited && load(g_text) == CP_PART_LOAD_INVALID
                   && strcmp(g_error.reason, e->code) == 0
                   && strcmp(g_error.path, e->path) == 0, e->with);
        if (strcmp(g_error.path, e->path) != 0
            || strcmp(g_error.reason, e->code) != 0) {
            (void)fprintf(stderr, "  got %s at %s\n", g_error.reason,
                          g_error.path);
        }
    }
}

/* An omission is reported by part and pin. It is never invalid and it never
 * causes a conflict. */
static void test_missing_information(TestState *state)
{
    static const Edit edits[] = {
        {"\"manufacturer\": \"Copperline Test Parts\",", "",
         "missing_information", "manufacturer", ""},
        {"\"Copperline Test Parts\"", "\"tbd\"", "missing_information",
         "manufacturer", ""},
        {"\"Copperline Test Parts\"", "null", "missing_information",
         "manufacturer", ""},
        {"\"revision\": \"A\"", "\"revision\": \"\"", "missing_information",
         "source.revision", ""},
        {"\"terminal_count\": 8,", "", "missing_information",
         "package.terminal_count", ""},
        {"\"numbering\": \"counterclockwise\",", "", "missing_information",
         "package.numbering", ""},
        {"\"pin_evidence\": \"Page 2, table 1\",", "", "missing_information",
         "pin_evidence", ""},
        {"\"function\": \"OUT1\",", "", "missing_information",
         "pins[0].function", "1"},
        {"\"type\": \"output\",", "", "missing_information", "pins[0].type",
         "1"},
        {"\"type\": \"output\"", "\"type\": \"unspecified\"",
         "missing_information", "pins[0].type", "1"},
        {"\"unit\": 1,", "", "missing_information", "pins[0].unit", "1"},
        {"\"polarity\": \"none\",", "", "missing_information",
         "pins[0].polarity", "1"},
        {"\"exposed_pad\": false,", "", "missing_information",
         "pins[0].exposed_pad", "1"},
        {"\"no_connect\": false,", "", "missing_information",
         "pins[0].no_connect", "1"},
        {"\"no_connect\": false,\n      \"pads\": [\n        \"1\"\n      ]",
         "\"no_connect\": false", "missing_information", "pins[0].pads", "1"},
        {"\"applicable\": false,", "", "missing_information",
         "model.applicable", ""},
        {"\"reason\": \"No simulation in this check\"", "\"reason\": \"?\"",
         "missing_information", "model.reason", ""},
        {"\"conditions\": \"25 degC ambient\",", "", "missing_information",
         "ratings.recommended[0].conditions", ""},
        {"\"symbols\": \"10.0.8\",", "", "missing_information",
         "libraries.symbols", ""}};
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        const Edit *e = &edits[i];
        const char *with = e->with[0] == '\0' ? e->find : e->with;
        check_cond(state, replace_text(g_base, e->find, e->with), with);
        /* A removed last member can leave no valid text; the edits above do
         * not remove a last member. */
        check_cond(state, load(g_text) == CP_PART_LOAD_OK, with);
        check_cond(state, has_issue(e->code, e->path, e->pin), with);
        check_cond(state, g_issues.conflicts == 0U, with);
        check_cond(state, g_issues.missing >= 1U, with);
    }
    /* Pin 3 of the regulator is a no-connect. Its omitted statement is missing
     * information and not a contradiction. */
    check_cond(state, read_file(
        "fixtures/part-evidence/records/regulator.json", g_base),
        "regulator record is readable");
    check_cond(state, replace_text(g_base, "\"no_connect\": true,", ""),
               "remove no_connect");
    check_cond(state, load(g_text) == CP_PART_LOAD_OK
               && has_issue("missing_information", "pins[2].no_connect", "3")
               && g_issues.count == 1U, "omitted no_connect is only missing");
    check_cond(state, replace_text(g_base, "\"exposed_pad\": true,", "")
               && load(g_text) == CP_PART_LOAD_OK
               && has_issue("missing_information", "pins[8].exposed_pad", "9")
               && g_issues.count == 1U, "omitted exposed_pad is only missing");
}

/* Each statement alone is valid. Together they contradict each other. */
static void test_conflicts(TestState *state)
{
    static const Edit edits[] = {
        {"\"number\": \"2\"", "\"number\": \"1\"", "duplicate_pin", "pins",
         "1"},
        {"\"terminal_count\": 8", "\"terminal_count\": 9",
         "terminal_count_conflict", "package.terminal_count", ""},
        {"\"no_connect\": false", "\"no_connect\": true",
         "no_connect_conflict", "pins", "1"},
        {"\"polarity\": \"negative\"", "\"polarity\": \"none\"",
         "polarity_conflict", "pins", ""},
        {"\"unit\": 3", "\"unit\": 5", "unit_conflict", "pins", ""},
        {"\"-\"\n", "\"+\"\n", "ambiguous_symbol_name", "pins", "3"},
        {"\"numbering\": \"counterclockwise\"",
         "\"numbering\": \"two_terminal\"", "numbering_conflict",
         "package.numbering", ""},
        {"\"name\": \"CSP8\"", "\"name\": \"SOIC-8\"",
         "alternate_package_conflict", "alternate_packages", ""},
        {"\"max\": 30", "\"max\": 33", "rating_conflict",
         "ratings.recommended", ""},
        {"\"min\": 3,", "\"min\": 31,", "rating_conflict",
         "ratings.recommended", ""},
        {"\"max\": 32,\n        \"unit\": \"V\"",
         "\"max\": 32,\n        \"unit\": \"A\"", "rating_conflict",
         "ratings.recommended", ""}};
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        const Edit *e = &edits[i];
        check_cond(state, replace_text(g_base, e->find, e->with), e->with);
        check_cond(state, load(g_text) == CP_PART_LOAD_OK, e->with);
        check_cond(state, has_issue(e->code, e->path, e->pin), e->with);
        check_cond(state, g_issues.conflicts >= 1U, e->with);
    }
    check_cond(state, replace_text(g_base,
        "\"pads\": [\n        \"2\"", "\"pads\": [\n        \"1\"")
        && load(g_text) == CP_PART_LOAD_OK
        && has_issue("duplicate_pad", "pins", "2"), "duplicate pad");
}

#define ENTRY(bounds) "{\"parameter\": \"input voltage\"," \
    "\"conditions\": \"25 degC\"," bounds "\"unit\": \"V\"," \
    "\"evidence\": \"Table 1\"}"

/* Two entries for the same conditions conflict only in a limit that both
 * state, or when the limits cross. */
static void test_split_ratings(TestState *state)
{
    typedef struct {
        const char *first;
        const char *second;
        bool conflict;
    } Split;
    static const Split cases[] = {
        {ENTRY("\"min\": 1,"), ENTRY("\"max\": 5,"), false},
        {ENTRY("\"max\": 5,"), ENTRY("\"min\": 1,"), false},
        {ENTRY("\"min\": 1,\"max\": 5,"), ENTRY("\"max\": 5,"), false},
        {ENTRY("\"min\": 1,\"max\": 5,"), ENTRY("\"max\": 6,"), true},
        {ENTRY("\"min\": 1,"), ENTRY("\"min\": 2,"), true},
        {ENTRY("\"min\": 6,"), ENTRY("\"max\": 5,"), true},
        {ENTRY("\"max\": 5,"), ENTRY("\"min\": 6,"), true}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        char text[512];
        int written = snprintf(text, sizeof text,
            "\"recommended\": [%s,%s,", cases[i].first, cases[i].second);
        check_cond(state, written > 0 && (size_t)written < sizeof text
                   && replace_text(g_base, "\"recommended\": [", text)
                   && load(g_text) == CP_PART_LOAD_OK, "split rating loads");
        check_cond(state, has_issue("rating_conflict", "ratings.recommended",
                                    "") == cases[i].conflict
                   && (cases[i].conflict || g_issues.count == 0U), text);
    }
}

#define TERMINAL(number, function) "{\"number\": \"" number "\"," \
    "\"function\": \"" function "\",\"symbol_names\": [\"\"]," \
    "\"type\": \"passive\",\"unit\": 1,\"polarity\": \"none\"," \
    "\"exposed_pad\": false,\"no_connect\": false,\"pads\": [\"" number "\"]}"

/* Only the two terminals of a two-terminal part can share a symbol name. */
static void test_shared_names(TestState *state)
{
    static char part[TEXT_CAP];
    check_cond(state, read_file("fixtures/part-evidence/records/resistor.json",
                                part) && load(part) == CP_PART_LOAD_OK
               && g_issues.count == 0U, "resistor");
    check_cond(state, replace_text(part, "\"pins\": [",
                   "\"pins\": [" TERMINAL("3", "WIPER") ",")
               && load(g_text) == CP_PART_LOAD_OK
               && has_issue("ambiguous_symbol_name", "pins", "1")
               && has_issue("ambiguous_symbol_name", "pins", "2"),
               "the terminals of a potentiometer cannot share a name");
}

static void test_valid_records(TestState *state)
{
    static const char *const names[] = {"resistor", "diode", "dual-amplifier",
                                        "regulator", "no-stock-symbol"};
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        char path[128];
        int written = snprintf(path, sizeof path,
            "fixtures/part-evidence/records/%s.json", names[i]);
        check_cond(state, written > 0 && read_file(path, g_text)
                   && load(g_text) == CP_PART_LOAD_OK
                   && g_issues.count == 0U, names[i]);
    }
    check_cond(state, load(g_base) == CP_PART_LOAD_OK
               && g_record.pin_count == 8U && g_record.alternate_count == 1U
               && g_record.recommended.count == 1U
               && g_record.absolute_maximum.count == 1U
               && g_record.recommended.items[0].max.value_micro == 30000000
               && g_record.absolute_maximum.items[0].max.value_micro
                   == 32000000, "ratings stay separate");
    char first[32];
    check_cond(state, cp_copy(first, sizeof first, g_record.hash),
               "record hash");
    check_cond(state, replace_text(g_base, "\"revision\": \"A\"",
                                   "\"revision\": \"B\"")
               && load(g_text) == CP_PART_LOAD_OK
               && strcmp(first, g_record.hash) != 0,
               "a changed record changes the hash");
}

/* The statement of a reviewer is optional. If it is present, each member is
 * necessary, and an unknown or a wrong member is refused. */
static void test_reviewed_rejection(TestState *state)
{
#define MEMBERS "\"reviewer\": \"R. Example\", \"date\": \"2026-12-22\", " \
    "\"reason\": \"Other pinouts\", \"symbol_count\": 2, " \
    "\"digest\": \"fnv1a64:0123456789abcdef\", " \
    "\"named_symbols\": [\"A:B\"]"
#define STATEMENT(text) "\"reviewed_rejection\": {" text "},"
    static const Edit missing[] = {
        {"\"reviewer\": \"R. Example\",", "", "", "reviewer", ""},
        {"R. Example", "tbd", "", "reviewer", ""},
        {"\"date\": \"2026-12-22\",", "", "", "date", ""},
        {"\"reason\": \"Other pinouts\",", "", "", "reason", ""},
        {"\"symbol_count\": 2,", "", "", "symbol_count", ""},
        {"\"digest\": \"fnv1a64:0123456789abcdef\",", "", "", "digest", ""},
        {", \"named_symbols\": [\"A:B\"]", "", "", "named_symbols", ""}};
    static const Edit invalid[] = {
        {"\"reviewer\":", "\"approved\": true, \"reviewer\":",
         "unsupported_field", "approved", ""},
        {"2026-12-22", "2026-13-01", "invalid_value", "date", ""},
        {"2026-12-22", "2026-00-01", "invalid_value", "date", ""},
        {"2026-12-22", "2026-11-31", "invalid_value", "date", ""},
        {"2026-12-22", "2026-11-00", "invalid_value", "date", ""},
        {"2026-12-22", "2026-12-222", "invalid_value", "date", ""},
        {"2026-12-22", "2026-12-2", "invalid_value", "date", ""},
        {"2026-12-22", "22/12/2026", "invalid_value", "date", ""},
        {"0123456789abcdef", "0123456789ABCDEF", "invalid_value", "digest", ""},
        {"0123456789abcdef", "0123456789abcde", "invalid_value", "digest", ""},
        {"fnv1a64:", "sha256:", "invalid_value", "digest", ""},
        {"\"symbol_count\": 2", "\"symbol_count\": 0", "invalid_value",
         "symbol_count", ""},
        {"\"symbol_count\": 2", "\"symbol_count\": 32769", "invalid_value",
         "symbol_count", ""},
        {"\"A:B\"", "\"B\"", "invalid_value", "named_symbols[0]", ""},
        {"\"A:B\"", "1", "malformed_field", "named_symbols[0]", ""},
        {"[\"A:B\"]", "[\"A:B\", \"A:C\", \"A:B\"]", "invalid_value",
         "named_symbols[2]", ""},
        {"[\"A:B\"]", "\"A:B\"", "malformed_field", "named_symbols", ""}};
    static const char statement[] = STATEMENT(MEMBERS) "\"schema\":";
    char edited[1024];
    char path[96];
    check_cond(state, load(g_base) == CP_PART_LOAD_OK
               && !g_record.rejection.stated, "no statement");
    char content[32];
    (void)strcpy(content, g_record.content_hash);
    check_cond(state, replace_text(g_base, "\"schema\":", statement)
               && load(g_text) == CP_PART_LOAD_OK && g_issues.count == 0U
               && g_record.rejection.stated && g_record.rejection.count == 2U
               && strcmp(g_record.rejection.reviewer, "R. Example") == 0
               && g_record.rejection.named_count == 1U
               && strcmp(g_record.content_hash, content) == 0
               && strcmp(g_record.hash, content) != 0,
               "the statement does not change the content hash");
    /* The last member of the document. */
    size_t end = strlen(g_base);
    while (end > 0U && g_base[end] != '}') {
        end--;
    }
    int written = snprintf(g_text, sizeof g_text,
        "%.*s, \"reviewed_rejection\": {%s}}", (int)end, g_base, MEMBERS);
    check_cond(state, written > 0 && load(g_text) == CP_PART_LOAD_OK
               && g_record.rejection.stated
               && strcmp(g_record.content_hash, content) == 0,
               "the position of the statement does not change the hash");
    static const Edit changes[] = {
        {"Page 2, table 1", "Page 3, table 1", "", "", ""},
        {"\"min\": 3", "\"min\": 4", "", "", ""},
        {"\"min\": 3", "\"max\": 3", "", "", ""},
        {"\"CPA201\"\n", "\"CPA201\", \"X\"\n", "", "", ""},
        {"\"applicable\": false", "\"applicable\": null", "", "", ""}};
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        check_cond(state, replace_text(g_base, changes[i].find,
                                       changes[i].with), changes[i].with);
        (void)load(g_text);
        check_cond(state, strcmp(g_record.content_hash, content) != 0,
                   changes[i].with);
    }
    for (size_t i = 0U; i < sizeof missing / sizeof missing[0]; ++i) {
        const Edit *e = &missing[i];
        check_cond(state, replace_text(statement, e->find, e->with)
                   && cp_copy(edited, sizeof edited, g_text)
                   && replace_text(g_base, "\"schema\":", edited), e->path);
        (void)snprintf(path, sizeof path, "reviewed_rejection.%s", e->path);
        check_cond(state, load(g_text) == CP_PART_LOAD_OK
                   && g_issues.missing == 1U && g_issues.conflicts == 0U
                   && has_issue("missing_information", path, ""), path);
    }
    for (size_t i = 0U; i < sizeof invalid / sizeof invalid[0]; ++i) {
        const Edit *e = &invalid[i];
        check_cond(state, replace_text(statement, e->find, e->with)
                   && cp_copy(edited, sizeof edited, g_text)
                   && replace_text(g_base, "\"schema\":", edited), e->with);
        (void)snprintf(path, sizeof path, "reviewed_rejection.%s", e->path);
        check_cond(state, load(g_text) == CP_PART_LOAD_INVALID
                   && strcmp(g_error.reason, e->code) == 0
                   && strcmp(g_error.path, path) == 0, e->with);
    }
    check_cond(state, replace_text(g_base, "\"schema\":",
                                   "\"reviewed_rejection\": null, \"schema\":")
               && load(g_text) == CP_PART_LOAD_INVALID
               && strcmp(g_error.reason, "malformed_field") == 0,
               "a statement without content");
}

static void test_limits(TestState *state)
{
    check_cond(state, load("") == CP_PART_LOAD_INVALID
               && strcmp(g_error.reason, "invalid_json") == 0, "empty text");
    check_cond(state, load("[]") == CP_PART_LOAD_INVALID, "array root");
    check_cond(state, load("{} {}") == CP_PART_LOAD_INVALID, "trailing data");
    size_t used = 0U;
    for (size_t i = 0U; i < (size_t)CP_JSON_TREE_MAX_DEPTH + 1U; ++i) {
        g_text[used] = '[';
        used++;
    }
    g_text[used] = '\0';
    check_cond(state, load(g_text) == CP_PART_LOAD_INVALID, "depth limit");
    for (size_t i = 0U; i < (size_t)CP_PART_MAX_BYTES + 1U; ++i) {
        g_text[i] = ' ';
    }
    g_text[CP_PART_MAX_BYTES + 1] = '\0';
    check_cond(state, load(g_text) == CP_PART_LOAD_INVALID
               && strcmp(g_error.reason, "limit_exceeded") == 0, "size limit");
    char member[32];
    CpText text;
    cp_text_init(&text, g_text, sizeof g_text);
    cp_text_char(&text, '{');
    for (unsigned i = 0U; i <= (unsigned)CP_JSON_TREE_MAX_MEMBERS; ++i) {
        int written = snprintf(member, sizeof member, "%s\"k%u\":1",
                               i == 0U ? "" : ",", i);
        check_cond(state, written > 0, "member text");
        cp_text_add(&text, member);
    }
    cp_text_char(&text, '}');
    check_cond(state, load(g_text) == CP_PART_LOAD_INVALID
               && strcmp(g_error.reason, "limit_exceeded") == 0,
               "member limit");
    check_cond(state, load("{\"schema\":\"a\\u0000b\"}")
               == CP_PART_LOAD_INVALID, "null character");
    cp_text_init(&text, g_text, sizeof g_text);
    cp_text_add(&text, "{\"schema\":\"copperline.part.v1\",\"pins\":[");
    for (unsigned i = 0U; i <= (unsigned)CP_PART_MAX_PINS; ++i) {
        cp_text_add(&text, i == 0U ? "{}" : ",{}");
    }
    cp_text_add(&text, "]}");
    check_cond(state, load(g_text) == CP_PART_LOAD_INVALID
               && strcmp(g_error.reason, "limit_exceeded") == 0
               && strcmp(g_error.path, "pins[512]") == 0, "pin limit");
}

/* The counts are complete also when the list is full. */
static void test_issue_count(TestState *state)
{
    size_t counts[2] = {0U, 0U};
    for (unsigned extra = 0U; extra < 2U; ++extra) {
        CpText text;
        cp_text_init(&text, g_text, sizeof g_text);
        cp_text_add(&text, "{\"schema\":\"copperline.part.v1\",\"pins\":[");
        for (unsigned i = 0U; i < 70U + extra; ++i) {
            cp_text_add(&text, i == 0U ? "{}" : ",{}");
        }
        cp_text_add(&text, "]}");
        check_cond(state, load(g_text) == CP_PART_LOAD_OK
                   && g_issues.stored == (size_t)CP_PART_MAX_ISSUES
                   && g_issues.truncated && g_issues.count > 560U
                   && g_issues.count == g_issues.missing + g_issues.conflicts,
                   "more issues than the list holds");
        counts[extra] = g_issues.count;
    }
    check_cond(state, counts[1] == counts[0] + 8U,
               "one more empty pin gives eight more issues");
    CpPartIssue issue;
    cp_zero_bytes(&issue, sizeof issue);
    cp_zero_bytes(&g_issues, sizeof g_issues);
    for (size_t i = 0U; i < (size_t)CP_PART_MAX_ISSUES; ++i) {
        cp_part_issue_add(&g_issues, &issue);
    }
    check_cond(state, g_issues.count == 64U && g_issues.stored == 64U
               && !g_issues.truncated, "a full list is complete");
    issue.kind = CP_PART_ISSUE_CONFLICT;
    cp_part_issue_add(&g_issues, &issue);
    check_cond(state, g_issues.count == 65U && g_issues.stored == 64U
               && g_issues.conflicts == 1U && g_issues.truncated,
               "a conflict after a full list is counted");
}

#define SUPPLY(parameter, max) "\"parameter\": \"" parameter \
    "\",\n        \"conditions\": \"25 degC ambient\",\n" \
    "        \"min\": 3,\n        \"max\": " max

/* Letter case and spaces around the text do not hide a conflict. */
static void test_rating_names(TestState *state)
{
    static const char *const same[] = {
        SUPPLY("Supply Voltage", "33"), SUPPLY("supply voltage ", "33"),
        SUPPLY("  SUPPLY VOLTAGE", "33")};
    static const char *const other[] = {
        SUPPLY("supply voltage", "30"), SUPPLY("Supply Voltage", "30"),
        SUPPLY("supply voltages", "33"), SUPPLY("supplyvoltage", "33"),
        SUPPLY("supply", "33")};
    check_cond(state, read_file(
        "fixtures/part-evidence/records/dual-amplifier.json", g_base),
        "amplifier record");
    for (size_t i = 0U; i < sizeof same / sizeof same[0]; ++i) {
        check_cond(state, replace_text(g_base, SUPPLY("supply voltage", "30"),
                                       same[i])
                   && load(g_text) == CP_PART_LOAD_OK && g_issues.count == 1U
                   && has_issue("rating_conflict", "ratings.recommended", ""),
                   same[i]);
    }
    for (size_t i = 0U; i < sizeof other / sizeof other[0]; ++i) {
        check_cond(state, replace_text(g_base, SUPPLY("supply voltage", "30"),
                                       other[i])
                   && load(g_text) == CP_PART_LOAD_OK && g_issues.count == 0U,
                   other[i]);
    }
}

static void test_names(TestState *state)
{
    check_cond(state, cp_pin_type_parse("power_in", 8U) == CP_PIN_POWER_IN
               && cp_pin_type_parse("power", 5U) == CP_PIN_TYPE_NONE
               && cp_pin_type_parse(NULL, 0U) == CP_PIN_TYPE_NONE,
               "pin type words");
    check_cond(state, strcmp(cp_pin_type_name(CP_PIN_FREE), "free") == 0
               && strcmp(cp_pin_type_name(CP_PIN_TYPE_COUNT), "none") == 0
               && strcmp(cp_polarity_name(CP_POLARITY_UNSET), "unset") == 0
               && strcmp(cp_numbering_name(CP_NUMBERING_OTHER), "other") == 0
               && strcmp(cp_numbering_name(CP_NUMBERING_UNSET), "unset") == 0,
               "value names");
}

static bool written_text(FILE *file, const char *expected)
{
    char out[512] = {0};
    if (fseek(file, 0L, SEEK_SET) != 0) {
        return false;
    }
    size_t len = fread(out, 1U, sizeof out - 1U, file);
    out[len] = '\0';
    if (strcmp(out, expected) != 0) {
        (void)fprintf(stderr, "  got %s\n", out);
        return false;
    }
    return true;
}

static void test_json_writer(TestState *state)
{
    FILE *file = tmpfile();
    check_cond(state, file != NULL, "temporary file");
    if (file == NULL) {
        return;
    }
    CpJsonWriter w;
    cp_json_write_init(&w, file);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "t", "a\"\\\n\x7f\xc3\xa9\xff\xe2\x82");
    cp_json_write_optional(&w, "e", "");
    cp_json_write_array(&w, "n");
    cp_json_write_micro(&w, NULL, -1250000);
    cp_json_write_micro(&w, NULL, 3000000);
    cp_json_write_micro(&w, NULL, INT64_MIN);
    cp_json_write_uint(&w, NULL, 0ULL);
    cp_json_write_end(&w);
    cp_json_write_bool(&w, "b", true);
    cp_json_write_end(&w);
    check_cond(state, cp_json_write_finish(&w), "writer finishes");
    check_cond(state, written_text(file,
        "{\"t\":\"a\\\"\\\\\\u000a\\u007f\xc3\xa9\\ufffd\\ufffd\\ufffd\","
        "\"e\":null,\"n\":[-1.25,3,-9223372036854.775808,0],\"b\":true}\n"),
        "writer output");
    cp_json_write_init(&w, file);
    cp_json_write_end(&w);
    check_cond(state, !cp_json_write_finish(&w), "unbalanced end");
    cp_json_write_init(&w, file);
    cp_json_write_object(&w, NULL);
    check_cond(state, !cp_json_write_finish(&w), "open container");
    cp_json_write_init(&w, file);
    for (int i = 0; i <= CP_JSON_WRITE_DEPTH; ++i) {
        cp_json_write_array(&w, NULL);
    }
    check_cond(state, !cp_json_write_finish(&w), "depth limit");
    cp_json_write_init(&w, NULL);
    cp_json_write_text(&w, "a", "b");
    check_cond(state, !cp_json_write_finish(&w), "no output");
    check_cond(state, fclose(file) == 0, "close temporary file");
}

#define BINDING_HEAD \
    "{\"schema\":\"copperline.part-binding.v1\"," \
    "\"outcome\":\"verified_match\",\"orderable_id\":\"P1\"," \
    "\"record_hash\":\"fnv1a64:0000000000000001\",\"profile\":\"kicad-10\"," \
    "\"build\":\"10.0.8+a\",\"symbol_table_hash\":\"fnv1a64:0000000000000002\"," \
    "\"footprint_table_hash\":\"fnv1a64:0000000000000003\"," \
    "\"symbols_hash\":\"fnv1a64:0000000000000004\",\"footprint\":\"F:P\"," \
    "\"footprint_hash\":\"fnv1a64:0000000000000005\",\"symbol\":\"L:S\"," \
    "\"library_hash\":\"fnv1a64:0000000000000006\"," \
    "\"definition_hash\":\"fnv1a64:0000000000000007\","
#define BINDING_PINS \
    "\"pin_map\":[{\"pad\":\"1\",\"number\":\"1\",\"function\":\"IN\"," \
    "\"symbol_name\":\"IN\",\"type\":\"input\",\"symbol_unit\":1}],"

static char g_other_text[2048];

static bool load_binding(const char *text)
{
    return cp_part_binding_load(text, strlen(text), &g_tree, &g_binding,
                                &g_error);
}

/* The digest of the text above, computed by the engine function. */
static bool binding_text(char *out, size_t cap, const char *digest)
{
    int written = snprintf(out, cap, "%s%s\"digest\":\"%s\"}", BINDING_HEAD,
                           BINDING_PINS, digest);
    return (bool)(written > 0 && (size_t)written < cap);
}

static void test_binding(TestState *state)
{
    char digest[32];
    check_cond(state, binding_text(g_base, sizeof g_base,
                                   "fnv1a64:0000000000000000")
               && !load_binding(g_base)
               && strcmp(g_error.reason, "digest_mismatch") == 0
               && strcmp(g_error.path, "digest") == 0,
               "a wrong digest is refused");
    check_cond(state, cp_part_binding_digest(&g_binding, digest)
               && binding_text(g_base, sizeof g_base, digest)
               && load_binding(g_base) && g_binding.pin_count == 1U,
               "a correct digest is accepted");
    static const Edit edits[] = {
        {"\"symbol\":\"L:S\"", "\"symbol\":\"L:T\"", "digest_mismatch",
         "digest", ""},
        {"\"function\":\"IN\"", "\"function\":\"EN\"", "digest_mismatch",
         "digest", ""},
        {"\"symbol_unit\":1", "\"symbol_unit\":2", "digest_mismatch", "digest",
         ""},
        {"\"symbol_unit\":1", "\"symbol_unit\":1.5", "invalid_value",
         "pin_map[0].symbol_unit", ""},
        {",\"symbol_unit\":1", "", "missing_field", "pin_map[0]", ""},
        {"\"build\":", "\"note\":1,\"build\":", "unsupported_field", "note",
         ""},
        {"\"build\":\"10.0.8+a\",", "", "missing_field", "document", ""},
        {"\"build\":\"10.0.8+a\"", "\"build\":\"\"", "invalid_value", "build",
         ""},
        {"\"build\":\"10.0.8+a\"", "\"build\":1", "malformed_field", "build",
         ""},
        {"fnv1a64:0000000000000001", "0000000000000001", "invalid_value",
         "record_hash", ""},
        {"part-binding.v1", "part-binding.v2", "unsupported_schema", "schema",
         ""},
        {BINDING_PINS, "", "missing_field", "document", ""},
        {BINDING_PINS, "\"pin_map\":1,", "malformed_field", "pin_map", ""},
        {"\"build\":", "\"build\":\"a\",\"build\":", "duplicate_field",
         "build", ""}};
    for (size_t i = 0U; i < sizeof edits / sizeof edits[0]; ++i) {
        const Edit *e = &edits[i];
        check_cond(state, replace_text(g_base, e->find, e->with)
                   && !load_binding(g_text)
                   && strcmp(g_error.reason, e->code) == 0
                   && strcmp(g_error.path, e->path) == 0,
                   e->with[0] == '\0' ? e->find : e->with);
        if (strcmp(g_error.path, e->path) != 0) {
            (void)fprintf(stderr, "  got %s at %s\n", g_error.reason,
                          g_error.path);
        }
    }
    /* An outcome that does not fit the selection is refused even with a
     * correct digest. */
    check_cond(state, load_binding(g_base), "binding loads again");
    g_other = g_binding;
    check_cond(state, cp_copy(g_other.outcome, sizeof g_other.outcome,
                              "confirmed_miss")
               && cp_part_binding_digest(&g_other, digest), "miss digest");
    check_cond(state, replace_text(g_base, "verified_match", "confirmed_miss"),
               "miss text");
    char *found = strstr(g_text, "\"digest\":\"");
    check_cond(state, found != NULL && cp_copy(found + 10, 26U, digest),
               "write digest");
    if (found != NULL) {
        found[34] = '"';
        found[35] = '}';
        found[36] = '\0';
    }
    check_cond(state, !load_binding(g_text)
               && strcmp(g_error.reason, "invalid_value") == 0
               && strcmp(g_error.path, "outcome") == 0,
               "a miss with a symbol is refused");
}

static void write_digest(TestState *state)
{
    char *found = strstr(g_other_text, "\"digest\":\"");
    char digest[32];
    check_cond(state, found != NULL && !load_binding(g_other_text)
               && cp_part_binding_digest(&g_binding, digest)
               && strlen(digest) == 24U, "digest text");
    if (found != NULL) {
        (void)memcpy(found + 10, digest, 24U);
    }
}

/* Each new miss says if it rests on proofs or on a reviewer. An old miss does
 * not say it, and it is always stale. */
static void test_miss_basis(TestState *state)
{
    typedef struct {
        const char *text;
        const char *path;
    } BasisCase;
#define ZERO_DIGEST "\"pin_map\":[],\"digest\":\"fnv1a64:0000000000000000\"}"
#define MISS(checker, basis) "{\"schema\":\"copperline.part-binding.v1\"," \
    checker "\"outcome\":\"confirmed_miss\"," basis \
    "\"orderable_id\":\"P1\",\"record_hash\":\"fnv1a64:0000000000000001\"," \
    "\"profile\":\"kicad-10\",\"build\":\"10.0.8+a\"," \
    "\"symbol_table_hash\":\"fnv1a64:0000000000000002\"," \
    "\"footprint_table_hash\":\"fnv1a64:0000000000000003\"," \
    "\"symbols_hash\":\"fnv1a64:0000000000000004\",\"footprint\":\"F:P\"," \
    "\"footprint_hash\":\"fnv1a64:0000000000000005\",\"symbol\":\"\"," \
    "\"library_hash\":\"\",\"definition_hash\":\"\"," ZERO_DIGEST
#define CURRENT "\"checker\":\"copperline.part-checker.5\","
#define EARLIER "\"checker\":\"copperline.part-checker.4\","
#define PROOFS "\"miss_basis\":\"proved_differences\","
#define REVIEWER "\"miss_basis\":\"reviewed_rejection\","
    static const BasisCase cases[] = {
        {MISS(CURRENT, PROOFS), ""},   {MISS(CURRENT, REVIEWER), ""},
        {MISS(EARLIER, ""), ""},       {MISS("", ""), ""},
        {MISS(CURRENT, ""), "outcome"},
        {MISS(CURRENT, "\"miss_basis\":\"other\","), "outcome"},
        {MISS(CURRENT, "\"miss_basis\":\"\","), "miss_basis"},
        {MISS(CURRENT, "\"miss_basis\":1,"), "miss_basis"}};
    check_cond(state, strcmp(cp_part_checker_id(),
                             "copperline.part-checker.5") == 0, "checker");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        check_cond(state, cp_copy(g_other_text, sizeof g_other_text,
                                  cases[i].text), "miss text");
        bool valid = (bool)(cases[i].path[0] == '\0');
        if (strcmp(cases[i].path, "miss_basis") != 0) {
            write_digest(state);
        }
        check_cond(state, load_binding(g_other_text) == valid
                   && (valid || strcmp(g_error.path, cases[i].path) == 0),
                   cases[i].text);
    }
    check_cond(state, cp_copy(g_other_text, sizeof g_other_text,
                              cases[1].text), "miss text");
    write_digest(state);
    char *basis = strstr(g_other_text, "reviewed_rejection");
    if (basis != NULL) {
        (void)memcpy(basis, "proved_differences", 18U);
    }
    check_cond(state, basis != NULL && !load_binding(g_other_text)
               && strcmp(g_error.reason, "digest_mismatch") == 0,
               "the digest covers the basis of a miss");
    g_other = g_binding;
    (void)strcpy(g_other.miss_basis, "reviewed_rejection");
    cp_zero_bytes(&g_changes, sizeof g_changes);
    cp_part_binding_compare(&g_binding, &g_other, &g_changes);
    check_cond(state, g_changes.count == 1U && g_changes.stale == 1U
               && strcmp(g_changes.items[0].item, "miss_basis") == 0,
               "another basis is stale");
    /* A match does not have a basis of a miss. */
    check_cond(state, replace_text(g_base, "\"outcome\":", PROOFS
                                   "\"outcome\":")
               && cp_copy(g_other_text, sizeof g_other_text, g_text),
               "match text");
    write_digest(state);
    check_cond(state, !load_binding(g_other_text)
               && strcmp(g_error.reason, "invalid_value") == 0
               && strcmp(g_error.path, "outcome") == 0, "a match with a basis");
}

/* A binding can omit the checker version. It loads and it is stale. */
static void test_binding_checker(TestState *state)
{
    char digest[32];
    check_cond(state, load_binding(g_base) && g_binding.checker[0] == '\0',
               "a binding without a checker version");
    g_other = g_binding;
    check_cond(state, cp_copy(g_other.checker, sizeof g_other.checker,
                              cp_part_checker_id()), "checker version");
    cp_zero_bytes(&g_changes, sizeof g_changes);
    cp_part_binding_compare(&g_binding, &g_other, &g_changes);
    check_cond(state, g_changes.count == 1U && g_changes.stale == 1U
               && strcmp(g_changes.items[0].item, "checker") == 0,
               "it is stale");
    check_cond(state, replace_text(g_base, "\"outcome\":",
                                   "\"checker\":\"\",\"outcome\":")
               && !load_binding(g_text)
               && strcmp(g_error.reason, "invalid_value") == 0,
               "an empty checker version is not an omission");
    check_cond(state, replace_text(g_base, "\"outcome\":",
                   "\"checker\":\"copperline.part-checker.9\",\"outcome\":")
               && !load_binding(g_text)
               && strcmp(g_error.reason, "digest_mismatch") == 0
               && strcmp(g_binding.checker, "copperline.part-checker.9") == 0
               && cp_part_binding_digest(&g_binding, digest)
               && strcmp(digest, g_binding.digest) != 0,
               "the digest covers the checker version");
}

static void test_binding_compare(TestState *state)
{
    check_cond(state, load_binding(g_base), "reviewed binding");
    g_other = g_binding;
    cp_zero_bytes(&g_changes, sizeof g_changes);
    cp_part_binding_compare(&g_binding, &g_other, &g_changes);
    cp_part_binding_compare_pins(&g_binding, &g_other, &g_changes);
    check_cond(state, g_changes.count == 0U, "no change");
    check_cond(state, cp_copy(g_other.symbols_hash, sizeof g_other.symbols_hash,
                              "fnv1a64:0000000000000009"), "other libraries");
    cp_part_binding_compare(&g_binding, &g_other, &g_changes);
    check_cond(state, g_changes.count == 1U && g_changes.stale == 0U
               && strcmp(g_changes.items[0].item, "installed_symbols") == 0,
               "another library does not make a match stale");
    g_binding.symbol[0] = '\0';
    cp_zero_bytes(&g_changes, sizeof g_changes);
    cp_part_binding_compare(&g_binding, &g_other, &g_changes);
    check_cond(state, g_changes.stale == 1U,
               "another library makes a confirmed miss stale");
    cp_zero_bytes(&g_changes, sizeof g_changes);
    check_cond(state, cp_copy(g_other.pins[0].name, 8U, "EN"), "new name");
    g_other.pins[0].unit = 2U;
    cp_part_binding_compare_pins(&g_binding, &g_other, &g_changes);
    check_cond(state, g_changes.count == 2U && g_changes.stale == 2U
               && strcmp(g_changes.items[0].item, "symbol_pin_name") == 0
               && strcmp(g_changes.items[0].pad, "1") == 0
               && strcmp(g_changes.items[1].target, "2") == 0,
               "changed name and unit");
    cp_zero_bytes(&g_changes, sizeof g_changes);
    check_cond(state, cp_copy(g_other.pins[0].pad, 8U, "2"), "new pad");
    cp_part_binding_compare_pins(&g_binding, &g_other, &g_changes);
    check_cond(state, g_changes.count == 2U
               && strcmp(g_changes.items[0].item, "symbol_pin_removed") == 0
               && strcmp(g_changes.items[1].item, "symbol_pin_added") == 0,
               "removed and added pads");
    CpBindingChange change;
    cp_zero_bytes(&change, sizeof change);
    for (int i = 0; i < CP_BINDING_MAX_CHANGES + 4; ++i) {
        cp_part_binding_change(&g_changes, &change);
    }
    check_cond(state, g_changes.stored == (size_t)CP_BINDING_MAX_CHANGES
               && g_changes.count == (size_t)CP_BINDING_MAX_CHANGES + 6U,
               "the count includes the changes that the list does not hold");
}

int main(void)
{
    TestState state = {0, 0};
    if (!read_file("fixtures/part-evidence/records/dual-amplifier.json",
                   g_base)) {
        (void)fputs("FAIL cannot read the base record\n", stderr);
        return 1;
    }
    test_valid_records(&state);
    test_reviewed_rejection(&state);
    test_invalid_members(&state);
    test_conflicts(&state);
    test_split_ratings(&state);
    test_shared_names(&state);
    test_missing_information(&state);
    test_limits(&state);
    test_issue_count(&state);
    test_rating_names(&state);
    test_names(&state);
    test_json_writer(&state);
    test_binding(&state);
    test_binding_checker(&state);
    test_miss_basis(&state);
    test_binding_compare(&state);
    if (state.failures != 0) {
        (void)fprintf(stderr, "%d of %d checks failed\n", state.failures,
                      state.checks);
        return 1;
    }
    (void)printf("PASS part record (%d checks)\n", state.checks);
    return 0;
}
