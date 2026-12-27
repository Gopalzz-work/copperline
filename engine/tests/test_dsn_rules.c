#include "../src/dsn_match.h"
#include "../src/dsn_rules.h"
#include "../src/json_scan.h"
#include "../src/text.h"

#include <stdio.h>
#include <string.h>

/* The net class of a net. Each expected value is equal to the one of KiCad
 * 10.0.9 for the same project file. */

static CpDsnRules rules;
static CpError error;
static uint64_t steps = UINT64_MAX;
static int failures;

static void check(bool ok, const char *label)
{
    if (!ok) {
        (void)printf("FAIL %s (reason %s: %s)\n", label, error.reason, error.message);
        ++failures;
    }
}

typedef struct {
    const char *pattern;
    const char *name;
    CpDsnMatch match;
} Match;

#define YES CP_DSN_MATCH_YES
#define NO CP_DSN_MATCH_NO
#define UNKNOWN CP_DSN_MATCH_UNKNOWN

static const Match MATCHES[] = {
    /* Wildcards. */
    {"GND", "GND", YES}, {"GND", "gnd", NO}, {"GND", "GND1", NO}, {"GN", "GND", NO},
    {"*", "A", YES}, {"A*", "ABC", YES}, {"*C", "ABC", YES}, {"A*C*E", "ABCDE", YES},
    {"A*C*E", "ABCDF", NO}, {"*AB", "AAB", YES}, {"A?C", "ABC", YES}, {"A?C", "AC", YES},
    {"A**", "A", YES}, {"?", "\xC3\x84", YES}, {"*\xC3\x84*", "a\xC3\x84" "b", YES},
    {"/a/*", "/a/b/c", YES}, {"", "A", NO}, {"A?", "A", YES}, {"A?", "ABC", NO},
    /* Regular expressions. */
    {"A.C", "ABC", YES}, {"A.C", "AC", NO}, {"A.*", "A", YES}, {"A.+", "A", NO},
    {"A.+", "AB", YES}, {"AB?C", "AC", YES}, {"AB?C", "ABBC", YES}, {"AB+C", "ABBC", YES},
    {"AB+C", "AC", NO}, {"AB*C", "AC", YES}, {"^A.$", "AB", YES}, {"^A.$", "ABC", NO},
    {"(A|B)C", "BC", YES}, {"(A|B)C", "CC", NO}, {"(A|B|CD)E", "CDE", YES},
    {"(A|)B", "B", YES}, {"((A)B)+", "ABAB", YES}, {"((A)B)+", "ABA", NO},
    {"(AB)*C", "C", YES}, {"[A-C]1", "B1", YES}, {"[A-C]1", "D1", NO}, {"[^A-C]1", "D1", YES},
    {"[^A-C]1", "A1", NO}, {"[AC]1", "C1", YES}, {"[]A]1", "]1", YES}, {"[A-]1", "-1", YES},
    {"N\\d+", "N12", YES}, {"N\\d+", "NA", NO}, {"N\\w", "N_", YES}, {"N\\w", "N-", NO},
    {"A\\.B", "A.B", YES}, {"A\\.B", "AXB", NO}, {"A.+?", "AB", YES}, {"A{B", "A{B", YES},
    {"\xC3\x84+", "\xC3\x84\xC3\x84", YES}, {".", "\xC3\x84", YES},
    {"(A|B)C", "C", NO}, {"A(B)C", "AC", NO}, {"A(B)C", "ABC", YES}, {"(A)(B|C)", "AC", YES},
    {"(A|B)(C)", "BC", YES}, {"(A|B)(C)", "C", NO}, {"(A|B)(C)", "B", NO},
    {"[^]A]1", "B1", YES}, {"[^]A]1", "]1", NO}, {"[0.]1", "01", YES}, {"[A-Z]+", "AMZ", YES},
    {"\\w+", "azAZ09_", YES}, {"\\w", "A", YES}, {"\\w", "1", YES}, {"\\w", "-", NO},
    {"\\d+", "0189", YES}, {"\\w", "\xC3\x84", NO}, {"A$", "A", YES}, {"^A", "A", YES},
    {"((A*)*)*B", "AAAB", YES}, {"((A*)*)*B", "AAAC", NO}, {"[AB]1", "[1", NO},
    {"^A", "AB", NO}, {"A|", "B", UNKNOWN},
    /* These are not expressions, so that only the wildcards count. */
    {"+3V3", "+3V3", YES}, {"+3V3", "3V3", NO}, {"A)", "A)", YES}, {"A)", "A", NO},
    {"(A", "(A", YES}, {"(A", "A", NO}, {"[A", "A", NO}, {"[C-A]", "B", NO}, 
    /* A list of names in braces. */
    {"A{slash}B", "slash", YES}, {"A{}", "A", NO},
    {"~{RESET}", "~{RESET}", YES}, {"~{RESET}", "RESET", NO}, {"A{B}", "B", YES},
    {"A{B}", "A", NO}, {"~{A{B}}", "~{A{B}}", YES}, {"A{B} C", "B", YES}, {"A]{B}", "B", NO},
    {"[A{B}", "B", NO}, {"A B{C}", "C", NO},
    /* Forms that Copperline does not read. */
    {"D[0..7]", "D1", UNKNOWN}, {"A{B C}", "B", UNKNOWN}, {"A{2,}", "AA", UNKNOWN}, {"A{,2}", "AA", UNKNOWN}, {"A{ 2}", "AA", UNKNOWN},
    {"A B{2}", "A BB", UNKNOWN}, {"A B{,2}", "A BB", UNKNOWN}, {"A B{ 2}", "A BB", UNKNOWN},
    {"A{B}\"", "B", UNKNOWN}, {"\\ A{B}", "B", UNKNOWN},
    {"(*A)", "A", UNKNOWN}, {"A\\\xC3\x84", "A", UNKNOWN},
    {"A|B", "A", UNKNOWN}, {"A\\sB", "A B", UNKNOWN}, {"A\\1", "A", UNKNOWN},
    {"(?:A)", "A", UNKNOWN}, {"A^B", "A", UNKNOWN}, {"A$B", "A", UNKNOWN},
    {"VCC\\$", "VCC$", UNKNOWN}, {"A\\", "A$", UNKNOWN}, {"A\\", "A\\", YES},
    {"A\\\\\\", "A$", UNKNOWN}, {"A\\\\", "A\\", YES}, {"A\\\\$", "A\\", YES},
    {"A.++", "AB", UNKNOWN}, {"[\\d]", "1", UNKNOWN}, {"A{\"B\"}", "B", UNKNOWN}
};

