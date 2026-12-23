/* Import of a saved datasheets.md response: dates, credential test, member
 * filter, anchors, conversion and comparison. The working directory is the
 * repository root. The fixtures describe parts that do not exist. */
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "../src/part_import.h"
#include "../src/part_import_report.h"

enum { TEXT_CAP = 65536 };

static CpImportWork g_work;
static CpPartImport g_import;
static CpImportStatement g_statement;
static CpPartRecord g_record;
static CpPartIssues g_issues;
static char g_response[TEXT_CAP];
static char g_markdown[TEXT_CAP];
static char g_text[TEXT_CAP];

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

/* Copy base to g_text with the first occurrence of find replaced. */
static bool replace_text(const char *base, const char *find, const char *with)
{
    const char *at = strstr(base, find);
    if (at == NULL) {
        (void)fprintf(stderr, "no text: %s\n", find);
        return false;
    }
    int written = snprintf(g_text, sizeof g_text, "%.*s%s%s",
                           (int)(at - base), base, with, at + strlen(find));
    return (bool)(written > 0 && (size_t)written < sizeof g_text);
}

/* Convert one response text. Return the reason of a refusal, or NULL. */
static const char *convert(const char *response)
{
    memset(&g_import, 0, sizeof g_import);
    const char *reason = cp_import_filter(response, strlen(response),
        g_statement.part_number,
        g_work.kept, sizeof g_work.kept, &g_work.kept_length);
    if (reason != NULL) {
        return reason;
    }
    if (cp_json_tree_parse(&g_work.tree, g_work.kept, g_work.kept_length)
            != CP_JSON_TREE_OK
        || !cp_import_index(g_markdown, strlen(g_markdown), &g_work.index)) {
        return "test_failed";
    }
    const CpImportSource source = {&g_work.tree, g_markdown,
        strlen(g_markdown), &g_work.index, &g_work.other_pins};
    return cp_import_convert(&source, &g_statement, &g_import.part,
                             &g_import.findings);
}

static size_t count_code(const char *code, const char *subject)
{
    size_t count = 0U;
    for (size_t i = 0U; i < g_import.findings.stored; ++i) {
        const CpImportFinding *finding = &g_import.findings.items[i];
        if (strcmp(finding->code, code) == 0
            && (subject == NULL || strcmp(finding->subject, subject) == 0)) {
            count++;
        }
    }
    return count;
}

static bool load_fixture(const char *name, const char *part)
{
    char path[128];
    bool ok = (bool)(snprintf(path, sizeof path,
        "fixtures/datasheets-md/%s-response.json", name) > 0
        && read_file(path, g_response));
    ok = (bool)(ok && snprintf(path, sizeof path,
        "fixtures/datasheets-md/%s-datasheet.md", name) > 0
        && read_file(path, g_markdown));
    memset(&g_statement, 0, sizeof g_statement);
    (void)snprintf(g_statement.manufacturer, sizeof g_statement.manufacturer,
                   "%s", "Copperline Test Parts");
    (void)snprintf(g_statement.part_number, sizeof g_statement.part_number,
                   "%s", part);
    return ok;
}

static void test_dates(TestState *state)
{
    static const char *const bad[] = {"", "2026-1-01", "2026-13-01",
        "2026-02-29", "2026-04-31", "2026-00-10", "2026-01-00", "1969-12-31",
        "2026-01-01 ", "2026/01/01", "26-01-01", "2100-02-29", "2026-01-0x"};
    int64_t first = 0;
    int64_t second = 0;
    check_cond(state, cp_import_date("1970-01-01", &first) && first == 0,
               "first day");
    check_cond(state, cp_import_date("2000-02-29", &first)
               && cp_import_date("2000-03-01", &second)
               && second - first == 1, "leap day");
    check_cond(state, cp_import_date("2025-12-31", &first)
               && cp_import_date("2026-12-31", &second)
               && second - first == 365, "one year");
    check_cond(state, cp_import_date("2026-12-23", &first) && first == 20810,
               "known day number");
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        check_cond(state, !cp_import_date(bad[i], &first), bad[i]);
    }
    check_cond(state, !cp_import_date(NULL, &first), "no date");
}

static void test_credentials(TestState *state)
{
    /* These texts are not credentials. They only have the same shape. */
    static const char *const secrets[] = {
        "x dsh_EXAMPLE0000", "Authorization: Bearer EXAMPLE-EXAMPLE-0000",
        "authorization: basic ZXhhbXBsZQ==", "?access_token=EXAMPLE0000",
        "{\"refresh_token\" : \"EXAMPLE\"}", "{\"API_KEY\":\"EXAMPLE\"}",
        "https://example.invalid/a?X-Amz-Signature=00", "Set-Cookie: a=b",
        "a.pdf?X-Goog-Signature=EXAMPLE0", "a.pdf?Signature=EXAMPLE0",
        "a.pdf?a=1&Key-Pair-Id=EXAMPLE0", "a.pdf?token=EXAMPLE0",
        "a.pdf?a=1\\u0026sig=EXAMPLE0", "a.pdf?a=1&amp;TOKEN=EXAMPLE0",
        "a.pdf?api_key=EXAMPLE0", "apikey=EXAMPLE0", "api-key=EXAMPLE0",
        "X-Api-Key: EXAMPLE0", "X-Api-Key:EXAMPLE0", "x-api-key:  EXAMPLE0",
        "Authorization:Basic EXAMPLE0", "{\"x-api-key\":\"EXAMPLE\"}",
        "{\"X-API-Key\" : \"EXAMPLE\"}", "{\"apiKey\":\"EXAMPLE\"}",
        "{\"api-key\":\"EXAMPLE\"}", "Cookie: session=EXAMPLE",
        "Api-Key: EXAMPLE0", "api-key:EXAMPLE0",
        "https://user:EXAMPLE@example.invalid/a.pdf",
        "\"eyJhbGciOiJFWEFNUExFIiwidHlwIjoiSldUIn0.EXAMPLE\""};
    static const char *const plain[] = {
        "", "the bearer of this part", "dsh_", "\"api_key\": null",
        "\"password\": \"\"", "\"x-api-key\": \"\"", "\"apikey\": null",
        "X-Api-Key:", "Api-Key:", "the Api-Key header", "X-Api-Key: \"\"", "the X-Api-Key header", "\"authorization\" is required",
        "AAAAeyJhbGciOiJFWEFNUExFIiwidHlwIjoiSldUIn0", "eyJ", "\"password\"",
        "The device signature = 0x1E950F and the token are in table 4.",
        "Device signature=0x1E950F00", "?signature=", "one token=8 bytes",
        "Cookie: a small cake", "api key", "https://example.invalid:80/a",
        "https://example.invalid/a:b@c", "ratio 1:2 @ 25 degC"};
    for (size_t i = 0U; i < sizeof secrets / sizeof secrets[0]; ++i) {
        check_cond(state, cp_import_has_credential(secrets[i],
                   strlen(secrets[i])), secrets[i]);
    }
    for (size_t i = 0U; i < sizeof plain / sizeof plain[0]; ++i) {
        check_cond(state, !cp_import_has_credential(plain[i],
                   strlen(plain[i])), plain[i]);
    }
}

static void test_filter(TestState *state)
{
    static const char *const bad[] = {"", "{", "{\"uuid\":}", "{} {}",
        "{\"param_data\":{\"pin_table\":[}", "{\"param_data\":{}",
        "{\"uuid\":\"a\",}",
        "{\"param_data\":{\"ordering_information\":[{\"Part Number\":}]}}",
        "{\"param_data\":{\"ordering_information\":[{\"a\":1}"};
    const char *text = "{\"x\":[1,{\"uuid\":2}],\"uuid\":\"a\",\"param_data\":"
        "{\"y\":{},\"pin_table\":[1, 2]},\"cad_config\":{\"pinout\":[],"
        "\"z\":0},\"revision\":3}";
    const char *kept = "{\"uuid\":\"a\",\"param_data\":{\"pin_table\":[1, 2]},"
        "\"cad_config\":{\"pinout\":[]},\"revision\":3}";
    char out[256];
    size_t length = 0U;
    check_cond(state, cp_import_filter(text, strlen(text), "P1", out,
               sizeof out, &length) == NULL && strcmp(out, kept) == 0
               && length == strlen(kept), "kept members");
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        const char *reason = cp_import_filter(bad[i], strlen(bad[i]), "P1",
                                              out, sizeof out, &length);
        check_cond(state, reason != NULL && strcmp(reason, "invalid_json") == 0,
                   bad[i]);
    }
    const char *reason = cp_import_filter("[]", 2U, "P1", out, sizeof out,
                                          &length);
    check_cond(state, reason != NULL
               && strcmp(reason, "unsupported_response") == 0, "array");
    reason = cp_import_filter(text, strlen(text), "P1", out, 16U, &length);
    check_cond(state, reason != NULL && strcmp(reason, "limit_read_bytes") == 0,
               "kept members do not fit");
}

static void test_anchors(TestState *state)
{
    const char *text = "{{row:early}}\n## Page 2\n{{row:a1 table=t1 idx=0}}"
        " {{figure:f1}} {{note:n1}}\n## Page 2b\n{{para:p1}}\n## Page 3\r\n"
        "{{row:a1 table=t9}} {{row:b1 table=}} {{table:}} {{table:t2";
    size_t len = strlen(text);
    CpImportPlace place;
    bool indexed = cp_import_index(text, len, &g_work.index);
    check_cond(state, indexed, "index");
    check_cond(state, cp_import_locate(text, len, &g_work.index, "f1", &place)
               && place.page == 2UL && strcmp(place.kind, "figure") == 0,
               "figure");
    check_cond(state, !cp_import_locate(text, len, &g_work.index, "p1",
               &place), "a wrong page heading ends the page before it");
    check_cond(state, cp_import_locate(text, len, &g_work.index, "b1", &place)
               && place.page == 3UL && place.table[0] == '\0', "no table");
    check_cond(state, !cp_import_locate(text, len, &g_work.index, "a1", &place),
               "an identifier on two pages is ambiguous");
    check_cond(state, !cp_import_locate(text, len, &g_work.index, "early",
               &place), "no page heading");
    check_cond(state, !cp_import_locate(text, len, &g_work.index, "n1", &place)
               && !cp_import_locate(text, len, &g_work.index, "zz", &place)
               && !cp_import_locate(text, len, &g_work.index, "", &place),
               "unknown identifiers");
}

/* Return the page of an element below "## Page 2" and one more line. */
static unsigned long page_after(const char *line)
{
    CpImportPlace place = {0};
    int length = snprintf(g_text, sizeof g_text,
                          "## Page 2\n%s\n{{row:x1 table=t1}}\n", line);
    bool found = (bool)(length > 0
        && cp_import_index(g_text, (size_t)length, &g_work.index)
        && cp_import_locate(g_text, (size_t)length, &g_work.index, "x1",
                            &place));
    return found ? place.page : 0UL;
}

