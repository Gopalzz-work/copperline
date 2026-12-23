#include <stdio.h>
#include <string.h>
#include "../src/text.h"
#include "../src/vary_run.h"

/* The reader of a study, its check against a bench, and the verdict. Each
 * negative test changes one text of a valid study or one result of a run that
 * passes. */
enum { TEXT_CAP = 262144 };

static int failures; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpJsonTree tree; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpVaryStudy study; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpBench bench; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpDeckCircuit circuit; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementsDocument document; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementsDocument unchanged; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementReport problems; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpVaryRun run; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpError error; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char source[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static char other[TEXT_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char hash[] = "fnv1a64:0123456789abcdef";

static const char valid[] =
    "{\"schema\":\"copperline.variation-study.v1\","
    "\"bench\":\"fnv1a64:0123456789abcdef\",\"test\":\"dc\","
    "\"operating_point\":\"worst_case\","
    "\"conditions\":[{\"name\":\"supply\",\"value\":5,\"unit\":\"V\"},"
    "{\"name\":\"ambient\",\"value\":25,\"unit\":\"degC\"}],"
    "\"parameters\":[{\"component\":\"R1\",\"unit\":\"kohm\",\"nominal\":10,"
    "\"min\":9.9,\"max\":10.1,\"distribution\":{\"kind\":\"normal\","
    "\"mean\":10.05,\"standard_deviation\":0.04},\"evidence\":\"Report 12\"},"
    "{\"component\":\"R2\",\"unit\":\"ohm\",\"nominal\":4700,\"min\":4690,"
    "\"max\":4747,\"distribution\":{\"kind\":\"uniform\"},"
    "\"evidence\":\"Data sheet\"}],"
    "\"correlation\":{\"assumption\":\"independent\",\"reason\":\"Two lots.\"},"
    "\"seed\":42,\"runs\":200,"
    "\"replay_tolerance\":{\"value\":0.01,\"unit\":\"mV\"}}";

static const char correlated[] =
    "{\"assumption\":\"correlated\",\"reason\":\"One reel.\","
    "\"pairs\":[{\"between\":[\"R1\",\"R2\"],\"coefficient\":0.8}]}";

static const char independent[] =
    "{\"assumption\":\"independent\",\"reason\":\"Two lots.\"}";

static void check(bool condition, const char *label, const char *detail)
{
    if (!condition) {
        failures++;
        if (fprintf(stderr, "FAIL %s: %s\n", label, detail) < 0) {
            failures++;
        }
    }
}

/* Text */

static void set_text(const char *text)
{
    check(cp_copy(source, sizeof source, text), "text", "too long");
}

/* Replace the first text of source. */
static void change(const char *from, const char *to)
{
    const char *at = strstr(source, from);
    CpText out;
    check(at != NULL, "no text to change", from);
    if (at == NULL) {
        return;
    }
    cp_text_init(&out, other, sizeof other);
    for (const char *p = source; p < at; ++p) {
        cp_text_char(&out, *p);
    }
    cp_text_add(&out, to);
    cp_text_add(&out, at + strlen(from));
    check(!out.failed, "text", "too long");
    set_text(other);
}

static bool read_source(void)
{
    cp_error_clear(&error);
    return cp_vary_study_read(source, strlen(source), &tree, &study, &error);
}

/* source is refused with this reason, and the message names the member. */
static void refused(const char *label, const char *reason, const char *member)
{
    check(!read_source(), label, "accepted");
    check(error.status == CP_STATUS_INPUT, label, "status");
    check(strcmp(error.reason, reason) == 0, label, error.reason);
    check(strstr(error.message, member) != NULL, label, error.message);
}

static void refuse(const char *from, const char *to, const char *reason,
                   const char *member)
{
    set_text(valid);
    change(from, to);
    refused(to[0] == '\0' ? from : to, reason, member);
}

/* Reader */

static void test_valid(void)
{
    set_text(valid);
    check(read_source(), "valid", error.message);
    check(study.parameter_count == 2U && study.condition_count == 2U
              && study.runs == 200U && study.seed == 42U
              && study.point == CP_OPERATING_WORST_CASE, "valid", "counts");
    check(study.parameters[0].kind == CP_VARY_NORMAL
              && study.parameters[0].mean.value_micro == 10050000
              && study.parameters[0].deviation.value_micro == 40000
              && study.parameters[0].deviation.unit == CP_UNIT_KOHM
              && study.parameters[1].kind == CP_VARY_UNIFORM
              && study.parameters[1].min.value_micro == INT64_C(4690000000)
              && study.parameters[1].min.unit == CP_UNIT_OHM, "valid",
          "parameters");
    check(!study.correlated && study.pair_count == 0U
              && study.review == CP_VARY_REVIEW_MISSING, "valid", "review");
    change(independent, correlated);
    check(read_source(), "correlated", error.message);
    check(study.correlated && study.pair_count == 1U
              && study.pairs[0].first == 0U && study.pairs[0].second == 1U
              && study.pairs[0].coefficient == 0.8, "correlated", "pair");
}

static void test_members(void)
{
    static const char *const names[] = {"schema", "bench", "test",
        "operating_point", "conditions", "parameters", "correlation", "seed",
        "runs", "replay_tolerance"};
    /* The first text of a parameter with this member. */
    static const char *const inner[][3] = {
        {"{\"component\":", "{\"component_\":", "parameters[0].component_"},
        {"\"unit\":\"kohm\"", "\"unit_\":\"kohm\"", "parameters[0].unit_"},
        {"\"nominal\":", "\"nominal_\":", "parameters[0].nominal_"},
        {"\"min\":", "\"min_\":", "parameters[0].min_"},
        {"\"max\":", "\"max_\":", "parameters[0].max_"},
        {"\"distribution\":", "\"distribution_\":",
         "parameters[0].distribution_"},
        {"\"evidence\":", "\"evidence_\":", "parameters[0].evidence_"},
        {"\"mean\":", "\"mean_\":", "distribution.mean_"},
        {"\"assumption\":\"independent\"",
         "\"assumption\":\"independent\",\"by\":1", "correlation.by"},
        {"\"value\":0.01", "\"value\":0.01,\"by\":1", "replay_tolerance.by"},
        {"{\"name\":", "{\"by\":1,\"name\":", "conditions[0].by"}};
    char from[64];
    char to[64];
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        CpText text;
        cp_text_init(&text, from, sizeof from);
        cp_text_char(&text, '"');
        cp_text_add(&text, names[i]);
        cp_text_add(&text, "\":");
        cp_text_init(&text, to, sizeof to);
        cp_text_add(&text, "\"x_");
        cp_text_add(&text, names[i]);
        cp_text_add(&text, "\":");
        refuse(from, to, "unknown_member", names[i]);
    }
    for (size_t i = 0U; i < sizeof inner / sizeof inner[0]; ++i) {
        refuse(inner[i][0], inner[i][1], "unknown_member", inner[i][2]);
    }
    refuse("\"runs\":200,", "", "missing_member", "runs");
    refuse("\"seed\":42,", "", "missing_member", "seed");
    refuse("\"evidence\":\"Report 12\"", "\"evidence\":\"  \"",
           "invalid_value", "parameters[0].evidence");
    refuse(",\"evidence\":\"Report 12\"", "", "missing_member", "evidence");
    refuse(",\"distribution\":{\"kind\":\"uniform\"}", "", "missing_member",
           "distribution");
    refuse("\"reason\":\"Two lots.\"", "\"reason\":\"\"", "invalid_value",
           "correlation.reason");
    refuse(",\"reason\":\"Two lots.\"", "", "missing_member", "reason");
    refuse("\"seed\":42", "\"seed\":42,\"seed\":42", "repeated_member",
           "seed");
    refuse("variation-study.v1", "variation-study.v2", "unsupported_schema",
           "schema");
    refuse("\"seed\":42", "\"seed\":42,\"limit\":3", "unknown_member",
           "limit");
    refuse("{\"schema\"", "[{\"schema\"", "malformed_json", "document");
    set_text("[]");
    refused("array", "malformed_member", "document");
}

static void test_budget(void)
{
    refuse("\"runs\":200", "\"runs\":0", "invalid_value", "runs");
    refuse("\"runs\":200", "\"runs\":1001", "limit_exceeded", "runs");
    refuse("\"runs\":200", "\"runs\":99999999999999999999",
           "limit_exceeded", "runs");
    refuse("\"runs\":200", "\"runs\":-1", "invalid_value", "runs");
    refuse("\"runs\":200", "\"runs\":2.0", "invalid_value", "runs");
    refuse("\"runs\":200", "\"runs\":2e2", "invalid_value", "runs");
    refuse("\"runs\":200", "\"runs\":null", "malformed_member", "runs");
    refuse("\"runs\":200", "\"runs\":\"200\"", "malformed_member", "runs");
    refuse("\"runs\":200", "\"runs\":NaN", "malformed_json", "");
    refuse("\"seed\":42", "\"seed\":-1", "invalid_value", "seed");
    refuse("\"seed\":42", "\"seed\":4.5", "invalid_value", "seed");
    refuse("\"seed\":42", "\"seed\":1e3", "invalid_value", "seed");
    refuse("\"seed\":42", "\"seed\":9007199254740992", "limit_exceeded",
           "seed");
    refuse("\"seed\":42", "\"seed\":18446744073709551617", "limit_exceeded",
           "seed");
    set_text(valid);
    change("\"seed\":42", "\"seed\":9007199254740991");
    change("\"runs\":200", "\"runs\":1000");
    check(read_source() && study.seed == UINT64_C(9007199254740991)
              && study.runs == 1000U, "largest budget", error.message);
    set_text(valid);
    change("\"seed\":42", "\"seed\":0");
    change("\"runs\":200", "\"runs\":1");
    check(read_source() && study.seed == 0U && study.runs == 1U,
          "smallest budget", error.message);
}

static void test_values(void)
{
    refuse("\"min\":9.9", "\"min\":0", "invalid_bounds", "parameters[0].min");
    refuse("\"min\":9.9", "\"min\":-9.9", "invalid_bounds", "min");
    refuse("\"max\":10.1", "\"max\":9.9", "invalid_bounds", "max");
    refuse("\"nominal\":10", "\"nominal\":10.2", "invalid_bounds", "nominal");
    refuse("\"nominal\":10", "\"nominal\":1e1", "invalid_value", "nominal");
    refuse("\"nominal\":10", "\"nominal\":\"10\"", "malformed_member",
           "nominal");
    refuse("\"nominal\":10", "\"nominal\":10.0000001", "invalid_value",
           "nominal");
    refuse("\"unit\":\"kohm\"", "\"unit\":\"k\"", "unknown_unit",
           "parameters[0].unit");
    refuse("\"min\":4690,\"max\":4747", "\"min\":4699.9995,\"max\":4700.000499",
           "coarse_unit", "parameters[1].unit");
    refuse("\"mean\":10.05", "\"mean\":10.2", "invalid_distribution", "mean");
    refuse("\"mean\":10.05", "\"mean\":9.8", "invalid_distribution", "mean");
    refuse("\"mean\":10.05,", "", "missing_member", "mean");
    refuse("_deviation\":0.04", "_deviation\":0", "invalid_distribution",
           "standard_deviation");
    refuse("_deviation\":0.04", "_deviation\":-0.04", "invalid_distribution",
           "standard_deviation");
    refuse("_deviation\":0.04", "_deviation\":0.000199",
           "invalid_distribution", "standard_deviation");
    refuse("_deviation\":0.04", "_deviation\":2.000001",
           "invalid_distribution", "standard_deviation");
    refuse("\"kind\":\"uniform\"", "\"kind\":\"lognormal\"",
           "unsupported_value", "distribution.kind");
    refuse("\"kind\":\"uniform\"", "\"kind\":\"uniform\",\"mean\":4700",
           "unknown_member", "distribution.mean");
    refuse("\"component\":\"R2\"", "\"component\":\"R1\"", "repeated_item",
           "parameters[1]");
    refuse("\"value\":0.01", "\"value\":-0.01", "invalid_value",
           "replay_tolerance");
    refuse("\"name\":\"ambient\"", "\"name\":\"supply\"", "repeated_item",
           "conditions[1]");
    refuse("\"worst_case\"", "\"worst\"", "unsupported_value",
           "operating_point");
    refuse("fnv1a64:0123456789abcdef", "0123456789abcdef", "invalid_value",
           "bench");
    set_text(valid);
    change("_deviation\":0.04", "_deviation\":0.0002");
    check(read_source(), "smallest deviation", error.message);
    set_text(valid);
    change("_deviation\":0.04", "_deviation\":2");
    change("\"mean\":10.05", "\"mean\":9.9");
    check(read_source(), "largest deviation", error.message);
    set_text(valid);
    change("\"min\":4690,\"max\":4747", "\"min\":4699.9995,\"max\":4700.0005");
    check(read_source(), "smallest range", error.message);
}

/* Correlation */

static void refuse_pairs(const char *pairs, const char *reason,
                         const char *member)
{
    set_text(valid);
    change(independent, correlated);
    change("[{\"between\":[\"R1\",\"R2\"],\"coefficient\":0.8}]", pairs);
    refused(pairs, reason, member);
}

static void test_correlation(void)
{
    refuse("\"independent\"", "\"unknown\"", "unsupported_value",
           "correlation.assumption");
    refuse("\"assumption\":\"independent\",", "", "missing_member",
           "assumption");
    refuse("\"reason\":\"Two lots.\"", "\"reason\":\"Two lots.\",\"pairs\":[]",
           "unknown_member", "correlation.pairs");
    refuse("\"independent\"", "\"correlated\"", "missing_member", "pairs");
    refuse_pairs("[]", "missing_item", "correlation.pairs");
    refuse_pairs("[{\"between\":[\"R1\",\"R2\"],\"coefficient\":1}]",
                 "invalid_correlation", "coefficient");
    refuse_pairs("[{\"between\":[\"R1\",\"R2\"],\"coefficient\":-1}]",
                 "invalid_correlation", "coefficient");
    refuse_pairs("[{\"between\":[\"R1\",\"R2\"],\"coefficient\":0}]",
                 "invalid_correlation", "coefficient");
    refuse_pairs("[{\"between\":[\"R1\",\"R3\"],\"coefficient\":0.5}]",
                 "invalid_correlation", "between[1]");
    refuse_pairs("[{\"between\":[\"R1\",\"R1\"],\"coefficient\":0.5}]",
                 "invalid_correlation", "between");
    refuse_pairs("[{\"between\":[\"R1\"],\"coefficient\":0.5}]",
                 "invalid_correlation", "between");
    refuse_pairs("[{\"between\":[\"R1\",\"R2\",\"R1\"],\"coefficient\":0.5}]",
                 "invalid_correlation", "between");
    refuse_pairs("[{\"between\":[\"R1\",\"R2\"],\"coefficient\":0.5},"
                 "{\"between\":[\"R2\",\"R1\"],\"coefficient\":0.5}]",
                 "invalid_correlation", "pairs[1]");
    /* Two parts follow a third one, and they are the opposite of each other. */
    set_text(valid);
    change(independent, correlated);
    change("}],\"correlation\"",
           "},{\"component\":\"R3\",\"unit\":\"kohm\",\"nominal\":1,"
           "\"min\":0.99,\"max\":1.01,\"distribution\":{\"kind\":\"uniform\"},"
           "\"evidence\":\"E\"}],\"correlation\"");
    change("\"coefficient\":0.8}",
           "\"coefficient\":0.9},{\"between\":[\"R1\",\"R3\"],\"coefficient\":0.9},"
           "{\"between\":[\"R2\",\"R3\"],\"coefficient\":-0.9}");
    refused("impossible set", "invalid_correlation", "correlation");
    change("\"coefficient\":-0.9", "\"coefficient\":0.9");
    check(read_source() && study.pair_count == 3U, "possible set",
          error.message);
}

/* Limits. The parameters are R1 to Rn, and the conditions are c0 to cn. */
static void make_large(size_t conditions, size_t parameters)
{
    CpText out;
    cp_text_init(&out, other, sizeof other);
    cp_text_add(&out, "\"conditions\":[");
    for (size_t i = 0U; i < conditions; ++i) {
        cp_text_add(&out, i == 0U ? "{\"name\":\"c" : ",{\"name\":\"c");
        cp_text_uint(&out, (unsigned long long)i);
        cp_text_add(&out, "\",\"value\":1,\"unit\":\"V\"}");
    }
    cp_text_add(&out, "],\"parameters\":[");
    for (size_t i = 0U; i < parameters; ++i) {
        cp_text_add(&out, i == 0U ? "{\"component\":\"R" : ",{\"component\":\"R");
        cp_text_uint(&out, (unsigned long long)i + 1ULL);
        cp_text_add(&out, "\",\"unit\":\"kohm\",\"nominal\":10,\"min\":9.9,"
            "\"max\":10.1,\"distribution\":{\"kind\":\"uniform\"},\"evidence\":\"E\"}");
    }
    cp_text_add(&out, "],\"correlation\":");
    cp_text_add(&out, independent);
    cp_text_add(&out, ",\"seed\":1,\"runs\":1,"
        "\"replay_tolerance\":{\"value\":0,\"unit\":\"V\"}}");
    check(!out.failed, "large study", "too long");
    set_text(valid);
    char *at = strstr(source, "\"conditions\"");
    if (at != NULL) {
        *at = '\0';
        check(cp_append(source, sizeof source, other), "large study",
              "too long");
    }
}

static void test_limits(void)
{
    make_large(2U, 16U);
    check(read_source() && study.parameter_count == 16U, "16 and 2",
          error.message);
    make_large(0U, 17U);
    refused("17 parameters", "limit_exceeded", "parameters[16]");
    make_large(3U, 16U);
    refused("16 and 3", "limit_exceeded", "parameters");
    make_large(12U, 6U);
    check(read_source() && study.condition_count == 12U, "6 and 12",
          error.message);
    make_large(13U, 1U);
    refused("13 conditions", "limit_exceeded", "conditions[12]");
    make_large(0U, 0U);
    refused("no parameter", "missing_item", "parameters");
}

/* Digest */

static void digest_of(char out[CP_SIM_HASH_CAP])
{
    check(read_source(), "digest", error.message);
    check(cp_copy(out, (size_t)CP_SIM_HASH_CAP, study.digest), "digest",
          "copy");
}

static void test_digest(void)
{
    static const char *const changes[][2] = {
        {"\"value\":5", "\"value\":5.0"}, {"\"min\":9.9", "\"min\":9.91"},
        {"\"seed\":42", "\"seed\":43"}, {"\"runs\":200", "\"runs\":201"},
        {"\"evidence\":\"Report 12\"", "\"evidence\":\"Report 13\""},
        {"\"kind\":\"uniform\"", "\"kind\":\"normal\",\"mean\":4700,\"standard_deviation\":9"},
        {"\"name\":\"ambient\"", "\"name\":\"ambien\""},
        {"Two lots.", "Two lots"},
        {"\"component\":\"R2\"", "\"component\":\"R3\""},
        {"\"operating_point\":\"worst_case\"", "\"operating_point\":\"nominal\""}};
    char first[CP_SIM_HASH_CAP];
    char next[CP_SIM_HASH_CAP];
    set_text(valid);
    digest_of(first);
    for (size_t i = 0U; i < sizeof changes / sizeof changes[0]; ++i) {
        set_text(valid);
        change(changes[i][0], changes[i][1]);
        digest_of(next);
        check(strcmp(first, next) != 0, "digest", changes[i][1]);
    }
    /* The layout has no effect. */
    set_text(valid);
    change("{\"schema\":", "\n{ \"schema\" :\t");
    change("\"seed\":42,", "\r\n  \"seed\": 42 ,\n");
    digest_of(next);
    check(strcmp(first, next) == 0, "digest", "white space");
    /* The order of a list has an effect. */
    set_text(valid);
    change("\"name\":\"supply\",\"value\":5,\"unit\":\"V\"",
           "\"name\":\"ambient\",\"value\":25,\"unit\":\"degC\"");
    change("},{\"name\":\"ambient\",\"value\":25,\"unit\":\"degC\"}",
           "},{\"name\":\"supply\",\"value\":5,\"unit\":\"V\"}");
    digest_of(next);
    check(strcmp(first, next) != 0, "digest", "order");
    /* A text that moves from one member to the next one is another study. */
    set_text(valid);
    change("\"evidence\":\"Report 12\"", "\"evidence\":\"Report 12DR\"");
    change("\"component\":\"R2\"", "\"component\":\"2\"");
    digest_of(next);
    check(strcmp(first, next) != 0, "digest", "moved text");
}

static void add_review(const char *digest, const char *date)
{
    char text[CP_ERROR_CAP];
    CpText out;
    cp_text_init(&out, text, sizeof text);
    cp_text_add(&out, "\"seed\":42,\"review\":{\"reviewer\":\"R. Example\",\"date\":\"");
    cp_text_add(&out, date);
    cp_text_add(&out, "\",\"digest\":\"");
    cp_text_add(&out, digest);
    cp_text_add(&out, "\"},");
    change("\"seed\":42,", text);
}

static void test_review(void)
{
    static const char *const dates[] = {"2026-02-29", "2026-13-01",
        "2026-00-10", "2026-04-31", "2026-4-1", "31.07.2026", "2100-02-29",
        "2026-07-00", "2026-07-311"};
    char digest[CP_SIM_HASH_CAP];
    char again[CP_SIM_HASH_CAP];
    set_text(valid);
    digest_of(digest);
    add_review(digest, "2026-07-31");
    digest_of(again);
    check(strcmp(digest, again) == 0, "review", "it changed the digest");
    check(study.review == CP_VARY_REVIEW_CURRENT, "review", "not current");
    /* Each change after the review makes it stale. */
    change("\"max\":10.1", "\"max\":10.100");
    check(read_source() && study.review == CP_VARY_REVIEW_STALE, "review",
          "not stale");
    set_text(valid);
    add_review(hash, "2024-02-29");
    check(read_source() && study.review == CP_VARY_REVIEW_STALE, "review",
          "another digest");
    for (size_t i = 0U; i < sizeof dates / sizeof dates[0]; ++i) {
        set_text(valid);
        add_review(digest, dates[i]);
        refused(dates[i], "invalid_value", "review.date");
    }
    set_text(valid);
    add_review("fnv1a64:12", "2026-07-31");
    refused("short digest", "invalid_value", "review.digest");
    set_text(valid);
    add_review(digest, "2026-07-31");
    change("\"reviewer\":\"R. Example\"", "\"reviewer\":\" \"");
    refused("no reviewer", "invalid_value", "review.reviewer");
    set_text(valid);
    add_review(digest, "2026-07-31");
    change("\"reviewer\":\"R. Example\",", "");
    refused("without reviewer", "missing_member", "reviewer");
    set_text(valid);
    change("\"seed\":42,", "\"seed\":42,\"review\":null,");
    refused("null review", "malformed_member", "review");
}

/* Bench */

static const char bench_text[] =
    "{\"schema\":\"copperline.circuit-bench.v1\",\"revision\":\"A\","
    "\"ground\":\"R2.2\",\"parts\":["
    "{\"reference\":\"R1\",\"path\":\"/a/1\",\"kind\":\"resistor\",\"tolerance_percent\":1},"
    "{\"reference\":\"R2\",\"path\":\"/a/2\",\"kind\":\"resistor\",\"tolerance_percent\":1},"
    "{\"reference\":\"R3\",\"path\":\"/a/3\",\"kind\":\"resistor\"},"
    "{\"reference\":\"C1\",\"path\":\"/a/4\",\"kind\":\"capacitor\",\"tolerance_percent\":5},"
    "{\"reference\":\"J1\",\"path\":\"/a/5\",\"kind\":\"omitted\",\"reason\":\"A connector.\"}],"
    "\"tests\":[{\"id\":\"dc\",\"requirement\":\"DIV-01\",\"method\":\"ngspice:dc\","
    "\"operating_points\":[\"worst_case\"],"
    "\"analysis\":{\"type\":\"operating_point\"},"
    "\"temperature\":{\"condition\":\"ambient\"},"
    "\"stimuli\":[{\"name\":\"vin\",\"kind\":\"voltage_source\",\"plus\":\"R1.1\","
    "\"minus\":\"ground\",\"value\":{\"condition\":\"supply\"}}],"
    "\"vary\":[\"R1\"],"
    "\"measure\":{\"function\":\"value\",\"voltage\":{\"plus\":\"R1.2\",\"minus\":\"ground\"}}},"
    "{\"id\":\"step\",\"requirement\":\"DIV-02\",\"method\":\"ngspice:step\","
    "\"analysis\":{\"type\":\"transient\",\"stop\":{\"value\":2,\"unit\":\"ms\"},"
    "\"step\":{\"value\":10,\"unit\":\"us\"}},"
    "\"stimuli\":[{\"name\":\"vin\",\"kind\":\"voltage_source\",\"plus\":\"R1.1\","
    "\"minus\":\"ground\",\"value\":{\"condition\":\"supply\"},\"step\":{"
    "\"from\":{\"value\":4,\"unit\":\"V\"},\"delay\":{\"value\":1,\"unit\":\"ms\"},"
    "\"rise\":{\"value\":1,\"unit\":\"us\"}}}],"
    "\"measure\":{\"function\":\"max\",\"voltage\":{\"plus\":\"R1.2\",\"minus\":\"ground\"}}}]}";

static const char requirements_text[] =
    "{\"schema\":\"copperline.requirements/1\",\"brief\":\"b\",\"requirements\":["
    "{\"id\":\"DIV-01\",\"sources\":[{\"reference\":\"b#1\",\"excerpt\":\"e\"}],\"subject\":\"OUT\","
    "\"measurement\":\"voltage\",\"limits\":{\"max\":{\"value\":3,\"unit\":\"V\"}},"
    "\"operating_points\":[{\"point\":\"nominal\",\"conditions\":["
    "{\"name\":\"supply\",\"min\":5,\"max\":5,\"unit\":\"V\"},"
    "{\"name\":\"ambient\",\"min\":25,\"max\":25,\"unit\":\"degC\"}]},"
    "{\"point\":\"worst_case\",\"conditions\":["
    "{\"name\":\"supply\",\"min\":4500,\"max\":5500,\"unit\":\"mV\"},"
    "{\"name\":\"ambient\",\"min\":-10,\"max\":70,\"unit\":\"degC\"}]}],"
    "\"verification\":[{\"name\":\"ngspice:dc\",\"kind\":\"simulation\",\"required_at\":[\"schematic\"]}],"
    "\"mandatory\":true},"
    "{\"id\":\"DIV-02\",\"sources\":[{\"reference\":\"b#2\",\"excerpt\":\"e\"}],\"subject\":\"OUT\","
    "\"measurement\":\"voltage\",\"limits\":{\"max\":{\"value\":3,\"unit\":\"V\"}},"
    "\"operating_points\":[{\"point\":\"worst_case\",\"conditions\":["
    "{\"name\":\"supply\",\"min\":3,\"max\":5,\"unit\":\"V\"}]}],"
    "\"verification\":[{\"name\":\"ngspice:step\",\"kind\":\"simulation\",\"required_at\":[\"schematic\"]}],"
    "\"mandatory\":true}]}";

static void make_basis(void)
{
    static const CpQuantity values[] = {{INT64_C(10000000), CP_UNIT_KOHM},
        {INT64_C(4700000), CP_UNIT_KOHM}, {INT64_C(1000000), CP_UNIT_KOHM},
        {INT64_C(100000000), CP_UNIT_NF}};
    cp_error_clear(&error);
    check(cp_bench_read(bench_text, sizeof bench_text - 1U, &tree, &bench,
                        &error), "bench", error.message);
    check(cp_requirements_load_report(requirements_text,
              sizeof requirements_text - 1U, &document, &problems)
              == CP_REQ_LOAD_OK, "requirements", problems.items[0].detail);
    unchanged = document;
    cp_zero_bytes(&circuit, sizeof circuit);
    for (size_t i = 0U; i < sizeof values / sizeof values[0]; ++i) {
        circuit.parts[i].used = true;
        circuit.parts[i].has_value = true;
        circuit.parts[i].value = values[i];
    }
}

static bool check_source(void)
{
    size_t test = 99U;
    const CpVaryBasis basis = {&bench, hash, &document.requirements, &circuit};
    check(read_source(), "study of a bench", error.message);
    const bool good = cp_vary_study_check(&study, &basis, &test, &error);
    check(!good || test < 2U, "study of a bench", "test");
    check(memcmp(&document, &unchanged, sizeof document) == 0,
          "study of a bench", "the requirements changed");
    return good;
}

static void mismatch(const char *from, const char *to, const char *reason,
                     const char *subject)
{
    set_text(valid);
    change(from, to);
    check(!check_source(), to, "accepted");
    check(error.status == CP_STATUS_INPUT
              && strcmp(error.reason, reason) == 0, to, error.reason);
    check(strstr(error.message, subject) != NULL, to, error.message);
}

static void test_basis(void)
{
    make_basis();
    set_text(valid);
    check(check_source(), "agrees", error.message);
    mismatch("fnv1a64:0123456789abcdef", "fnv1a64:0123456789abcdee",
             "bench_changed", "bench");
    mismatch("\"test\":\"dc\"", "\"test\":\"ac\"", "unknown_test", "test");
    mismatch("\"worst_case\"", "\"nominal\"", "unknown_operating_point",
             "operating_point");
    mismatch("\"worst_case\"", "\"transient\"", "unknown_operating_point",
             "operating_point");
    mismatch(",{\"name\":\"ambient\",\"value\":25,\"unit\":\"degC\"}", "",
             "missing_condition", "ambient");
    mismatch("[{\"name\":\"supply\"",
             "[{\"name\":\"load\",\"value\":1,\"unit\":\"A\"},{\"name\":\"supply\"",
             "unknown_condition", "conditions");
    mismatch("\"value\":5,\"unit\":\"V\"", "\"value\":5,\"unit\":\"A\"",
             "incompatible_unit", "supply");
    mismatch("\"value\":5,\"unit\":\"V\"", "\"value\":5.500001,\"unit\":\"V\"",
             "condition_outside_range", "supply");
    mismatch("\"value\":5,\"unit\":\"V\"", "\"value\":4.499999,\"unit\":\"V\"",
             "condition_outside_range", "supply");
    mismatch("\"component\":\"R2\"", "\"component\":\"R9\"",
             "unknown_component", "R9");
    mismatch("\"component\":\"R2\"", "\"component\":\"R3\"",
             "tolerance_not_stated", "R3");
    mismatch("\"component\":\"R2\"", "\"component\":\"J1\"",
             "unsupported_parameter", "J1");
    mismatch("\"component\":\"R2\"", "\"component\":\"C1\"",
             "incompatible_unit", "C1");
    mismatch("\"nominal\":4700", "\"nominal\":4701", "nominal_changed", "R2");
    mismatch("\"max\":10.1", "\"max\":10.100001", "bounds_outside_tolerance",
             "R1");
    mismatch("\"min\":9.9", "\"min\":9.899999", "bounds_outside_tolerance",
             "R1");
    mismatch("\"value\":0.01,\"unit\":\"mV\"", "\"value\":0.01,\"unit\":\"mA\"",
             "incompatible_unit", "replay_tolerance");
}

/* A smaller unit of a limit gives a smaller resolution. */
static void test_limits_unit(void)
{
    CpLimit limits;
    CpLimit out;
    cp_zero_bytes(&limits, sizeof limits);
    limits.has_min = true;
    limits.min.value_micro = INT64_C(900000000);
    limits.min.unit = CP_UNIT_UA;
    limits.has_max = true;
    limits.max.value_micro = 1100;
    limits.max.unit = CP_UNIT_A;
    check(cp_vary_limits(&limits, &out) && out.min.unit == CP_UNIT_UA
              && out.min.value_micro == INT64_C(900000000)
              && out.max.unit == CP_UNIT_UA
              && out.max.value_micro == INT64_C(1100000000), "units", "max");
    limits.min.value_micro = -900;
    limits.min.unit = CP_UNIT_A;
    limits.max.unit = CP_UNIT_MA;
    check(cp_vary_limits(&limits, &out) && out.min.unit == CP_UNIT_MA
              && out.min.value_micro == -900000
              && out.max.value_micro == 1100, "units", "min");
    limits.min.value_micro = INT64_MAX / 1000 + 1;
    check(!cp_vary_limits(&limits, &out), "units", "overflow");
    limits.has_max = false;
    check(cp_vary_limits(&limits, &out) && out.min.unit == CP_UNIT_A
              && out.min.value_micro == INT64_MAX / 1000 + 1, "units", "one");
    limits.has_min = false;
    check(!cp_vary_limits(&limits, &out), "units", "none");
    limits.has_min = true;
    limits.has_max = true;
    limits.max.unit = CP_UNIT_V;
    check(!cp_vary_limits(&limits, &out), "units", "dimension");
    /* The limit of the bench is in V. */
    make_basis();
    mismatch("\"value\":0.01,\"unit\":\"mV\"",
             "\"value\":0.000999,\"unit\":\"mV\"", "tolerance_too_small",
             "replay_tolerance");
    set_text(valid);
    change("\"value\":0.01,\"unit\":\"mV\"", "\"value\":0.001,\"unit\":\"mV\"");
    check(check_source(), "smallest tolerance", error.message);
    set_text(valid);
    change("\"value\":0.01,\"unit\":\"mV\"", "\"value\":0,\"unit\":\"mV\"");
    check(check_source(), "tolerance 0", error.message);
}

static void test_basis_parts(void)
{
    make_basis();
    /* The bench varies R1, so a study without it is not sufficient. */
    set_text(valid);
    change("\"component\":\"R1\",\"unit\":\"kohm\"",
           "\"component\":\"C1\",\"unit\":\"nF\"");
    change("\"nominal\":10,\"min\":9.9,\"max\":10.1",
           "\"nominal\":100,\"min\":99,\"max\":101");
    change("\"mean\":10.05", "\"mean\":100");
    check(!check_source() && strcmp(error.reason, "missing_parameter") == 0,
          "vary", error.reason);
    set_text(valid);
    circuit.parts[1].used = false;
    check(!check_source()
              && strcmp(error.reason, "unsupported_parameter") == 0,
          "not fitted", error.reason);
    make_basis();
    circuit.parts[1].value.value_micro = 0;
    check(!check_source()
              && strcmp(error.reason, "unsupported_parameter") == 0,
          "zero", error.reason);
    /* A circuit without a model has no values to compare, and no run. */
    check(cp_copy(circuit.problem, sizeof circuit.problem, "R1 has no value."),
          "problem", "copy");
    check(check_source(), "problem", error.message);
    /* A condition in its range can remove the step of the bench. */
    make_basis();
    set_text(valid);
    change("\"test\":\"dc\"", "\"test\":\"step\"");
    change(",{\"name\":\"ambient\",\"value\":25,\"unit\":\"degC\"}", "");
    check(check_source(), "step", error.message);
    change("\"value\":5,\"unit\":\"V\"", "\"value\":4,\"unit\":\"V\"");
    check(!check_source() && strcmp(error.reason, "unused_step") == 0,
          "no step", error.reason);
}

/* Verdict */

static void set_pass(CpVaryResult *item, int64_t value)
{
    item->state = CP_EVIDENCE_PASS;
    item->reason = CP_SIM_REASON_NONE;
    item->has_measured = true;
    item->measured.value_micro = value;
    item->measured.unit = CP_UNIT_V;
}

static void set_state(CpVaryResult *item, CpEvidenceState state,
                      CpSimReason reason)
{
    item->state = state;
    item->reason = reason;
    item->has_measured = false;
}

static void make_run(void)
{
    cp_zero_bytes(&run, sizeof run);
    run.study.runs = 100U;
    run.study.parameter_count = 3U;
    run.study.review = CP_VARY_REVIEW_CURRENT;
    run.status = CP_VARY_COMPLETE;
    run.corners = CP_EVIDENCE_PASS;
    run.corner_runs = 17U;
    run.executed = 100U;
    set_pass(&run.nominal, 2500000);
    for (size_t i = 0U; i < run.study.parameter_count; ++i) {
        set_pass(&run.sensitivity[i].low, 2510000);
        set_pass(&run.sensitivity[i].high, 2490000);
    }
    for (size_t i = 0U; i < run.study.runs; ++i) {
        set_pass(&run.samples[i], 2500000);
    }
}

static void verdict_is(const char *label, CpEvidenceState verdict,
                       bool complete)
{
    check(cp_vary_verdict(&run) == verdict, label, "verdict");
    check(cp_vary_complete(&run) == complete, label, "complete");
    make_run();
}

static void test_verdict_samples(void)
{
    make_run();
    verdict_is("all pass", CP_EVIDENCE_PASS, true);
    set_state(&run.samples[99], CP_EVIDENCE_NOT_CHECKED,
              CP_SIM_REASON_NOT_CONVERGED);
    verdict_is("no value", CP_EVIDENCE_NOT_CHECKED, false);
    set_state(&run.samples[99], CP_EVIDENCE_FAIL, CP_SIM_REASON_ABOVE_MAX);
    verdict_is("violation", CP_EVIDENCE_FAIL, true);
    set_state(&run.samples[99], CP_EVIDENCE_NOT_CHECKED,
              CP_SIM_REASON_NOT_RUN);
    verdict_is("not run", CP_EVIDENCE_NOT_CHECKED, false);
    set_state(&run.samples[0], CP_EVIDENCE_FAIL, CP_SIM_REASON_EVENT_MISSING);
    set_state(&run.samples[1], CP_EVIDENCE_NOT_CHECKED,
              CP_SIM_REASON_NOT_RUN);
    run.status = CP_VARY_CANCELLED;
    verdict_is("violation in a cancelled study", CP_EVIDENCE_FAIL, false);
    run.samples[5].has_measured = false;
    verdict_is("pass without a value", CP_EVIDENCE_NOT_CHECKED, false);
    run.study.runs = 0U;
    verdict_is("no sample", CP_EVIDENCE_NOT_CHECKED, false);
    /* A sample after the number of runs has no effect. */
    set_state(&run.samples[100], CP_EVIDENCE_FAIL, CP_SIM_REASON_ABOVE_MAX);
    verdict_is("other storage", CP_EVIDENCE_PASS, true);
}

static void test_verdict_others(void)
{
    make_run();
    set_state(&run.nominal, CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_TIMEOUT);
    verdict_is("nominal without a value", CP_EVIDENCE_NOT_CHECKED, false);
    set_state(&run.nominal, CP_EVIDENCE_FAIL, CP_SIM_REASON_BELOW_MIN);
    verdict_is("nominal violation", CP_EVIDENCE_FAIL, true);
    set_state(&run.sensitivity[2].high, CP_EVIDENCE_FAIL,
              CP_SIM_REASON_ABOVE_MAX);
    verdict_is("sensitivity violation", CP_EVIDENCE_FAIL, true);
    set_state(&run.sensitivity[1].low, CP_EVIDENCE_NOT_CHECKED,
              CP_SIM_REASON_NOT_CONVERGED);
    verdict_is("sensitivity without a value", CP_EVIDENCE_NOT_CHECKED, false);
    run.corners = CP_EVIDENCE_FAIL;
    run.corner_failures = 1U;
    verdict_is("failed corner", CP_EVIDENCE_FAIL, true);
    run.corners = CP_EVIDENCE_NOT_CHECKED;
    run.corner_open = 1U;
    verdict_is("open corner", CP_EVIDENCE_NOT_CHECKED, false);
    run.corners = CP_EVIDENCE_NOT_CHECKED;
    verdict_is("corners without a verdict", CP_EVIDENCE_NOT_CHECKED, true);
    run.corner_runs = 0U;
    verdict_is("no corner", CP_EVIDENCE_NOT_CHECKED, false);
    run.study.review = CP_VARY_REVIEW_MISSING;
    verdict_is("no review", CP_EVIDENCE_NOT_CHECKED, true);
    run.study.review = CP_VARY_REVIEW_STALE;
    verdict_is("stale review", CP_EVIDENCE_NOT_CHECKED, true);
    run.replay.state = CP_VARY_REPLAY_EQUAL;
    verdict_is("equal replay", CP_EVIDENCE_PASS, true);
    run.replay.state = CP_VARY_REPLAY_DIFFERENT;
    verdict_is("different replay", CP_EVIDENCE_NOT_CHECKED, true);
    run.replay.state = CP_VARY_REPLAY_INCOMPLETE;
    verdict_is("incomplete replay", CP_EVIDENCE_NOT_CHECKED, false);
    run.status = CP_VARY_TIME_LIMIT;
    verdict_is("time limit", CP_EVIDENCE_NOT_CHECKED, false);
}

static void test_counts(void)
{
    CpVaryCounts counts;
    make_run();
    set_state(&run.samples[0], CP_EVIDENCE_FAIL, CP_SIM_REASON_ABOVE_MAX);
    set_state(&run.samples[1], CP_EVIDENCE_FAIL, CP_SIM_REASON_EVENT_MISSING);
    set_state(&run.samples[2], CP_EVIDENCE_NOT_CHECKED,
              CP_SIM_REASON_EVENT_MISSING);
    set_state(&run.samples[3], CP_EVIDENCE_NOT_CHECKED,
              CP_SIM_REASON_NOT_CONVERGED);
    set_state(&run.samples[4], CP_EVIDENCE_NOT_CHECKED, CP_SIM_REASON_NOT_RUN);
    cp_vary_count(&run, &counts);
    check(counts.passed == 95U && counts.violated == 2U
              && counts.without_value == 2U && counts.not_run == 1U,
          "counts", "each sample is in one count");
}

static void test_rank(void)
{
    make_run();
    set_pass(&run.sensitivity[0].high, 2505000);
    set_pass(&run.sensitivity[1].high, 2530000);
    cp_vary_rank(&run);
    check(run.sensitivity[0].rank == 3U && run.sensitivity[1].rank == 1U
              && run.sensitivity[2].rank == 1U, "rank", "equal changes");
    check(run.sensitivity[1].change.value_micro == 20000
              && run.sensitivity[2].change.value_micro == -20000, "rank",
          "sign of a change");
    set_state(&run.sensitivity[1].low, CP_EVIDENCE_NOT_CHECKED,
              CP_SIM_REASON_NOT_CONVERGED);
    cp_vary_rank(&run);
    check(run.sensitivity[1].rank == 0U && !run.sensitivity[1].has_change
              && run.sensitivity[2].rank == 1U
              && run.sensitivity[0].rank == 2U, "rank", "missing value");
}

static void test_yield(void)
{
    CpVaryYield yield;
    make_run();
    check(cp_vary_yield(&run, &yield) && yield.reason == NULL
              && yield.estimate == 1000000 && yield.high == 1000000
              && yield.low > 963000 && yield.low < 964000, "yield",
          "100 of 100");
    /* A sample without a value lowers only the lower end. */
    set_state(&run.samples[0], CP_EVIDENCE_NOT_CHECKED,
              CP_SIM_REASON_NOT_CONVERGED);
    check(cp_vary_yield(&run, &yield) && yield.estimate == 990000
              && yield.high == 1000000 && yield.low < 963000, "yield",
          "without a value");
    set_state(&run.samples[0], CP_EVIDENCE_FAIL, CP_SIM_REASON_ABOVE_MAX);
    check(cp_vary_yield(&run, &yield) && yield.estimate == 990000
              && yield.high < 1000000, "yield", "violation");
    run.study.review = CP_VARY_REVIEW_STALE;
    check(cp_vary_yield(&run, &yield)
              && strcmp(yield.reason, "unreviewed") == 0, "yield", "review");
    run.blocked = true;
    check(cp_vary_yield(&run, &yield)
              && strcmp(yield.reason, "no_model") == 0, "yield", "no model");
    run.status = CP_VARY_CANCELLED;
    check(cp_vary_yield(&run, &yield)
              && strcmp(yield.reason, "cancelled") == 0, "yield", "cancelled");
    run.status = CP_VARY_TIME_LIMIT;
    check(cp_vary_yield(&run, &yield)
              && strcmp(yield.reason, "time_limit") == 0, "yield", "time");
}

int main(void)
{
    test_valid();
    test_members();
    test_budget();
    test_values();
    test_correlation();
    test_limits();
    test_digest();
    test_review();
    test_basis();
    test_basis_parts();
    test_limits_unit();
    test_verdict_samples();
    test_verdict_others();
    test_counts();
    test_rank();
    test_yield();
    if (failures == 0 && puts("PASS vary_study") < 0) {
        return 1;
    }
    return failures == 0 ? 0 : 1;
}