static void test_matches(void)
{
    for (size_t i = 0U; i < sizeof MATCHES / sizeof MATCHES[0]; ++i) {
        const Match *one = &MATCHES[i];
        CpDsnMatch match = cp_dsn_match(one->pattern, one->name, &steps);
        if (match != one->match) {
            (void)printf("FAIL %s for %s gives %d\n", one->pattern, one->name, (int)match);
            ++failures;
        }
    }
    /* The limits. */
    static char longest[CP_DSN_PATTERN_CAP + 1];
    memset(longest, 'A', sizeof longest - 1U);
    check(cp_dsn_match(longest, "A", &steps) == UNKNOWN, "a pattern that is too long");
    longest[CP_DSN_PATTERN_CAP - 1] = '\0';
    check(cp_dsn_match(longest, longest, &steps) == YES, "the longest pattern");
    memset(longest, '(', 40U);
    memset(longest + 40, ')', 40U);
    longest[80] = '\0';
    check(cp_dsn_match(longest, "A", &steps) == UNKNOWN, "too many groups");
    /* A choice needs more states than the other signs. */
    memset(longest, '|', (size_t)CP_DSN_PATTERN_CAP - 1U);
    longest[0] = '(';
    longest[CP_DSN_PATTERN_CAP - 2] = ')';
    longest[CP_DSN_PATTERN_CAP - 1] = '\0';
    check(cp_dsn_match(longest, "A", &steps) == UNKNOWN, "too many states");
}