/* A heading that names a page in another form makes the page unknown. The page
 * before it is never used for the elements after it. */
static void test_page_headings(TestState *state)
{
    static const char *const unknown[] = {"## Page 3 of 40", "## Page 3b",
        "## Page", "## Page three", "## Page 0", "## Page 1234567",
        "##  Page 3", "## Page  3", "## PAGE: 3", "### Page 3", "# Page 3",
        "## Page 3-4", " ## Page 3 of 40", "## **Page 3 of 40**",
        "# __Page__ 3b", "### `Page 3 of 40`", "## * _Page 3 of 40_",
        "## P**age** 3 of 40", "## **Page 3**"};
    static const char *const exact[] = {"## Page 3", "## Page 3 ",
        "## Page 3 \t ", "## Page 3\r", "## page 3"};
    static const char *const other[] = {"## Overview", "Page 3 of 40", "#",
        "| ## Page 3 |", "## **Pin** page 3",
        "**Page 3 of 40**"};
    for (size_t i = 0U; i < sizeof unknown / sizeof unknown[0]; ++i) {
        check_cond(state, page_after(unknown[i]) == 0UL, unknown[i]);
    }
    for (size_t i = 0U; i < sizeof exact / sizeof exact[0]; ++i) {
        check_cond(state, page_after(exact[i]) == 3UL, exact[i]);
    }
    for (size_t i = 0U; i < sizeof other / sizeof other[0]; ++i) {
        check_cond(state, page_after(other[i]) == 2UL, other[i]);
    }
}

static void test_regulator(TestState *state)
{
    const CpImportPart *part = &g_import.part;
    check_cond(state, load_fixture("regulator", "CPR330QN"), "read fixture");
    check_cond(state, convert(g_response) == NULL, "regulator converts");
    check_cond(state, part->pins.count == 9U && part->recommended.count == 2U
               && part->absolute_maximum.count == 1U, "regulator counts");
    check_cond(state, strcmp(part->pin_evidence, "Page 2, table b10001") == 0,
               "one table for all pins");
    check_cond(state, strcmp(part->absolute_maximum.items[0].evidence,
               "Page 3, table b10003, row c20001") == 0, "rating evidence");
    check_cond(state, part->absolute_maximum.items[0].min == -300000
               && part->absolute_maximum.items[0].max == 6000000
               && part->absolute_maximum.items[0].unit == CP_UNIT_V,
               "rating limits");
    check_cond(state, !part->package.has_terminals
               && count_code("lead_count_differs", NULL) == 1U,
               "the exposed pad is a gap");
    check_cond(state, count_code("dimension_unchecked", NULL) == 4U,
               "the quality mark of each dimension is visible");
    check_cond(state, g_import.findings.count == 5U, "no other finding");
}

typedef struct {
    const char *find;
    const char *with;
    const char *code;
    const char *subject;
    CpImportFindingKind kind;
} Edit;

static const Edit regulator_edits[] = {
    {"\"part_number\": \"CPR330QN\"", "\"part_number\": \"CPR330\"",
     "identity_conflict", "part_number", CP_IMPORT_FINDING_CONFLICT},
    {"\"manufacturer\": \"Copperline Test Parts\"", "\"manufacturer\": null",
     "identity_conflict", "manufacturer", CP_IMPORT_FINDING_CONFLICT},
    {"\"name\": \"FB\"", "\"name\": \"PG\"", "pin_table_conflict", "5",
     CP_IMPORT_FINDING_CONFLICT},
    {"\"etype\": \"input\"", "\"etype\": \"output\"", "pin_table_conflict",
     "1", CP_IMPORT_FINDING_CONFLICT},
    {"\"number\": \"9\"", "\"number\": \"10\"", "pin_table_conflict", "9",
     CP_IMPORT_FINDING_CONFLICT},
    {"\"number\": \"9\"", "\"number\": \"10\"", "pin_table_conflict", "10",
     CP_IMPORT_FINDING_CONFLICT},
    {"\"Pin Number\": 1,", "\"Pin Number\": \"1, 2\",", "pin_number_unusable",
     "pin_table[0]", CP_IMPORT_FINDING_CONFLICT},
    {"\"Pin Name\": \"EN\"", "\"Pin Name\": \"E\\u200bN\"",
     "pin_name_unusable", "pin_table[0]", CP_IMPORT_FINDING_MISSING},
    {"\"Pin Name\": \"EN\"", "\"Pin Name\": \"E\\u0007N\"",
     "pin_name_unusable", "pin_table[0]", CP_IMPORT_FINDING_MISSING},
    {"\"Pin Name\": \"EN\"", "\"Pin Name\": \"EN\\udb40\\udc41\"",
     "pin_name_unusable", "pin_table[0]", CP_IMPORT_FINDING_MISSING},
    {"\"Pin Name\": \"EN\"", "\"Pin Name\": {\"a\": 1}",
     "pin_name_unusable", "pin_table[0]", CP_IMPORT_FINDING_MISSING},
    {"\"Pin Type\": \"input\"", "\"Pin Type\": \"analog\"",
     "pin_type_unknown", "pin_table[0]", CP_IMPORT_FINDING_MISSING},
    {"\"Pin Type\": \"input\"", "\"Pin Type\": \"unspecified\"",
     "pin_type_unknown", "pin_table[0]", CP_IMPORT_FINDING_MISSING},
    {"\"row_uuid\": \"a10001\"", "\"row_uuid\": \"zz\"", NULL, NULL,
     CP_IMPORT_FINDING_NOTICE},
    {"\"table_uuid\": \"table:b10001\"", "\"table_uuid\": \"table:zz\"", NULL,
     NULL, CP_IMPORT_FINDING_NOTICE},
    {"\"f10001\"", "\"f19999\"", "evidence_unresolved", "package_information",
     CP_IMPORT_FINDING_MISSING},
    {"\"name\": \"Package / Case\"", "\"name\": \"Case\"",
     "package_name_missing", "package_information", CP_IMPORT_FINDING_MISSING},
    {"\"nom\": 0.5", "\"nom\": -0.5", "dimension_unusable", "package:pitch",
     CP_IMPORT_FINDING_MISSING},
    {"\"nom\": 0.5,\n      \"unit\": \"mm\"",
     "\"nom\": 0.5,\n      \"unit\": \"in\"", "dimension_unusable",
     "package:pitch", CP_IMPORT_FINDING_MISSING},
    {"\"value\": 8", "\"value\": 6", "lead_count_conflict",
     "package:leadCount", CP_IMPORT_FINDING_CONFLICT},
    {"\"uuid\": \"00000000", "\"uuid\": \"$(x)", "component_id_missing",
     "uuid", CP_IMPORT_FINDING_MISSING},
    {"\"max\": \"6\"", "\"max\": \"6 V\"", "number_not_plain",
     "absolute_maximum_ratings[0]", CP_IMPORT_FINDING_MISSING},
    {"\"max\": \"6\"", "\"max\": \"99999999999999999999\"",
     "number_not_plain", "absolute_maximum_ratings[0]", CP_IMPORT_FINDING_MISSING},
    {"\"name\": \"Output Current\"", "\"name\": \"\"", "parameter_unusable",
     "recommended_operating_conditions[1]", CP_IMPORT_FINDING_MISSING},
    {"\"condition\": \"25 degC ambient\"", "\"condition\": \"a\\u202eb\"",
     "condition_unusable", "recommended_operating_conditions[0]",
     CP_IMPORT_FINDING_MISSING},
    {"\"absolute_maximum_ratings\"", "\"absolute_maximum\"",
     "ratings_missing", "absolute_maximum_ratings", CP_IMPORT_FINDING_MISSING}};

/* Each damaged member gives one finding and never a guessed value. */
static void test_findings(TestState *state)
{
    check_cond(state, load_fixture("regulator", "CPR330QN"), "read fixture");
    size_t total = sizeof regulator_edits / sizeof regulator_edits[0];
    for (size_t i = 0U; i < total; ++i) {
        const Edit *e = &regulator_edits[i];
        bool ok = (bool)(replace_text(g_response, e->find, e->with)
                         && convert(g_text) == NULL);
        check_cond(state, ok, e->with);
        if (e->code == NULL) {
            /* The other identifier of the source still gives the page. */
            check_cond(state, g_import.findings.missing == 1U
                       && g_import.part.pin_evidence[0] != '\0', e->with);
            continue;
        }
        check_cond(state, count_code(e->code, e->subject) == 1U, e->with);
        check_cond(state, (e->kind == CP_IMPORT_FINDING_CONFLICT)
                   == (g_import.findings.conflicts > 0U), e->with);
    }
    bool edited = replace_text(g_response, "\"max\": \"6\"", "\"max\": \"6 V\"");
    check_cond(state, edited && convert(g_text) == NULL
               && !g_import.part.absolute_maximum.items[0].has_min,
               "one unusable limit removes both limits");
}

/* Two statements of one response that do not agree give a named conflict. A
 * member of a wrong kind gives a named gap. NULL is a valid near case. */