/* ---- Project files ----------------------------------------------------- */

#define PROJECT(version, classes, links, minimums) "{\"board\":{\"design_settings\":" \
    "{\"rules\":{" minimums "}}},\"net_settings\":{\"classes\":[" classes "]," \
    "\"meta\":{\"version\":" version "}," links "}}"
#define DEFAULT(priority) "{\"name\":\"Default\",\"clearance\":0.2,\"track_width\":0.25," \
    "\"via_diameter\":0.8,\"via_drill\":0.4,\"priority\":" priority "}"
#define PATTERNS(list) "\"netclass_patterns\":[" list "]"
#define PATTERN(net_class, pattern) "{\"netclass\":\"" net_class "\",\"pattern\":\"" pattern "\"}"

static bool read_text(const char *json)
{
    cp_error_clear(&error);
    return cp_dsn_rules_read(&rules, json, strlen(json), &error);
}

static void expect_net(const char *net, int32_t clearance, int32_t width, int32_t size, // NOLINT(bugprone-easily-swappable-parameters)
                       int32_t drill)
{
    CpDsnNetRule rule = {0, 0, 0, 0, false};
    bool ok = cp_dsn_rules_net(&rules, net, &rule, &steps, &error);
    if (!ok || rule.clearance != clearance || rule.track_width != width
        || rule.via_size != size || rule.via_drill != drill) {
        (void)printf("FAIL net %s: %d %d %d %d\n", net, (int)rule.clearance,
                     (int)rule.track_width, (int)rule.via_size, (int)rule.via_drill);
        ++failures;
    }
}

static void expect_reason(const char *json, const char *reason)
{
    check((bool)(!read_text(json) && cp_text_is(error.reason, reason)), json);
}

#define THREE "{\"name\":\"A\",\"clearance\":0.3,\"priority\":2}," \
    "{\"name\":\"B\",\"clearance\":0.5,\"track_width\":0.6,\"priority\":1}," \
    "{\"name\":\"C\",\"via_diameter\":1.2,\"priority\":1},"

static void test_classes(void)
{
    check(cp_dsn_rules_read(&rules, "", 0U, &error), "a new project");
    expect_net("A", 200000, 200000, 600000, 300000);
    expect_net("", 200000, 200000, 600000, 300000);
    check(read_text("{}"), "a project without net classes");
    expect_net("A", 200000, 200000, 600000, 300000);
    /* Each value comes from the class with the lowest priority that has it. */
    check(read_text(PROJECT("4", THREE DEFAULT("2147483647"),
                            PATTERNS(PATTERN("A", "N*") "," PATTERN("B", "*1") ","
                                     PATTERN("C", "*1") "," PATTERN("None", "X")), "")),
          "three classes");
    expect_net("N1", 500000, 600000, 1200000, 400000);
    expect_net("N2", 300000, 250000, 800000, 400000);
    expect_net("M2", 200000, 250000, 800000, 400000);
    expect_net("X", 200000, 250000, 800000, 400000);
    expect_net("", 200000, 250000, 800000, 400000);
    /* Before version 4, the order in the file is the priority. */
    check(read_text(PROJECT("3", THREE DEFAULT("0"),
                            "\"netclass_assignments\":{\"N\":\"B\",\"M\":[\"A\",\"C\"],"
                            "\"K\":\"\"},"
                            PATTERNS(PATTERN("A", "N") "," PATTERN("Default", "N")), "")),
          "an old project");
    expect_net("N", 300000, 600000, 800000, 400000);
    expect_net("M", 300000, 250000, 1200000, 400000);
    expect_net("K", 200000, 250000, 800000, 400000);
    /* The class "Default" with an order of its own, and a class without one. */
    check(read_text(PROJECT("5", "{\"name\":\"A\",\"clearance\":0.3},"
                            "{\"name\":\"B\",\"clearance\":0.4,\"priority\":5}," DEFAULT("3"),
                            PATTERNS(PATTERN("A", "N") "," PATTERN("Default", "?") ","
                                     PATTERN("B", "M")), "")), "a first class");
    expect_net("N", 300000, 250000, 800000, 400000);
    expect_net("M", 200000, 250000, 800000, 400000);
    /* The class of a net with a list in its name comes from the name in the list. */
    check(read_text(PROJECT("4", THREE DEFAULT("9"), PATTERNS(PATTERN("A", "N{slash}*") ","
                                                              PATTERN("B", "M*")), "")),
          "a net with a list");
    expect_net("N{slash}K", 300000, 250000, 800000, 400000);
    expect_net("M{slash}K", 500000, 600000, 800000, 400000);
    expect_net("N{}", 200000, 250000, 800000, 400000);
    CpDsnNetRule rule;
    check((bool)(!cp_dsn_rules_net(&rules, "N[0..3]", &rule, &steps, &error)
                 && cp_text_is(error.reason, "unsupported_net_pattern")), "a bus");
    check((bool)(read_text(PROJECT("4", DEFAULT("9"), PATTERNS(PATTERN("A", "x{2,}")), ""))
                 && !cp_dsn_rules_net(&rules, "xx", &rule, &steps, &error)
                 && cp_text_is(error.reason, "unsupported_net_pattern")), "a counted pattern");
}

/* An assignment is a complete name, not a pattern. A class without values, or a
 * class that is not in the project, is a class of the net too. */
static void test_links(void)
{
    check(read_text(PROJECT("4", THREE DEFAULT("9"),
                            "\"netclass_assignments\":{\"N*\":[\"A\"],\"M\":[]},"
                            PATTERNS(PATTERN("None", "K*") "," PATTERN("B", "slash")), "")),
          "assignments");
    expect_net("N*", 300000, 250000, 800000, 400000);
    expect_net("N1", 200000, 250000, 800000, 400000);
    expect_net("L{slash}1", 500000, 600000, 800000, 400000);
    expect_net("K{slash}1", 200000, 250000, 800000, 400000);
    /* Without patterns, the form of the name has no effect. */
    check(read_text(PROJECT("4", THREE DEFAULT("9"), PATTERNS(""), "")), "no patterns");
    expect_net("N[0..3]", 200000, 250000, 800000, 400000);
    check(read_text(PROJECT("4", "{\"name\":\"A\",\"clearance\":0.3,\"priority\":-1},"
                            "{\"name\":\"B\",\"clearance\":0.4,\"priority\":0},"
                            "{\"name\":\"Default\",\"clearance\":0,\"track_width\":0.25,"
                            "\"via_diameter\":0.8,\"via_drill\":0.4,\"priority\":9}",
                            PATTERNS(PATTERN("B", "N") "," PATTERN("A", "N")), "")),
          "a class before the first one");
    expect_net("N", 300000, 250000, 800000, 400000);
    expect_net("M", 0, 250000, 800000, 400000);
}

/* A net has a tuning profile when one of its classes or the class "Default" has one.
 * pcbnew 10.0.9 gives the same answers for these projects (GetEffectiveNetClass). */