static const Edit contradictions[] = {
    {"\n    ]\n  }\n}", ",{\"number\":\"1\",\"name\":\"GND\"}\n    ]\n  }\n}",
     "pin_table_conflict", "1", CP_IMPORT_FINDING_CONFLICT},
    {"\"package_dimensions\": [", "\"package_dimensions\": ["
     "{\"k\":\"package:pitch\",\"nom\":0.65,\"unit\":\"mm\"},",
     "package_conflict", "package:pitch", CP_IMPORT_FINDING_CONFLICT},
    {"\"package_dimensions\": [", "\"package_dimensions\": ["
     "{\"k\":\"package:leadCount\",\"value\":10},",
     "package_conflict", "package:leadCount", CP_IMPORT_FINDING_CONFLICT},
    {"\"package_dimensions\": [", "\"package_dimensions\": ["
     "{\"k\":\"package:pitch\",\"nom\":0.5,\"unit\":\"mm\"},",
     NULL, NULL, CP_IMPORT_FINDING_NOTICE},
    {"\"package_information\": [", "\"package_information\": ["
     "{\"name\":\"Package / Case\",\"value\":\"SOIC-8\"},",
     "package_conflict", "Package / Case", CP_IMPORT_FINDING_CONFLICT},
    {"\"package\": \"QFN8\"", "\"package\": \"SOIC-8\"",
     "package_conflict", "metadata.package", CP_IMPORT_FINDING_CONFLICT},
    {"\"package\": \"QFN8\"", "\"package\": \"QFN-10, 3 x 3 mm\"",
     "package_conflict", "metadata.package", CP_IMPORT_FINDING_CONFLICT},
    {"\"package\": \"QFN8\"", "\"package\": \"QFN-8\"", NULL, NULL,
     CP_IMPORT_FINDING_NOTICE},
    {"\"package\": \"QFN8\"", "\"package\": \"8-QFN (3x3)\"", NULL, NULL,
     CP_IMPORT_FINDING_NOTICE},
    {"\"package\": \"QFN8\"", "\"package\": \"MO-220, SC-59, qfn8\"", NULL,
     NULL, CP_IMPORT_FINDING_NOTICE},
    {"\"package\": \"QFN8\"", "\"package\": \"8-QFN (3x3)\"",
     "package_name_partial", "8-QFN (3x3)", CP_IMPORT_FINDING_NOTICE},
    {"\"package\": \"QFN8\"", "\"package\": \"QFN-8\"",
     "package_name_spelling", "metadata.package", CP_IMPORT_FINDING_NOTICE},
    {"\"nom\": 0.5", "\"value\": 0.65, \"nom\": 0.5", "package_conflict",
     "package:pitch", CP_IMPORT_FINDING_CONFLICT},
    {"\"nom\": 0.5", "\"value\": \"0.50\", \"nom\": 0.5", NULL, NULL,
     CP_IMPORT_FINDING_NOTICE},
    {"\"value\": 8", "\"value\": 8, \"nom\": 10", "package_conflict",
     "package:leadCount", CP_IMPORT_FINDING_CONFLICT},
    {"\"nom\": 0.5,\n      \"unit\": \"mm\",\n      \"review\": \"unchecked\"",
     "\"nom\": 0.5, \"unit\": \"mm\"", "dimension_unchecked",
     "package:pitch", CP_IMPORT_FINDING_NOTICE},
    {"\"package_dimensions\": [", "\"package_dimensions\": ["
     "{\"k\":\"package:pitch\",\"nom\":0.5,\"unit\":\"mm\","
     "\"review\":\"checked\"},", "dimension_unchecked", "package:pitch",
     CP_IMPORT_FINDING_NOTICE},
    {"\"_package_information_figures\": [",
     "\"_package_information_figures\": [\"f10001\",",
     "evidence_more_sources", "package_information", CP_IMPORT_FINDING_NOTICE},
    {"\"package\": \"QFN8\"", "\"package\": null", NULL, NULL,
     CP_IMPORT_FINDING_NOTICE},
    {"\"pin_table\": [", "\"pin_table\": {\"a\": 1}, \"other\": [",
     "member_unusable", "pin_table", CP_IMPORT_FINDING_MISSING},
    {"\"pinout\": [", "\"pinout\": \"text\", \"other\": [",
     "member_unusable", "pinout", CP_IMPORT_FINDING_MISSING},
    {"\"cad_config\": {", "\"cad_config\": \"text\", \"other\": {",
     "member_unusable", "cad_config", CP_IMPORT_FINDING_MISSING},
    {"\"_warnings\": []", "\"_warnings\": {\"code\": \"x\"}",
     "member_unusable", "_warnings", CP_IMPORT_FINDING_MISSING},
    {"\"package_information\": [",
     "\"package_information\": 1, \"other\": [",
     "member_unusable", "package_information", CP_IMPORT_FINDING_MISSING},
    {"\"package_dimensions\": [",
     "\"package_dimensions\": {}, \"other\": [",
     "member_unusable", "package_dimensions", CP_IMPORT_FINDING_MISSING},
    {"\"absolute_maximum_ratings\": [",
     "\"absolute_maximum_ratings\": {}, \"other\": [",
     "member_unusable", "absolute_maximum_ratings", CP_IMPORT_FINDING_MISSING},
    {"\"absolute_maximum_ratings\": [",
     "\"absolute_maximum_ratings\": [\"6 V\",",
     "member_unusable", "absolute_maximum_ratings", CP_IMPORT_FINDING_MISSING},
    {"\"_package_information_figures\": [",
     "\"_package_information_figures\": {}, \"other\": [",
     "member_unusable", "_package_information_figures",
     CP_IMPORT_FINDING_MISSING}};

/* Each absent or unusable member of the draft has a named finding. */
static const Edit gaps[] = {
    {"\"value\": 8", "\"value\": \"8+1\"", "lead_count_missing",
     "package:leadCount", CP_IMPORT_FINDING_MISSING},
    {"\"k\": \"package:leadCount\"", "\"k\": \"x\"", "lead_count_missing",
     "package:leadCount", CP_IMPORT_FINDING_MISSING},
    {"\"k\": \"package:pitch\"", "\"k\": \"x\"", "dimension_missing",
     "package:pitch", CP_IMPORT_FINDING_MISSING},
    {"\"k\": \"package:bodyLength\"", "\"k\": \"x\"", "dimension_missing",
     "package:bodyLength", CP_IMPORT_FINDING_MISSING},
    {"\"k\": \"package:bodyWidth\"", "\"k\": \"x\"", "dimension_missing",
     "package:bodyWidth", CP_IMPORT_FINDING_MISSING},
    {"\"condition\": \"25 degC ambient\"", "\"condition\": \" \"",
     "condition_missing", "recommended_operating_conditions[0]",
     CP_IMPORT_FINDING_MISSING},
    {"\"condition\": \"25 degC ambient\"", "\"x\": 1", "condition_missing",
     "recommended_operating_conditions[0]", CP_IMPORT_FINDING_MISSING},
    {"\"revision\": 3", "\"revision\": null", "component_revision_missing",
     "revision", CP_IMPORT_FINDING_MISSING},
    {"\"revision\": 3", "\"revision\": \"3; approved\"",
     "component_revision_missing", "revision", CP_IMPORT_FINDING_MISSING},
    {"\"_status\": \"canonical\"", "\"_status\": \"overflow\"",
     "row_not_canonical", "recommended_operating_conditions[0]",
     CP_IMPORT_FINDING_NOTICE},
    {"\"_status\": \"canonical\"", "\"_status\": {}",
     "row_not_canonical", "recommended_operating_conditions[0]",
     CP_IMPORT_FINDING_NOTICE}};

static void check_edits(TestState *state, const Edit *edits, size_t count)
{
    for (size_t i = 0U; i < count; ++i) {
        const Edit *e = &edits[i];
        bool ok = (bool)(replace_text(g_response, e->find, e->with)
                         && convert(g_text) == NULL);
        check_cond(state, ok, e->with);
        /* The lead count of the fixture is always one known gap. */
        if (e->code == NULL) {
            check_cond(state, g_import.findings.missing == 1U
                       && g_import.findings.conflicts == 0U, e->with);
            continue;
        }
        check_cond(state, count_code(e->code, e->subject) == 1U, e->with);
        check_cond(state, (e->kind == CP_IMPORT_FINDING_CONFLICT)
                   == (g_import.findings.conflicts > 0U), e->with);
    }
}

static void test_visible_gaps(TestState *state)
{
    const char *time = "2026-10-11T10:53:51.925558+00:00";
    check_cond(state, load_fixture("regulator", "CPR330QN"), "read fixture");
    check_edits(state, contradictions,
                sizeof contradictions / sizeof contradictions[0]);
    check_edits(state, gaps, sizeof gaps / sizeof gaps[0]);
    bool edited = replace_text(g_response, "\"revision\": 3",
        "\"revision\": \"2026-10-11T10:53:51.925558+00:00\"");
    check_cond(state, edited && convert(g_text) == NULL
               && strcmp(g_import.part.revision, time) == 0,
               "a time is a component revision");
}

/* A number of a pin is one number. A ball number is also one number. */
static void test_pin_numbers(TestState *state)
{
    static const char *const bad[] = {"5-8", "1/2", "7;8", "3&4", "1,2", "1+2",
        "1 2", "[1]", "1~4", "1..4", "1:4", "1to4", "(1)", "-"};
    static const char *const good[] = {"A1", "12", "EP", "AA10", "1A"};
    check_cond(state, load_fixture("regulator", "CPR330QN"), "read fixture");
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]
                                + sizeof good / sizeof good[0]; ++i) {
        bool refused = (bool)(i < sizeof bad / sizeof bad[0]);
        const char *number = refused ? bad[i]
                                     : good[i - sizeof bad / sizeof bad[0]];
        char member[64];
        (void)snprintf(member, sizeof member, "\"Pin Number\": \"%s\",",
                       number);
        bool ok = (bool)(replace_text(g_response, "\"Pin Number\": 1,", member)
                         && convert(g_text) == NULL);
        check_cond(state, ok && count_code("pin_number_unusable",
                   "pin_table[0]") == (refused ? 1U : 0U), number);
        check_cond(state, strcmp(g_import.part.pins.items[0].number,
                   refused ? "" : number) == 0, number);
    }
}

/* More gaps than the report can hold never hide a conflict. */
static void test_conflict_store(TestState *state)
{
    static const size_t sizes[] = {8U, 255U, 256U, 257U, 300U, 512U};
    for (size_t k = 0U; k < sizeof sizes / sizeof sizes[0]; ++k) {
        size_t pins = sizes[k];
        size_t at = (size_t)snprintf(g_text, sizeof g_text, "%s",
            "{\"metadata\":{},\"param_data\":{\"pin_table\":[");
        for (size_t i = 1U; i <= pins; ++i) {
            at += (size_t)snprintf(&g_text[at], sizeof g_text - at,
                "%s{\"Pin Number\":%zu,\"Pin Name\":\"A\"}",
                i == 1U ? "" : ",", i);
        }
        at += (size_t)snprintf(&g_text[at], sizeof g_text - at, "%s",
            "]},\"cad_config\":{\"pinout\":[");
        for (size_t i = 1U; i <= pins; ++i) {
            at += (size_t)snprintf(&g_text[at], sizeof g_text - at,
                "%s{\"number\":\"%zu\",\"name\":\"%s\"}",
                i == 1U ? "" : ",", i, i == pins ? "B" : "A");
        }
        (void)snprintf(&g_text[at], sizeof g_text - at, "%s", "]}}");
        char last[24];
        (void)snprintf(last, sizeof last, "%zu", pins);
        const CpImportFindings *f = &g_import.findings;
        check_cond(state, convert(g_text) == NULL, last);
        check_cond(state, count_code("pin_table_conflict", last) == 1U, last);
        check_cond(state, f->missing >= pins * 2U && f->conflicts == 3U
                   && f->count == f->missing + f->conflicts, last);
        check_cond(state, f->stored == (f->count < 256U ? f->count : 256U),
                   last);
    }
}

typedef struct {
    const char *find;
    const char *with;
    CpCompareStatus status;
    size_t not_compared;
} Compared;