static void test_tuning(void)
{
#define CLASS(name, priority, more) "{\"name\":\"" name "\",\"clearance\":0.2," \
    "\"track_width\":0.25,\"via_diameter\":0.8,\"via_drill\":0.4,\"priority\":" priority more "}"
#define PROFILE(name) ",\"tuning_profile\":\"" name "\""
    static const struct {
        const char *json;
        bool in_both;
        bool in_none;
    } cases[] = {
        {PROJECT("5", CLASS("A", "0", "") "," CLASS("B", "1", "") "," DEFAULT("9"),
                 PATTERNS(PATTERN("A", "N") "," PATTERN("B", "N")), ""), false, false},
        {PROJECT("5", CLASS("A", "0", PROFILE("P")) "," CLASS("B", "1", "") "," DEFAULT("9"),
                 PATTERNS(PATTERN("A", "N") "," PATTERN("B", "N")), ""), true, false},
        /* The class with the lower rank, also when the first class has an empty name. */
        {PROJECT("5", CLASS("A", "0", "") "," CLASS("B", "1", PROFILE("Q")) "," DEFAULT("9"),
                 PATTERNS(PATTERN("A", "N") "," PATTERN("B", "N")), ""), true, false},
        {PROJECT("5", CLASS("A", "0", PROFILE("")) "," CLASS("B", "1", PROFILE("Q")) ","
                 DEFAULT("9"), PATTERNS(PATTERN("A", "N") "," PATTERN("B", "N")), ""), true, false},
        {PROJECT("5", CLASS("A", "0", PROFILE("")) "," CLASS("B", "1", "") "," DEFAULT("9"),
                 PATTERNS(PATTERN("A", "N") "," PATTERN("B", "N")), ""), false, false},
        {PROJECT("5", CLASS("A", "0", "") "," CLASS("B", "1", PROFILE("")) ","
                 CLASS("Default", "9", PROFILE("R")),
                 PATTERNS(PATTERN("A", "N") "," PATTERN("B", "N")), ""), true, true}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpDsnNetRule both = {0, 0, 0, 0, false};
        CpDsnNetRule none = {0, 0, 0, 0, false};
        check((bool)(read_text(cases[i].json)
                     && cp_dsn_rules_net(&rules, "N", &both, &steps, &error)
                     && cp_dsn_rules_net(&rules, "M", &none, &steps, &error)
                     && both.tuned == cases[i].in_both && none.tuned == cases[i].in_none),
              cases[i].json);
    }
    CpDsnNetRule rule = {0, 0, 0, 0, true};
    check((bool)(cp_dsn_rules_read(&rules, "", 0U, &error)
                 && cp_dsn_rules_net(&rules, "N", &rule, &steps, &error) && !rule.tuned),
          "a new project has no tuning profile");
}

static void test_minimums(void)
{
    const CpDsnMinimums *least = &rules.minimums;
    check(cp_dsn_rules_read(&rules, "", 0U, &error), "a new project");
    check((bool)(least->clearance == 0 && least->track_width == 200000
                 && least->via_ring == 100000 && least->via_size == 500000
                 && least->hole_size == 300000 && least->hole_to_hole == 250000
                 && least->hole_clearance == 250000 && least->edge_clearance == 500000),
          "the minimums of a new project");
    check(read_text(PROJECT("4", DEFAULT("9"), PATTERNS(""),
                            "\"min_clearance\":0.3,\"min_track_width\":0.35,"
                            "\"min_via_annular_width\":0.1,\"min_via_diameter\":0.9,"
                            "\"min_through_hole_diameter\":0.5,\"min_hole_to_hole\":0.26,"
                            "\"min_hole_clearance\":0.27,\"min_copper_edge_clearance\":0.28")),
          "the minimums of a project");
    check((bool)(least->hole_to_hole == 260000 && least->hole_clearance == 270000
                 && least->edge_clearance == 280000), "the minimums");
    expect_net("A", 300000, 350000, 900000, 500000);
    /* Values outside the range, and the value of an old KiCad. */
    check(read_text(PROJECT("4", DEFAULT("9"), PATTERNS(""),
                            "\"min_clearance\":-1,\"min_track_width\":99,"
                            "\"min_via_annular_width\":-1,\"min_hole_to_hole\":10.1,"
                            "\"min_hole_clearance\":99,\"min_copper_edge_clearance\":-0.01")),
          "minimums outside the range");
    check((bool)(least->clearance == 0 && least->track_width == 200000
                 && least->via_ring == 500000 && least->hole_to_hole == 250000
                 && least->hole_clearance == 99000000
                 && least->edge_clearance == CP_DSN_NO_VALUE), "the replacements");
    /* The ring makes the via larger. */
    expect_net("A", 200000, 250000, 1400000, 400000);
}

static void test_bad_files(void)
{
    static const char *const invalid[] = {
        "{", "[", "x", "{\"net_settings\":{\"classes\":[{\"name\":\"A\\u0000\"}]}}"
    };
    for (size_t i = 0U; i < sizeof invalid / sizeof invalid[0]; ++i) {
        expect_reason(invalid[i], "invalid_project_file");
    }
    expect_reason(PROJECT("2", DEFAULT("0"), PATTERNS(""), ""), "unsupported_project_file");
    expect_reason(PROJECT("6", DEFAULT("0"), PATTERNS(""), ""), "unsupported_project_file");
    expect_reason("{\"net_settings\":{}}", "unsupported_project_file");
    expect_reason(PROJECT("4", DEFAULT("0") "," DEFAULT("0"), PATTERNS(""), ""),
                  "invalid_net_class");
    static const char *const parts[] = {
        PROJECT("4", "{\"name\":\"Default\",\"clearance\":0.2}", PATTERNS(""), ""),
        PROJECT("4", "{\"name\":\"Default\",\"track_width\":0.2,\"via_diameter\":0.6,"
                "\"via_drill\":0.3}", PATTERNS(""), ""),
        PROJECT("4", "{\"name\":\"Default\",\"clearance\":0.2,\"via_diameter\":0.6,"
                "\"via_drill\":0.3}", PATTERNS(""), ""),
        PROJECT("4", "{\"name\":\"Default\",\"clearance\":0.2,\"track_width\":0.2,"
                "\"via_drill\":0.3}", PATTERNS(""), ""),
        PROJECT("4", "{\"name\":\"Default\",\"clearance\":0.2,\"track_width\":0.2,"
                "\"via_diameter\":0.6}", PATTERNS(""), "")
    };
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0]; ++i) {
        expect_reason(parts[i], "invalid_net_class");
    }
    expect_reason(PROJECT("4", "{\"name\":\"A\",\"clearance\":-0.2}", PATTERNS(""), ""),
                  "invalid_net_class");
    expect_reason(PROJECT("4", DEFAULT("0.5"), PATTERNS(""), ""), "invalid_net_class");
    expect_reason(PROJECT("4", DEFAULT("2147483648"), PATTERNS(""), ""), "invalid_net_class");
    expect_reason(PROJECT("4", DEFAULT("99999999999"), PATTERNS(""), ""), "invalid_net_class");
    /* Other parts of the file have the same names. */
    check((bool)(read_text("{\"board\":{\"rules\":{\"min_clearance\":1}},\"classes\":["
                           DEFAULT("0") "," DEFAULT("0") "],\"net_settings\":{\"classes\":[["
                           "{\"name\":\"A\"}],{\"x\":1}],\"meta\":{\"version\":4},"
                           "\"netclass_patterns\":[{\"pattern\":\"A\"},{\"netclass\":\"A\"}],"
                           "\"netclass_assignments\":null,\"net_colors\":[true,false,\"A\",7]}}")
                 && rules.class_count == 0U && rules.link_count == 0U
                 && rules.minimums.clearance == 0), "the same names in other places");
}

/* Write a project with this number of classes and patterns, and names of this
 * length. */