/* One change of the response at a time against the written record. */
static const Compared comparisons[] = {
    {NULL, NULL, CP_COMPARE_AGREES, 0U},
    {"\"value\": 8", "\"value\": 9", CP_COMPARE_AGREES, 0U},
    {"\"value\": \"QFN8\"", "\"value\": \"QFN-8\"", CP_COMPARE_AGREES, 0U},
    {"\"max\": \"5.5\"", "\"max\": \"5.5 (note 1)\"", CP_COMPARE_PARTIAL, 1U},
    {"\"condition\": \"25 degC ambient\"", "\"condition\": \"\"",
     CP_COMPARE_PARTIAL, 1U},
    {"\"recommended_operating_conditions\": [",
     "\"recommended_operating_conditions\": [{\"name\":\"Extra\","
     "\"max\":\"1 x\",\"unit\":\"V\",\"condition\":\"c\"},",
     CP_COMPARE_PARTIAL, 1U},
    {"\"absolute_maximum_ratings\"", "\"x\"", CP_COMPARE_PARTIAL, 1U},
    {"\"Pin Type\": \"input\"", "\"Pin Type\": \"I\"", CP_COMPARE_AGREES, 0U},
    {"\"Pin Type\": \"input\"", "\"Pin Type\": \"S\"", CP_COMPARE_DIFFERS, 1U},
    {"\"Pin Type\": \"power_in\"", "\"Pin Type\": \"S\"",
     CP_COMPARE_PARTIAL, 1U},
    {"\"Pin Name\": \"IN\",\n        \"Pin Type\": \"power_in\"",
     "\"Pin Name\": \"VIN\",\"Pin Type\": \"S\"", CP_COMPARE_DIFFERS, 1U},
    {"\"value\": \"QFN8\"", "\"value\": \"8-QFN (3x3)\"",
     CP_COMPARE_PARTIAL, 1U},
    {"\"value\": \"QFN8\"", "\"value\": \"QFN-8, Wide\"",
     CP_COMPARE_PARTIAL, 1U},
    {"\"Pin Type\": \"power_out\"", "\"Pin Type\": \"output\"",
     CP_COMPARE_DIFFERS, 0U},
    {"\"Pin Type\": \"input\"", "\"Pin Type\": \"output\"",
     CP_COMPARE_DIFFERS, 0U},
    {"\"Package / Case\"", "\"x\"", CP_COMPARE_PARTIAL, 1U},
    {"\"package:pitch\"", "\"x\"", CP_COMPARE_PARTIAL, 1U},
    {"\"package:bodyWidth\"", "\"x\"", CP_COMPARE_PARTIAL, 1U},
    {"\"package:leadCount\"", "\"x\"", CP_COMPARE_PARTIAL, 1U},
    {"\"value\": \"QFN8\"", "\"value\": \"VSSOP-8\"", CP_COMPARE_DIFFERS, 0U},
    {"\"value\": 8", "\"value\": 7", CP_COMPARE_DIFFERS, 0U},
    {"\"max\": \"5.5\"", "\"max\": \"5.6\"", CP_COMPARE_DIFFERS, 0U}};

static void compare_one(TestState *state, const Compared *item,
                        const char *label)
{
    CpImportComparison result;
    cp_import_compare(&g_statement, &g_import.part, &g_record, &result,
                      &g_import.findings);
    check_cond(state, result.status == item->status, label);
    check_cond(state, result.not_compared == item->not_compared, label);
}

static void test_comparison(TestState *state)
{
    CpPartLoadError error;
    static const Compared agrees = {"", "", CP_COMPARE_AGREES, 0U};
    static const Compared partial = {"", "", CP_COMPARE_PARTIAL, 1U};
    check_cond(state, read_file("fixtures/part-evidence/records/regulator.json",
               g_text) && cp_part_record_load(g_text, strlen(g_text),
               &g_work.tree, &g_record, &g_issues, &error) == CP_PART_LOAD_OK
               && g_issues.count == 0U, "written record");
    check_cond(state, load_fixture("regulator", "CPR330QN"), "read fixture");
    (void)snprintf(g_statement.revision, sizeof g_statement.revision, "%s",
                   g_record.source_revision);
    (void)snprintf(g_statement.sha256, sizeof g_statement.sha256, "%s",
                   g_record.source_sha256);
    for (size_t i = 0U; i < sizeof comparisons / sizeof comparisons[0]; ++i) {
        const Compared *item = &comparisons[i];
        const char *label = item->with == NULL ? "no change" : item->with;
        bool ok = (bool)(item->with == NULL
            ? convert(g_response) == NULL
            : replace_text(g_response, item->find, item->with)
                && convert(g_text) == NULL);
        check_cond(state, ok, label);
        compare_one(state, item, label);
    }
    /* The same parameter at another condition is another limit. */
    check_cond(state, convert(g_response) == NULL, "regulator converts");
    CpPartRatings *known = &g_record.recommended;
    known->items[known->count] = known->items[known->count - 1U];
    (void)snprintf(known->items[known->count].conditions,
                   sizeof known->items[0].conditions, "%s", "85 degC ambient");
    known->count++;
    compare_one(state, &partial, "a limit at another condition");
    known->count--;
    g_statement.revision[0] = '\0';
    compare_one(state, &partial, "no document revision");
    (void)snprintf(g_statement.revision, sizeof g_statement.revision, "%s",
                   g_record.source_revision);
    g_statement.sha256[0] = '\0';
    compare_one(state, &partial, "no document hash");
    (void)snprintf(g_statement.sha256, sizeof g_statement.sha256, "%s",
                   g_record.source_sha256);
    compare_one(state, &agrees, "the full comparison again");
}

/* An unusable row stays visible also when another row confirms the statement. */
static void test_unusable_ratings(TestState *state)
{
    static const Compared partial = {"", "", CP_COMPARE_PARTIAL, 1U};
    CpImportRatings *rows = &g_import.part.recommended;
    for (size_t i = 0U; i < 4U; ++i) {
        static const char *const labels[] = {
            "a second row without a limit", "a second row without a condition",
            "a second row at another condition without a limit",
            "a second row without a parameter"};
        check_cond(state, convert(g_response) == NULL && rows->count > 0U,
                   labels[i]);
        CpImportRating *row = &rows->items[rows->count];
        *row = rows->items[rows->count - 1U];
        rows->count++;
        if (i == 0U || i == 2U) {
            row->has_min = false;
            row->has_max = false;
        }
        if (i == 1U) {
            row->conditions[0] = '\0';
        }
        if (i == 2U) {
            (void)snprintf(row->conditions, sizeof row->conditions, "%s",
                           "85 degC ambient");
        }
        if (i == 3U) {
            row->parameter[0] = '\0';
        }
        compare_one(state, &partial, labels[i]);
    }
}

typedef struct {
    const char *word;
    CpPinType type;
    const char *code;
} TypeCase;

/* A word of the service gives a type only when it has one meaning. The pinout
 * of the fixture has the type input for this pin and must not fill the gap. */
static void test_type_words(TestState *state)
{
    static const TypeCase cases[] = {
        {"I", CP_PIN_INPUT, NULL}, {"Input", CP_PIN_INPUT, NULL},
        {"O", CP_PIN_OUTPUT, NULL}, {"OUTPUT", CP_PIN_OUTPUT, NULL},
        {"I/O", CP_PIN_BIDIRECTIONAL, NULL},
        {"i/o", CP_PIN_BIDIRECTIONAL, NULL},
        {"Input/output", CP_PIN_BIDIRECTIONAL, NULL},
        {"NC", CP_PIN_NO_CONNECT, NULL},
        {"No connect", CP_PIN_NO_CONNECT, NULL},
        {"Not connected", CP_PIN_NO_CONNECT, NULL},
        {"Passive", CP_PIN_PASSIVE, NULL},
        {"Power_In", CP_PIN_POWER_IN, NULL},
        {"open_collector", CP_PIN_OPEN_COLLECTOR, NULL},
        {"power", CP_PIN_TYPE_NONE, "power_direction_unknown"},
        {"Power", CP_PIN_TYPE_NONE, "power_direction_unknown"},
        {"S", CP_PIN_TYPE_NONE, "power_direction_unknown"},
        {"supply", CP_PIN_TYPE_NONE, "power_direction_unknown"},
        {"P", CP_PIN_TYPE_NONE, "power_direction_unknown"},
        {"Ground", CP_PIN_TYPE_NONE, "power_direction_unknown"},
        {"analog", CP_PIN_TYPE_NONE, "pin_type_unknown"},
        {"I/", CP_PIN_TYPE_NONE, "pin_type_unknown"},
        {"Unspecified", CP_PIN_TYPE_NONE, "pin_type_unknown"},
        {"", CP_PIN_TYPE_NONE, "pin_type_unknown"}};
    check_cond(state, load_fixture("regulator", "CPR330QN"), "read fixture");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const TypeCase *item = &cases[i];
        char member[64];
        (void)snprintf(member, sizeof member, "\"Pin Type\": \"%s\"",
                       item->word);
        bool ok = (bool)(replace_text(g_response, "\"Pin Type\": \"input\"",
                                      member) && convert(g_text) == NULL);
        check_cond(state, ok && g_import.part.pins.items[0].type == item->type,
                   member);
        check_cond(state, count_code("power_direction_unknown", NULL)
                   + count_code("pin_type_unknown", NULL)
                   == (item->code == NULL ? 0U : 1U), member);
        check_cond(state, item->code == NULL
                   || count_code(item->code, "pin_table[0]") == 1U, member);
    }
}

typedef struct {
    const char *name;
    const char *type;
    const char *other;
    const char *etype;
    const char *functions;
    size_t conflicts;
} NameCase;

static const char *convert_name(const NameCase *item)
{
    (void)snprintf(g_text, sizeof g_text, "{\"uuid\":\"a\",\"metadata\":{},"
        "\"param_data\":{\"pin_table\":[{\"Pin Number\":1,\"Pin Name\":\"%s\","
        "\"Pin Type\":\"%s\"}]},\"cad_config\":{\"pinout\":[{\"number\":\"1\","
        "\"name\":\"%s\",\"etype\":\"%s\",\"functions\":%s}]}}", item->name,
        item->type, item->other, item->etype, item->functions);
    return convert(g_text);
}

/* The pinout has names for a symbol. Another spelling of one name is not a
 * conflict. Another name, sign or mark is one. */