static bool read_large(uint32_t classes, uint32_t patterns, uint32_t length) // NOLINT(bugprone-easily-swappable-parameters)
{
    static char json[4194304];
    CpText out;
    cp_text_init(&out, json, sizeof json);
    cp_text_add(&out, "{\"net_settings\":{\"meta\":{\"version\":4},\"classes\":[");
    for (uint32_t i = 0U; i < classes; ++i) {
        cp_text_add(&out, i == 0U ? "{\"name\":\"c" : ",{\"name\":\"c");
        cp_text_uint(&out, i);
        cp_text_add(&out, "\"}");
    }
    cp_text_add(&out, "],\"netclass_patterns\":[");
    for (uint32_t i = 0U; i < patterns; ++i) {
        cp_text_add(&out, i == 0U ? "{\"netclass\":\"c\",\"pattern\":\""
                                  : ",{\"netclass\":\"c\",\"pattern\":\"");
        for (uint32_t k = 0U; k < length; ++k) {
            cp_text_char(&out, 'n');
        }
        cp_text_add(&out, "\"}");
    }
    cp_text_add(&out, "]}}");
    cp_error_clear(&error);
    return (bool)(out.len < sizeof json && cp_dsn_rules_read(&rules, json, out.len, &error));
}

/* Open this number of arrays in the project. */
static bool read_deep(uint32_t depth)
{
    char json[4U * CP_JSON_SCAN_DEPTH_CAP];
    CpText out;
    cp_text_init(&out, json, sizeof json);
    cp_text_add(&out, "{\"x\":");
    for (uint32_t i = 1U; i < 2U * depth - 1U; ++i) {
        cp_text_char(&out, i < depth ? '[' : ']');
    }
    cp_text_char(&out, '}');
    return read_text(json);
}

static void test_limits(void)
{
    check(read_deep(CP_JSON_SCAN_DEPTH_CAP), "the deepest project");
    check((bool)(!read_deep((uint32_t)CP_JSON_SCAN_DEPTH_CAP + 1U)
                 && cp_text_is(error.reason, "invalid_project_file")), "a project that is too deep");
    check((bool)(read_large(CP_DSN_RULES_CLASSES, CP_DSN_RULES_LINKS, 1U)
                 && rules.class_count == (uint32_t)CP_DSN_RULES_CLASSES
                 && rules.link_count == (uint32_t)CP_DSN_RULES_LINKS), "the largest project");
    check((bool)(!read_large((uint32_t)CP_DSN_RULES_CLASSES + 1U, 1U, 1U)
                 && cp_text_is(error.reason, "limit_exceeded")), "too many classes");
    check((bool)(!read_large(1U, (uint32_t)CP_DSN_RULES_LINKS + 1U, 1U)
                 && cp_text_is(error.reason, "limit_exceeded")), "too many patterns");
    check((bool)(!read_large(1U, 6000U, 100U)
                 && cp_text_is(error.reason, "limit_exceeded")), "too much text");
}

/* Many patterns for a net need too much work, and then the project is refused. */
static void test_work(void)
{
    CpDsnNetRule rule;
    uint64_t left = 1000000U;
    check(read_large(1U, 2000U, 60U), "many patterns");
    check((bool)(cp_dsn_rules_net(&rules, "n", &rule, &left, &error) && left < 900000U
                 && left > 0U), "the work for a net");
    uint64_t used = 1000000U - left;
    left = used;
    check((bool)(!cp_dsn_rules_net(&rules, "n", &rule, &left, &error) && left == 0U
                 && cp_text_is(error.reason, "limit_exceeded")), "too much work");
    left = used + 1U;
    check((bool)(cp_dsn_rules_net(&rules, "n", &rule, &left, &error) && left == 1U),
          "sufficient work");
    /* A list of nets has a cost too, before it is compared. */
    left = 6U;
    check((bool)(cp_dsn_match("A{B}", "B", &left) == UNKNOWN && left == 0U), "a list");
    left = 7U;
    check((bool)(cp_dsn_match("A{B}", "B", &left) == YES && left == 1U), "a list");
    /* Also in the middle of a name or an expression. */
    static const Match slow[] = {
        {"*AAB", "AAAAAAAAAAAAAAAAAAAA", NO}, {"(A|A)*B", "AAAAAAAAAAAAAAAAAAAA", NO},
        {"[A-Z][A-Z]+", "AAAAAAAAAAAAAAAAAAAA", YES}, {"A*A", "AAAAAAAAAAAAAAAAAAAA", YES}
    };
    for (size_t i = 0U; i < sizeof slow / sizeof slow[0]; ++i) {
        left = 100000U;
        check(cp_dsn_match(slow[i].pattern, slow[i].name, &left) == slow[i].match,
              slow[i].pattern);
        used = 100000U - left;
        for (uint64_t given = 1U; given <= used; ++given) {
            left = given;
            CpDsnMatch match = cp_dsn_match(slow[i].pattern, slow[i].name, &left);
            check((bool)(match == UNKNOWN && left == 0U), slow[i].name);
        }
    }
}