static void test_pin_names(TestState *state)
{
    static const NameCase cases[] = {
        {"NC2", "NC", "NC_2", "no_connect", "[]", 0U},
        {"NC3", "NC", "NC_2", "no_connect", "[\"NC\"]", 0U},
        {"NC2", "NC", "NC", "no_connect", "[]", 0U},
        {"NC2", "NC", "VREF", "no_connect", "[]", 1U},
        {"NC2", "I/O", "NC_3", "bidirectional", "[]", 1U},
        {"PC13-TAMPER-RTC", "I/O", "PC13_TAMPER-RTC", "bidirectional", "[]", 0U},
        {"Vcc", "power", "VCC", "power_in", "[]", 0U},
        {"OUT A", "O", "OUT/A", "output", "[]", 0U},
        {"NRST", "I/O", "NRST_RESET", "bidirectional",
         "[\"NRST\",\"RESET\"]", 0U},
        {"NRST", "I/O", "NRST_RESET", "bidirectional", "[]", 1U},
        {"PA0-WKUP", "I/O", "PA0_WKUP_CTS", "bidirectional",
         "[\"PA0\",\"WKUP\",\"CTS\"]", 0U},
        {"PA0-WKUP2", "I/O", "PA0_WKUP_CTS", "bidirectional",
         "[\"PA0\",\"WKUP\",\"CTS\"]", 1U},
        {"PA1", "I/O", "PA10_CTS", "bidirectional", "[\"PA10\",\"CTS\"]", 1U},
        {"IN1+", "I", "IN1-", "input", "[\"IN1-\"]", 1U},
        {"IN1", "I", "IN1-", "input", "[\"IN1-\"]", 1U},
        {"-IN1", "I", "IN1", "input", "[]", 1U},
        {"RESET", "I", "~{RESET}", "input", "[]", 1U},
        {"RESET", "I", "RESET#", "input", "[]", 1U},
        {"RESET", "I", "R\\u0305ESET", "input", "[]", 1U},
        {"P1_1", "I/O", "P11", "bidirectional", "[]", 1U},
        {"P1_1", "I/O", "P1-1", "bidirectional", "[]", 0U},
        {"VSS_1", "S", "VSS", "power_in", "[\"VSS\"]", 0U},
        {"VSS", "S", "VSS_2", "power_in", "[]", 0U},
        {"OUT", "O", "OUT_2", "output", "[\"OUT\"]", 0U},
        {"OUT", "O", "OUT_2", "output", "[]", 1U},
        {"VSS_1", "S", "VSS_2", "power_in", "[]", 1U},
        {"VSS_A", "S", "VSS", "power_in", "[\"VSS\"]", 1U},
        {"IN_1", "I", "IN", "input", "[\"IN\"]", 1U},
        {"IN", "I", "OUT", "input", "[\"OUT\"]", 1U},
        {"EN", "I", "EN", "input", "[]", 0U},
        {"EN", "I", "EN", "output", "[]", 1U},
        {"EN", "I/O", "EN", "input", "[]", 1U},
        {"DIS", "O", "DIS", "open_collector", "[]", 0U},
        {"DIS", "O", "DIS", "passive", "[]", 1U},
        {"VIN", "I", "VIN", "power_in", "[]", 0U},
        {"VIN", "I", "VIN", "power_out", "[]", 1U}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const NameCase *item = &cases[i];
        check_cond(state, convert_name(item) == NULL, item->name);
        check_cond(state, count_code("pin_table_conflict", NULL)
                   == item->conflicts, item->name);
        check_cond(state, strcmp(g_import.part.pins.items[0].function,
                   item->name) == 0, "the draft keeps the name of the table");
    }
    check_cond(state, convert_name(&cases[32]) == NULL
               && count_code("pin_type_less_exact", "1") == 1U
               && g_import.part.pins.items[0].type == CP_PIN_OUTPUT,
               "a more exact type of the pinout is visible");
    const NameCase wrong = {"A", "I", "B", "input", "\"A\"", 1U};
    check_cond(state, convert_name(&wrong) == NULL
               && count_code("member_unusable", "functions") == 1U
               && count_code("pin_table_conflict", "1") == 1U,
               "functions of a wrong form");
    check_cond(state, convert("{\"metadata\":{},\"param_data\":{\"pin_table\":["
        "{\"Pin Number\":1,\"Pin Name\":\"IN1+\",\"Pin Type\":\"I\"},"
        "{\"Pin Number\":2,\"Pin Name\":\"IN1-\",\"Pin Type\":\"I\"}]},"
        "\"cad_config\":{\"pinout\":["
        "{\"number\":\"1\",\"name\":\"IN1-\",\"etype\":\"input\"},"
        "{\"number\":\"2\",\"name\":\"IN1+\",\"etype\":\"input\"}]}}") == NULL
        && count_code("pin_table_conflict", NULL) == 2U, "swapped names");
    check_cond(state, convert("{\"metadata\":{},\"param_data\":{},"
        "\"cad_config\":{\"pinout\":[{\"number\":\"1\",\"name\":\"IN\","
        "\"etype\":\"input\"}]}}") == NULL
        && count_code("pins_from_pinout", "pinout") == 1U,
        "pins of a pinout alone are visible");
}

/* Write rows with only a typical value, or with a limit. */
static const char *convert_rows(size_t count, bool repeated, const char *key)
{
    size_t at = (size_t)snprintf(g_text, sizeof g_text, "%s",
        "{\"metadata\":{},\"param_data\":{\"recommended_operating_conditions\":[");
    for (size_t i = 0U; i < count && at + 128U < sizeof g_text; ++i) {
        at += (size_t)snprintf(&g_text[at], sizeof g_text - at,
            "%s{\"name\":\"Voltage %zu\",\"%s\":%zu,\"unit\":\"V\","
            "\"_status\":\"canonical\"}", i == 0U ? "" : ",",
            repeated ? 0U : i, key, i + 1U);
    }
    (void)snprintf(&g_text[at], sizeof g_text - at, "]}}");
    return convert(g_text);
}

/* The service has one row for each variant of a part. A row that adds nothing
 * to the draft does not use the budget of the part record. */
static void test_repeated_rows(TestState *state)
{
    const CpImportRatings *rows = &g_import.part.recommended;
    static const size_t counts[] = {1U, 64U, 65U, 67U, 200U};
    for (size_t i = 0U; i < sizeof counts / sizeof counts[0]; ++i) {
        check_cond(state, convert_rows(counts[i], true, "typ") == NULL
                   && rows->count == 1U
                   && rows->repeated_rows == counts[i] - 1U
                   && count_code("typical_only", NULL) == 1U,
                   "repeated typical rows");
        const char *reason = convert_rows(counts[i], false, "typ");
        check_cond(state, counts[i] <= 64U ? reason == NULL
                   : reason != NULL && strcmp(reason, "limit_ratings") == 0,
                   "different typical rows");
        reason = convert_rows(counts[i], true, "max");
        check_cond(state, counts[i] <= 64U ? reason == NULL
                   && rows->count == counts[i]
                   : reason != NULL && strcmp(reason, "limit_ratings") == 0,
                   "a row with a limit is never dropped");
    }
    static const char *const others[] = {
        "{\"name\":\"B\",\"typ\":2,\"unit\":\"V\"}",
        "{\"name\":\"A\",\"typ\":2,\"unit\":\"mV\"}",
        "{\"name\":\"A\",\"typ\":2,\"unit\":\"V\",\"condition\":\"x\"}",
        "{\"name\":\"A\",\"typ\":2,\"unit\":\"V\",\"max\":3}",
        "{\"name\":\"A\",\"typ\":2,\"unit\":\"V\",\"min\":\"1 x\"}",
        "{\"name\":\"\",\"typ\":2,\"unit\":\"V\"}",
        "{\"name\":\"A\",\"typ\":2,\"unit\":\"?\"}"};
    for (size_t i = 0U; i < sizeof others / sizeof others[0]; ++i) {
        (void)snprintf(g_text, sizeof g_text, "{\"metadata\":{},\"param_data\":"
            "{\"recommended_operating_conditions\":[{\"name\":\"A\",\"typ\":1,"
            "\"unit\":\"V\"},%s]}}", others[i]);
        check_cond(state, convert(g_text) == NULL && rows->count == 2U
                   && rows->repeated_rows == 0U, others[i]);
    }
    check_cond(state, convert("{\"metadata\":{},\"param_data\":"
        "{\"recommended_operating_conditions\":[{\"name\":\"A\",\"typ\":1,"
        "\"unit\":\"V\"},{\"name\":\"A\",\"typ\":2,\"unit\":\"V\","
        "\"_dk\":{\"status\":\"mismatch\"}}]}}") == NULL
        && count_code("distributor_mismatch",
                      "recommended_operating_conditions[1]") == 1U,
        "the mark of a repeated row stays visible");
}

typedef struct {
    const char *table;
    const char *type;
    const char *pinout;
    const char *etype;
    const char *functions;
    size_t conflicts;
    size_t numbers;
    const char *spelled;
} RailCase;

/* Append one row for each name of a list with the separator |. */
static size_t add_rows(size_t at, const char *names, bool table,
                       const char *tail)
{
    size_t number = 1U;
    size_t from = 0U;
    for (size_t i = 0U; at < sizeof g_text; ++i) {
        if (names[i] != '|' && names[i] != '\0') {
            continue;
        }
        at += (size_t)snprintf(&g_text[at], sizeof g_text - at,
            "%s{\"%s\":\"%zu\",\"%s\":\"%.*s\",%s}",
            number == 1U ? "" : ",", table ? "Pin Number" : "number", number,
            table ? "Pin Name" : "name", (int)(i - from), &names[from], tail);
        number++;
        from = i + 1U;
        if (names[i] == '\0') {
            break;
        }
    }
    return at;
}

static const char *convert_rails(const RailCase *item)
{
    char tail[128];
    size_t at = (size_t)snprintf(g_text, sizeof g_text, "%s",
        "{\"metadata\":{},\"param_data\":{\"pin_table\":[");
    (void)snprintf(tail, sizeof tail, "\"Pin Type\":\"%s\"", item->type);
    at = add_rows(at, item->table, true, tail);
    at += (size_t)snprintf(&g_text[at], sizeof g_text - at, "%s",
                           "]},\"cad_config\":{\"pinout\":[");
    (void)snprintf(tail, sizeof tail, "\"etype\":\"%s\",\"functions\":%s",
                   item->etype, item->functions);
    at = add_rows(at, item->pinout, false, tail);
    (void)snprintf(&g_text[at], sizeof g_text - at, "%s", "]}}");
    return convert(g_text);
}

/* A name that is not exact must not be the name of another pin. Two rails that
 * become one name stay visible. */
static void test_rails(TestState *state)
{
    static const RailCase cases[] = {
        {"VDD|VDD_12", "S", "VDD_12|VDD", "power_in", "[]", 2U, 0U, NULL},
        {"VOUT|VOUT_2", "power_out", "VOUT_2|VOUT", "power_out", "[]", 2U, 0U,
         NULL},
        {"VDD|VDD_12", "power", "VDD|VDD", "power_in", "[\"VDD\"]", 1U, 0U,
         NULL},
        {"VDD|VDD", "power", "VDD|VDD_12", "power_in", "[]", 0U, 1U, NULL},
        {"VDD_12|VDD_33", "power", "VDD|VDD", "power_in", "[]", 0U, 2U, NULL},
        {"VSS_1|VSS_2", "S", "VSS|VSS", "power_in", "[\"VSS\"]", 0U, 2U, NULL},
        {"VSS_1|VSS_2", "S", "VSS|VSS_2", "power_in", "[]", 0U, 1U, NULL},
        {"GND|GND|GND", "ground", "GND|GND_2|GND_3", "power_in", "[\"GND\"]",
         0U, 2U, NULL},
        {"Vcc|Vcc", "power", "VCC|VCC", "power_in", "[]", 0U, 0U,
         "2 pins, first 1"},
        {"VDD_A|VDDA", "power", "VDDA|VDD_A", "power_in", "[]", 2U, 0U, NULL},
        {"TX|RX", "O", "RX|TX", "output", "[\"TX\",\"RX\"]", 2U, 0U, NULL},
        {"NC2|NC3", "NC", "NC|NC_2", "no_connect", "[\"NC\"]", 0U, 2U, NULL},
        {"A_B|C", "I", "A/B|C", "input", "[]", 0U, 0U, "1 pin, 1"},
        {"TX|RX", "NC", "RX|TX", "no_connect", "[\"TX\",\"RX\"]", 2U, 0U,
         NULL},
        {"A|B", "I", "A|B", "input", "[]", 0U, 0U, NULL}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const RailCase *item = &cases[i];
        check_cond(state, convert_rails(item) == NULL, item->table);
        check_cond(state, count_code("pin_table_conflict", NULL)
                   == item->conflicts, item->table);
        check_cond(state, count_code("pin_name_number_differs", NULL)
                   == item->numbers, item->table);
        check_cond(state, count_code("pin_name_spelling", item->spelled)
                   == (item->spelled == NULL ? 0U : 1U), item->table);
    }
    check_cond(state, convert("{\"metadata\":{},\"param_data\":{\"pin_table\":["
        "{\"Pin Number\":1,\"Pin Name\":\"A\",\"Pin Type\":\"I\","
        "\"sources\":[{\"row_uuid\":\"a\"},{\"row_uuid\":\"b\"}]}]}}") == NULL
        && count_code("evidence_more_sources", "pin_table") == 1U,
        "more sources of one pin are visible");
    const RailCase part = {"PA0|PA1", "I/O", "PA0_X|PA1_X", "bidirectional",
                           "[\"PA0\",\"PA1\",\"X\"]", 0U, 0U, NULL};
    check_cond(state, convert_rails(&part) == NULL
               && count_code("pin_name_from_functions", "2 pins, first 1")
                   == 1U, "a shorter name than the pinout is visible");
}

/* A supply pin is not a signal pin. */
static void test_supply_types(TestState *state)
{
    static const char *const words[] = {"power", "S", "Supply", "P", "ground"};
    static const char *const signals[] = {"no_connect", "input", "output",
        "bidirectional", "tri_state", "open_collector", "open_emitter", "free"};
    static const char *const powers[] = {"power_in", "power_out"};
    RailCase item = {"VX", "", "VX", "", "[]", 0U, 0U, NULL};
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        item.type = words[i];
        for (size_t k = 0U; k < sizeof signals / sizeof signals[0]; ++k) {
            item.etype = signals[k];
            check_cond(state, convert_rails(&item) == NULL
                       && count_code("pin_table_conflict", "1") == 1U,
                       signals[k]);
        }
        for (size_t k = 0U; k < sizeof powers / sizeof powers[0]; ++k) {
            item.etype = powers[k];
            check_cond(state, convert_rails(&item) == NULL
                       && count_code("pin_table_conflict", NULL) == 0U
                       && count_code("supply_pin_passive", NULL) == 0U,
                       powers[k]);
        }
        item.etype = "passive";
        check_cond(state, convert_rails(&item) == NULL
                   && count_code("pin_table_conflict", NULL) == 0U
                   && count_code("supply_pin_passive", "1") == 1U,
                   "a passive supply pin");
    }
    const RailCase other = {"VX", "open_collector", "VX", "output", "[]", 0U,
                            0U, NULL};
    check_cond(state, convert_rails(&other) == NULL
               && count_code("pin_type_less_exact", "1") == 1U,
               "a less exact type of the pinout is visible");
}

typedef struct {
    const char *left;
    const char *right;
    CpPackageMatch match;
} PackageCase;

static void test_package_names(TestState *state)
{
    static const PackageCase cases[] = {
        {"SOIC-8, 3.90mm Width", "SOIC-8, 5.30mm Width", CP_PACKAGE_DIFFERS},
        {"DFN-8 (2x2)", "DFN-8 (2x3)", CP_PACKAGE_DIFFERS},
        {"DFN-8 (2x3)", "DFN-8 (2x3x3)", CP_PACKAGE_DIFFERS},
        {"DFN-8 (2x2)", "DFN-10 (2x2)", CP_PACKAGE_DIFFERS},
        {"DFN-8, P0.5", "DFN-8, P0.65", CP_PACKAGE_DIFFERS},
        {"SOIC-8, 3.9 mm", "SOIC-8 3.90mm Width", CP_PACKAGE_SAME},
        {"DFN-8-1EP, 3 \xC3\x97 3 mm, P0.5", "dfn-8-1ep-3x3mm-p0.50mm",
         CP_PACKAGE_SAME},
        {"DFN-8 (2x3)", "8-DFN 3 X 2", CP_PACKAGE_SAME},
        {"DFN-8 3mmx3mm", "DFN-8 (3x3)", CP_PACKAGE_SAME},
        {"8-SOIC (0.154\", 3.90mm Width)", "SOIC-8, 3.9mm", CP_PACKAGE_SAME},
        {"8-SOIC (0.154\")", "SOIC-8, 3.9mm", CP_PACKAGE_SAME},
        {"8-SOIC (0.209 in)", "SOIC-8, 3.9mm", CP_PACKAGE_DIFFERS},
        {"SOIC-8, 3.9mm Width", "SOIC-8, 3.9mm Length", CP_PACKAGE_DIFFERS},
        {"SOIC-8, 3.9mm Width, P0.5", "SOIC-8, 3.9mm Length",
         CP_PACKAGE_DIFFERS},
        {"SOIC-8, 3.9mm Body Width", "SOIC-8, 3.90mm width", CP_PACKAGE_SAME},
        {"SOIC-8, 3.9mm Body", "SOIC-8, 3.9mm Height", CP_PACKAGE_SAME},
        {"SOIC-8, 3.9mm Width, 4.9mm Length", "SOIC-8 (4.9 x 3.9 mm)",
         CP_PACKAGE_SAME},
        {"SOIC-8, 3.9mm Width, 4.9mm Length",
         "SOIC-8, 3.9mm Length, 4.9mm Width", CP_PACKAGE_DIFFERS},
        {"8-SOIC (0.154\" Width, 3.90mm)", "SOIC-8, 3.9mm Length",
         CP_PACKAGE_DIFFERS},
        {"8-SOIC (0.154\", 3.90mm Width)", "SOIC-8, 3.9mm Length",
         CP_PACKAGE_DIFFERS},
        {"QFN8", "8-QFN (3x3)", CP_PACKAGE_PARTIAL},
        {"QFN8", "QFN-8", CP_PACKAGE_SAME},
        {"DFN-8 (2x2), P0.5", "DFN-8 (2x2)", CP_PACKAGE_PARTIAL},
        {"DFN-8, 0.5mm Pitch", "DFN-8 P0.5", CP_PACKAGE_SAME},
        {"SOT-23", "SOT-23-3", CP_PACKAGE_DIFFERS},
        {"SOT-23-3", "SOT-23-3-3", CP_PACKAGE_DIFFERS},
        {"SOIC-8, Wide", "SOIC-8, Narrow", CP_PACKAGE_DIFFERS},
        {"SOIC-8, Wide", "SOIC-8", CP_PACKAGE_PARTIAL},
        {"SOIC-8, Exposed Pad", "TSSOP-16, Exposed Pad", CP_PACKAGE_DIFFERS},
        {"TO-236-3, SC-59, SOT-23-3", "SOT-23-3", CP_PACKAGE_PARTIAL},
        {"SC-79, SOD-523", "SOD-523, SC-79", CP_PACKAGE_SAME},
        {"DPAK, TO-252", "DPAK", CP_PACKAGE_PARTIAL},
        {"TO-252, dpak", "DPAK", CP_PACKAGE_PARTIAL},
        {"DPAK, TO-252", "TO-252", CP_PACKAGE_PARTIAL},
        {"DPAK, TO-252", "D2PAK", CP_PACKAGE_DIFFERS},
        {"DPAK, TO-252", "PAK", CP_PACKAGE_DIFFERS},
        {"DPAK, TO-252", "DPAK, TO-263", CP_PACKAGE_DIFFERS},
        {"DPAK, TO-252", "", CP_PACKAGE_DIFFERS},
        {",,", "DPAK", CP_PACKAGE_DIFFERS},
        {"DFN-8 1.0000001mm", "DFN-8 1.0000002mm", CP_PACKAGE_DIFFERS},
        {"DFN-8 \xC2\xB5", "DFN-8", CP_PACKAGE_DIFFERS},
        {"3 x 3 mm", "3 x 3 mm", CP_PACKAGE_SAME},
        {"1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1x1 A",
         "1x1 A", CP_PACKAGE_DIFFERS}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const PackageCase *item = &cases[i];
        check_cond(state, cp_import_match_package(item->left, item->right)
                   == item->match, item->left);
        check_cond(state, cp_import_match_package(item->right, item->left)
                   == item->match, item->right);
    }
}

#define CASE_ROW(value, more) \
    "{\"name\":\"Package / Case\",\"value\":" value more "}"
#define DEVICE_ROW(value, more) \
    "{\"name\":\"Supplier Device Package\",\"value\":" value more "}"
#define ORDER_ROW(part, value) \
    "{\"Part Number\":" part ",\"Package / Case\":" value "}"
#define LONG_NAME "AAAAAAAAAABBBBBBBBBBCCCCCCCCCCDDDDDDDDDDEEEEEEEEEEFFFFFFFF"

typedef struct {
    const char *rows;
    const char *orders;
    const char *code;
    const char *subject;
    size_t count; /* The number of findings with this code. */
} OtherName;

/* The package data, the supplier device package and the ordering rows of the
 * requested part CPR330QN give package names. */