/* L3 of the eighth review: a project with custom rules is known, and no other text hides them. */
static void test_custom(void)
{
    static const struct {
        const char *text;
        CpDsnCustomRules custom;
    } files[] = {
        {NULL, CP_DSN_CUSTOM_NONE}, {"", CP_DSN_CUSTOM_NONE}, {" \r\n\t", CP_DSN_CUSTOM_NONE},
        {"(version 1)", CP_DSN_CUSTOM_NONE}, {"(version 1)\r\n", CP_DSN_CUSTOM_NONE},
        {"# (rule x)\n ( version\n1 ) \n  # (rule y)", CP_DSN_CUSTOM_NONE},
        {"(version 1)\n(rule x (constraint clearance (min 1mm)))", CP_DSN_CUSTOM_NOT_USED},
        {"# a comment\n(rule x)", CP_DSN_CUSTOM_NOT_USED},
        {"#\n#\n\n(version 1)\n#\n(rule x)\n#", CP_DSN_CUSTOM_NOT_USED},
        {"(version 1) # (rule x)", CP_DSN_CUSTOM_NOT_USED},
        {"(rule x)", CP_DSN_CUSTOM_NOT_USED}, {"(version x)", CP_DSN_CUSTOM_NOT_USED},
        {"(version)", CP_DSN_CUSTOM_NOT_USED}, {"(version 1", CP_DSN_CUSTOM_NOT_USED},
        {"(version 1)(rule x)", CP_DSN_CUSTOM_NOT_USED}, {"(version 1))", CP_DSN_CUSTOM_NOT_USED},
        {"(version 1234567890123456789012345678901234567890)", CP_DSN_CUSTOM_NOT_USED}, {"x", CP_DSN_CUSTOM_NOT_USED},
        /* The first 32 characters look like a version. */
        {"(version 12345678901234567890123)(rule x)", CP_DSN_CUSTOM_NOT_USED}
    };
    for (size_t i = 0U; i < sizeof files / sizeof files[0]; ++i) {
        const char *text = files[i].text;
        check((bool)(cp_dsn_rules_read(&rules, "", 0U, &error)
                     && rules.custom == CP_DSN_CUSTOM_UNKNOWN), "nobody looked for custom rules");
        cp_dsn_rules_custom(&rules, text, text == NULL ? 0U : strlen(text));
        check(rules.custom == files[i].custom, text == NULL ? "no file" : text);
    }
    /* The length is the limit, not the end of the text. */
    cp_dsn_rules_custom(&rules, "(version 1)(rule x)", 11U);
    check(rules.custom == CP_DSN_CUSTOM_NONE, "the length of the file");
}

int main(void)
{
    test_custom();
    test_matches();
    test_classes();
    test_links();
    test_tuning();
    test_minimums();
    test_bad_files();
    test_limits();
    test_work();
    (void)printf("%s: %d failures\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