static const OtherName other_names[] = {
    {CASE_ROW("\"QFN8\"", ",\"_dk\":{\"status\":\"mismatch\",\"dk\":\"X\"}"),
     "[]", "distributor_mismatch", "package_information[0]", 1U},
    {DEVICE_ROW("\"QFN8\"", ",\"_dk\":{\"status\":\"mismatch\"}") ","
     CASE_ROW("\"QFN8\"", ",\"_dk\":{\"status\":\"mismatch\"}"),
     "[]", "distributor_mismatch", "package_information[1]", 2U},
    {CASE_ROW("\"QFN8\"", ",\"_dk\":{\"status\":\"agree\"}"), "[]",
     "distributor_mismatch", NULL, 0U},
    {CASE_ROW("\"QFN8\"", ",\"_dk\":{\"status\":\"ours_missing\"}"), "[]",
     "distributor_mismatch", NULL, 0U},
    {CASE_ROW("\"QFN8\"", ""), "[]", "distributor_mismatch", NULL, 0U},
    {CASE_ROW("\"QFN8\"", ",\"_status\":\"unmapped\""), "[]",
     "row_not_canonical", "package_information[0]", 1U},
    {CASE_ROW("\"QFN8\"", ",\"_status\":\"canonical\""), "[]",
     "row_not_canonical", NULL, 0U},
    {CASE_ROW("\"SOIC-8\"", ""), "[" ORDER_ROW("\"CPR330QN\"", "\"8-SOP-EP\"")
     "]", "package_name_other", "8-SOP-EP", 1U},
    {CASE_ROW("\"SOIC-8\"", ""), "[" ORDER_ROW("\"CPR330QN\"", "\"A-1\"") ","
     ORDER_ROW("\"CPR330\"", "\"B-1\"") "," ORDER_ROW("\"CPR330QN\"", "\"C-1\"")
     "," ORDER_ROW("\"CPR330QN\"", "\"A-1\"") "]", "package_name_other", "C-1",
     2U},
    {CASE_ROW("\"SOIC-8\"", ""), "[" ORDER_ROW("\"CPR330QNR\"", "\"A-1\"") ","
     ORDER_ROW("\"cpr330qn\"", "\"A-1\"") "," ORDER_ROW("null", "\"A-1\"")
     ",{\"Package / Case\":\"A-1\"},{}]", "package_name_other", NULL, 0U},
    {CASE_ROW("\"SOIC-8\"", ""), "[" ORDER_ROW("\" CPR330QN \"", "\"A-1\"")
     "]", "package_name_other", "A-1", 1U},
    {CASE_ROW("\"SOIC-8\"", ""), "[" ORDER_ROW("\"CPR330QN\"", "\"SOIC-8\"")
     "," ORDER_ROW("\"CPR330QN\"", "null") "]", "package_name_other", NULL, 0U},
    {CASE_ROW("\"SOIC-8\"", ""), "[" ORDER_ROW("\"CPR330QN\"", "\"8-SOIC\"")
     "]", "package_name_spelling", "ordering_information", 1U},
    {CASE_ROW("\"QFN8\"", ""), "[" ORDER_ROW("\"CPR330QN\"", "\"QFN8 (3x3)\"")
     "]", "package_name_partial", "QFN8 (3x3)", 1U},
    {CASE_ROW("\"SOIC-8\"", "") "," DEVICE_ROW("\"DDA\"", ""), "null",
     "package_name_other", "DDA", 1U},
    {CASE_ROW("null", "") "," DEVICE_ROW("\"SOT25\"", ""),
     "[" ORDER_ROW("\"CPR330QN\"", "\"SOT-23-5\"") "]", "package_name_other",
     "SOT25", 2U},
    {CASE_ROW("\"SOIC-8\"", ""), "[" ORDER_ROW("\"CPR330QN\"",
     "\"" LONG_NAME "1\xC3\x97" "345\"") "]", "package_name_other",
     LONG_NAME "1...", 1U},
    {CASE_ROW("\"SOIC-8\"", ""), "[" ORDER_ROW("\"CPR330QN\"",
     "\"A\\u202EB\"") "]", "member_unusable", "ordering_information", 1U},
    {CASE_ROW("\"SOIC-8\"", ""), "{\"Part Number\":\"CPR330QN\"}",
     "member_unusable", "ordering_information", 1U},
    {CASE_ROW("\"SOIC-8\"", ""), "[[],1," ORDER_ROW("[1]", "\"A-1\"") "]",
     "member_unusable", "ordering_information", 1U},
    {CASE_ROW("\"SOIC-8\"", ""), "[" ORDER_ROW("\"CPR330QN\"", "[\"A-1\"]") "]",
     "member_unusable", "ordering_information", 1U},
    {CASE_ROW("\"SOIC-8\"", "") "," DEVICE_ROW("{}", ""), "[]",
     "member_unusable", "Supplier Device Package", 1U}};

static const char *convert_names(const char *rows, const char *orders)
{
    (void)snprintf(g_text, sizeof g_text, "{\"metadata\":{},\"param_data\":"
                   "{\"package_information\":[%s],\"ordering_information\":%s}}",
                   rows, orders);
    return convert(g_text);
}

static void test_other_names(TestState *state)
{
    check_cond(state, load_fixture("regulator", "CPR330QN"), "read fixture");
    for (size_t i = 0U; i < sizeof other_names / sizeof other_names[0]; ++i) {
        const OtherName *item = &other_names[i];
        bool done = (bool)(convert_names(item->rows, item->orders) == NULL);
        check_cond(state, done && count_code(item->code, NULL) == item->count,
                   item->orders);
        check_cond(state, done && (item->count == 0U
                   || count_code(item->code, item->subject) == 1U), item->rows);
        check_cond(state, done && count_code("package_conflict", NULL) == 0U,
                   item->rows);
    }
    /* Many rows of other parts do not use the space of the import. */
    static char rows[600000];
    size_t at = (size_t)snprintf(rows, sizeof rows, "{\"metadata\":{},"
        "\"param_data\":{\"package_information\":[" CASE_ROW("\"SOIC-8\"", "")
        "],\"ordering_information\":[");
    for (size_t i = 0U; i < 10000U; ++i) {
        at += (size_t)snprintf(&rows[at], sizeof rows - at, "%s,",
                               ORDER_ROW("\"CPR330\"", "\"B-1\""));
    }
    (void)snprintf(&rows[at], sizeof rows - at, "%s]}}",
                   ORDER_ROW("\"CPR330QN\"", "\"A-1\""));
    check_cond(state, convert(rows) == NULL
               && count_code("package_name_other", NULL) == 1U
               && count_code("package_name_other", "A-1") == 1U,
               "rows of other parts");
}

typedef struct {
    const char *members; /* Members of param_data. */
    const char *code;
    const char *subject;
    size_t count; /* The number of findings with this code. */
} SectionCase;

static void test_sections(TestState *state)
{
    static const SectionCase cases[] = {
        {"\"thermal_characteristics\":[{\"name\":\"Operating Temperature\","
         "\"min\":-40,\"max\":85,\"unit\":\"C\"}],\"ordering_information\":["
         "{\"Part Number\":\"CPR330QN\",\"temperature_range\":\"-55 to 125\"}]",
         "section_not_read", "thermal_characteristics", 1U},
        {"\"electrical_characteristics\":[{}],\"others\":[],\"general\":[1],"
         "\"New Section\":[[]]", "section_not_read", "New Section", 3U},
        {"\"a\":[ \n],\"b\":{ },\"c\":null,\"d\":\"\",\"_e\":[1],\"$f\":[1],"
         "\"pin_table\":[{}],\"_sections\":[\"x\"]", "section_not_read", NULL,
         0U},
        {"\"a\":{\"b\":1}", "section_not_read", "a", 1U},
        {"\"a\":\"x\"", "section_not_read", "a", 1U},
        {"\"a\\u202Eb\":[1],\"a\\u0000b\":[1],\"\":[1]", "section_not_read",
         "other", 1U},
        {"\"" LONG_NAME "1234567\":[1]", "section_not_read",
         LONG_NAME "12...", 1U},
        {"\"_" LONG_NAME "1234567\":[1]", "section_not_read", NULL, 0U},
        {"\"pin_table\":[{\"_edited\":true}]", "row_edited_by_hand",
         "pin_table[0]", 1U},
        {"\"recommended_operating_conditions\":[{\"max\":1},{\"max\":2,"
         "\"_origin\":\"user\"}]", "row_edited_by_hand",
         "recommended_operating_conditions[1]", 1U},
        {"\"package_information\":[" CASE_ROW("\"A\"", ",\"_edited\":true") ","
         DEVICE_ROW("\"A\"", ",\"_edited\":false,\"_origin\":\"workbook\"")
         ",{\"name\":\"Land Pattern\",\"_edited\":true}]", "row_edited_by_hand",
         "package_information[0]", 1U},
        {"\"ordering_information\":[{\"Part Number\":\"CPR330QN\",\"_edited\":"
         "true},{\"Part Number\":\"CPR330\",\"_edited\":true}]",
         "row_edited_by_hand", "ordering_information", 1U}};
    check_cond(state, load_fixture("regulator", "CPR330QN"), "read fixture");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        const SectionCase *item = &cases[i];
        (void)snprintf(g_text, sizeof g_text,
                       "{\"metadata\":{},\"param_data\":{%s}}", item->members);
        bool done = (bool)(convert(g_text) == NULL);
        check_cond(state, done && count_code(item->code, NULL) == item->count,
                   item->members);
        check_cond(state, done && (item->count == 0U
                   || count_code(item->code, item->subject) == 1U),
                   item->members);
    }
    check_cond(state, convert("{\"metadata\":{},\"param_data\":{},"
        "\"package_dimensions\":[{\"k\":\"x\",\"_edited\":true},"
        "{\"k\":\"package:pitch\",\"_edited\":true}]}") == NULL
        && count_code("row_edited_by_hand", NULL) == 1U
        && count_code("row_edited_by_hand", "package_dimensions[1]") == 1U,
        "a changed dimension");
}

/* A name that only the metadata has is not one of two names. */
static void test_single_name(TestState *state)
{
    check_cond(state, convert("{\"metadata\":{\"package\":\"QFN8\"},"
        "\"param_data\":{}}") == NULL
        && count_code("package_name_other", "QFN8") == 1U, "one package name");
    for (size_t i = 0U; i < g_import.findings.stored; ++i) {
        const CpImportFinding *item = &g_import.findings.items[i];
        check_cond(state, strstr(item->message, "two different package") == NULL,
                   "no second package name");
    }
}

/* Many sections and many gaps of pins do not hide the first notices. */
static void test_full_notices(TestState *state)
{
    static const size_t counts[] = {39U, 40U, 41U, 200U};
    for (size_t i = 0U; i < sizeof counts / sizeof counts[0]; ++i) {
        size_t at = (size_t)snprintf(g_text, sizeof g_text, "%s",
            "{\"metadata\":{},\"param_data\":{\"package_information\":["
            CASE_ROW("\"SOIC-8\"", "") "," DEVICE_ROW("\"DDA\"", "") "],");
        for (size_t k = 0U; k < counts[i]; ++k) {
            at += (size_t)snprintf(&g_text[at], sizeof g_text - at,
                                   "\"a%zu\":[1],", k);
        }
        at += (size_t)snprintf(&g_text[at], sizeof g_text - at, "%s",
                               "\"pin_table\":[{}");
        for (size_t k = 0U; k < 200U; ++k) {
            at += (size_t)snprintf(&g_text[at], sizeof g_text - at, "%s",
                                   ",{}");
        }
        (void)snprintf(&g_text[at], sizeof g_text - at, "%s", "]}}");
        size_t named = counts[i] < 40U ? counts[i] : 40U;
        check_cond(state, convert(g_text) == NULL
                   && g_import.findings.count > g_import.findings.stored
                   && count_code("package_name_other", "DDA") == 1U
                   && count_code("section_not_read", "a0") == 1U
                   && count_code("section_not_read", "other")
                       == (counts[i] > 40U ? 1U : 0U)
                   && count_code("section_not_read", NULL)
                       == named + (counts[i] > 40U ? 1U : 0U),
                   "full findings keep the first notices");
    }
}

typedef struct {
    const char *rows;
    size_t notices;
} LimitCase;

static void test_open_limits(TestState *state)
{
    static const LimitCase cases[] = {
        {"{\"name\":\"VIN\",\"max\":5,\"unit\":\"V\"},"
         "{\"name\":\"vin\",\"max\":6,\"unit\":\"V\"}", 1U},
        {"{\"name\":\"VIN\",\"min\":1,\"max\":5,\"unit\":\"V\"},"
         "{\"name\":\"VIN\",\"max\":5,\"unit\":\"V\"}", 1U},
        {"{\"name\":\"VIN\",\"max\":5,\"unit\":\"V\"},"
         "{\"name\":\"VIN\",\"max\":5000,\"unit\":\"mV\"}", 0U},
        {"{\"name\":\"VIN\",\"max\":5,\"unit\":\"V\"},"
         "{\"name\":\"VOUT\",\"max\":6,\"unit\":\"V\"}", 0U},
        {"{\"name\":\"VIN\",\"max\":5,\"unit\":\"V\"},"
         "{\"name\":\"VIN\",\"max\":6,\"unit\":\"V\",\"condition\":\"x\"}", 0U},
        {"{\"name\":\"VIN\",\"max\":5,\"unit\":\"V\"},"
         "{\"name\":\"VIN\",\"typ\":6,\"unit\":\"V\"}", 0U}};
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        (void)snprintf(g_text, sizeof g_text, "{\"metadata\":{},\"param_data\":"
            "{\"absolute_maximum_ratings\":[%s]}}", cases[i].rows);
        check_cond(state, convert(g_text) == NULL
                   && count_code("limits_differ_without_condition", NULL)
                       == cases[i].notices, cases[i].rows);
    }
    check_cond(state, convert_rows(3U, true, "typ") == NULL
               && count_code("typical_rows_repeated",
                             "recommended_operating_conditions") == 1U,
               "repeated typical rows are visible");
}

/* A partial file that stays must not be called removed. */
static void test_output_error(TestState *state)
{
    memset(&g_import, 0, sizeof g_import);
    cp_import_output_error(&g_import, true);
    check_cond(state, g_import.error.status == CP_STATUS_INTERNAL
               && strstr(g_import.error.message, "was removed") != NULL
               && strstr(g_import.error.recovery, "No draft") != NULL,
               "a removed partial file");
    cp_import_output_error(&g_import, false);
    check_cond(state, g_import.error.status == CP_STATUS_INTERNAL
               && strstr(g_import.error.message, "stays") != NULL
               && strstr(g_import.error.recovery, "Delete") != NULL
               && strstr(g_import.error.recovery, "No draft") == NULL,
               "a partial file that stays");
}

static void test_refusals(TestState *state)
{
    static const char *const bad[] = {"{}", "{\"metadata\":{}}",
        "{\"metadata\":[],\"param_data\":{}}",
        "{\"metadata\":[{},{}],\"param_data\":{}}",
        "{\"metadata\":[1],\"param_data\":{}}",
        "{\"metadata\":{},\"param_data\":[]}"};
    for (size_t i = 0U; i < sizeof bad / sizeof bad[0]; ++i) {
        const char *reason = convert(bad[i]);
        check_cond(state, reason != NULL
                   && strcmp(reason, "unsupported_response") == 0, bad[i]);
    }
    size_t at = (size_t)snprintf(g_text, sizeof g_text, "%s",
        "{\"metadata\":{},\"param_data\":{\"pin_table\":[{}");
    for (size_t i = 0U; i < (size_t)CP_PART_MAX_PINS
                        && at + 8U < sizeof g_text; ++i) {
        at += (size_t)snprintf(&g_text[at], sizeof g_text - at, ",{}");
    }
    (void)snprintf(&g_text[at], sizeof g_text - at, "]}}");
    const char *reason = convert(g_text);
    check_cond(state, reason != NULL && strcmp(reason, "limit_pins") == 0,
               "too many pins");
}

static void test_amplifier(TestState *state)
{
    const CpImportRatings *maximum = &g_import.part.absolute_maximum;
    check_cond(state, load_fixture("amplifier", "CPA201DR"), "read fixture");
    check_cond(state, convert(g_response) == NULL, "amplifier converts");
    check_cond(state, g_import.part.pins.count == 8U
               && strcmp(g_import.part.pin_evidence, "Page 2, figure f20000")
                   == 0, "the pinout replaces an absent pin table");
    check_cond(state, g_import.part.recommended.items[1].unit == CP_UNIT_DEGC,
               "C of a temperature is a degree");
    check_cond(state, maximum->count == 4U && maximum->empty_rows == 1U,
               "an empty row is counted and not kept");
    check_cond(state, !maximum->items[1].has_max && !maximum->items[1].has_min,
               "a typical value is not a limit");
    check_cond(state, count_code("typical_only", NULL) == 1U
               && count_code("number_not_plain", NULL) == 1U
               && count_code("unit_unsupported", NULL) == 1U
               && count_code("distributor_mismatch", NULL) == 1U,
               "amplifier findings");
    check_cond(state, count_code("supplier_warning", "low_confidence_table")
               == 1U && count_code("supplier_warning", "other") == 1U,
               "only a plain warning code is shown");
    check_cond(state, g_import.part.package.has_terminals
               && g_import.part.package.terminals == 8U, "terminal count");
    bool edited = replace_text(g_response, "\"Ambient Temperature\"",
                               "\"Gate Charge\"");
    check_cond(state, edited && convert(g_text) == NULL
               && count_code("unit_unsupported",
                             "recommended_operating_conditions[1]") == 1U,
               "C of a charge is not a degree");
}

typedef struct {
    const char *text;
    CpUnit unit;
} UnitCase;

/* The spellings of the service become units of a part record. */
static void test_spellings(TestState *state)
{
    static const UnitCase cases[] = {
        {"\"unit\": \"\\u00b0C\"", CP_UNIT_DEGC},
        {"\"unit\": \"\\u2103\"", CP_UNIT_DEGC},
        {"\"unit\": \"\\u00b5A\"", CP_UNIT_UA},
        {"\"unit\": \"\\u03bcA\"", CP_UNIT_UA},
        {"\"unit\": \"k\\u03a9\"", CP_UNIT_KOHM},
        {"\"unit\": \"\\u2126\"", CP_UNIT_OHM},
        {"\"unit\": \" Ohm \"", CP_UNIT_OHM},
        {"\"unit\": \"C\"", CP_UNIT_NONE}};
    check_cond(state, load_fixture("regulator", "CPR330QN"), "read fixture");
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        bool ok = (bool)(replace_text(g_response, "\"unit\": \"V\"",
                                      cases[i].text)
                         && convert(g_text) == NULL);
        check_cond(state, ok && g_import.part.recommended.items[0].unit
                   == cases[i].unit, cases[i].text);
        check_cond(state, g_import.part.recommended.items[0].has_max
                   == (cases[i].unit != CP_UNIT_NONE), cases[i].text);
    }
    check_cond(state, convert("{\"metadata\":{},\"param_data\":{}}") == NULL
               && count_code("pin_table_missing", NULL) == 1U
               && count_code("ratings_missing", NULL) == 2U
               && g_import.part.pins.count == 0U, "a response without data");
    /* One source for the whole table replaces an absent source of a row. */
    check_cond(state, convert("{\"metadata\":{},\"param_data\":{\"pin_table\":"
        "[{\"Pin Number\":1}],\"_pin_table_sources\":[{\"element_id\":"
        "\"b10001\"}]}}") == NULL
        && strcmp(g_import.part.pin_evidence, "Page 2, table b10001") == 0,
        "the source of the whole table");
    check_cond(state, convert("{\"metadata\":{},\"param_data\":{\"pin_table\":"
        "[{\"Pin Number\":1}],\"_pin_table_sources\":[{\"element_id\":"
        "\"b10001\"},{\"element_id\":\"b10002\"}]}}") == NULL
        && count_code("evidence_more_sources", "pin_table") == 1U,
        "more sources of the pin table are visible");
}

static void test_run_guards(TestState *state)
{
    CpImportRequest request;
    CpSink sink;
    memset(&request, 0, sizeof request);
    cp_sink_buffer(&sink, g_text, sizeof g_text);
    check_cond(state, cp_part_import_run(NULL, &g_work, &g_import)
               == CP_STATUS_INTERNAL
               && cp_part_import_run(&request, &g_work, &g_import)
               == CP_STATUS_INTERNAL, "no request");
    check_cond(state, !cp_part_import_report_write(NULL, "", &sink)
               && !cp_part_import_draft_write(NULL, &sink), "no import");
    request.request_path = "fixtures/datasheets-md/regulator-request.json";
    request.as_of = "2026-02-30";
    request.max_age_days = 180U;
    check_cond(state, cp_part_import_run(&request, &g_work, &g_import)
               == CP_STATUS_INPUT
               && strcmp(g_import.error.reason, "invalid_value") == 0,
               "an invalid import date");
}

int main(void)
{
    TestState state = {0, 0};
    test_dates(&state);
    test_credentials(&state);
    test_filter(&state);
    test_anchors(&state);
    test_page_headings(&state);
    test_regulator(&state);
    test_findings(&state);
    test_visible_gaps(&state);
    test_pin_numbers(&state);
    test_conflict_store(&state);
    test_comparison(&state);
    test_unusable_ratings(&state);
    test_type_words(&state);
    test_pin_names(&state);
    test_repeated_rows(&state);
    test_rails(&state);
    test_supply_types(&state);
    test_package_names(&state);
    test_other_names(&state);
    test_sections(&state);
    test_single_name(&state);
    test_full_notices(&state);
    test_open_limits(&state);
    test_output_error(&state);
    test_refusals(&state);
    test_amplifier(&state);
    test_spellings(&state);
    test_run_guards(&state);
    if (state.failures != 0) {
        (void)fprintf(stderr, "%d of %d checks failed\n", state.failures,
                      state.checks);
        return 1;
    }
    (void)printf("part import: %d checks passed\n", state.checks);
    return 0;
}
