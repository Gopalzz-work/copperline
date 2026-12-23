#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/requirements_cli.h"
#include "../src/requirements_input.h"
#include "../src/requirements_operation.h"

enum {
    CLI_TEST_MAX_ARGS = 1400,
    CLI_TEST_PATH_CAP = 512
};

typedef struct {
    uint64_t hash;
    size_t size;
} FileSig;

typedef struct {
    int failures;
    char out[CP_REQ_OP_JSON_CAP + 64U];
    char out2[CP_REQ_OP_JSON_CAP + 64U];
    char file_buf[CP_REQ_JSON_MAX_BYTES + 2U];
    char fixture_dir[CLI_TEST_PATH_CAP];
    char path[CLI_TEST_PATH_CAP];
    char *argv[CLI_TEST_MAX_ARGS];
} CliTestEnv;

static void copy_text(char *dst, size_t cap, const char *src)
{
    if (dst == NULL || cap == 0U) {
        return;
    }
    size_t i = 0U;
    while (i + 1U < cap && src != NULL && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static bool append_text(char *dst, size_t cap, size_t *used,
                        const char *src)
{
    if (dst == NULL || used == NULL || src == NULL || cap == 0U) {
        return false;
    }
    for (size_t i = 0U; src[i] != '\0'; ++i) {
        if (*used + 1U >= cap) {
            return false;
        }
        dst[*used] = src[i];
        *used = *used + 1U;
        dst[*used] = '\0';
    }
    return true;
}

static void check_cond(CliTestEnv *env, int condition, const char *label)
{
    if (condition == 0) {
        env->failures++;
        if (fputs("FAIL ", stderr) == EOF || fputs(label, stderr) == EOF
            || fputc('\n', stderr) == EOF) {
            env->failures++;
        }
    }
}

static void check_contains(CliTestEnv *env, const char *haystack,
                           const char *needle, const char *label)
{
    check_cond(env, strstr(haystack, needle) != NULL ? 1 : 0, label);
}

static bool join_fixture(CliTestEnv *env, const char *name)
{
    size_t used = 0U;
    env->path[0] = '\0';
    if (!append_text(env->path, sizeof env->path, &used, env->fixture_dir)
        || !append_text(env->path, sizeof env->path, &used, "/")
        || !append_text(env->path, sizeof env->path, &used, name)) {
        return false;
    }
    return true;
}

static bool file_signature(CliTestEnv *env, const char *path,
                           FileSig *signature)
{
    if (env == NULL || path == NULL || signature == NULL) {
        return false;
    }
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    size_t got = fread(env->file_buf, 1U, sizeof env->file_buf, file);
    bool bad = (bool)(ferror(file) != 0 || got == sizeof env->file_buf);
    if (fclose(file) != 0) {
        bad = true;
    }
    if (bad) {
        return false;
    }
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0U; i < got; ++i) {
        unsigned char byte = (unsigned char)env->file_buf[i];
        hash = (hash ^ (uint64_t)byte) * UINT64_C(1099511628211);
    }
    signature->hash = hash;
    signature->size = got;
    return true;
}

static int run_argv(CliTestEnv *env, int argc, char *out, size_t cap,
                    size_t *len_out)
{
    if (out == NULL || cap == 0U) {
        return -1;
    }
    FILE *stream = tmpfile();
    if (stream == NULL) {
        return -1;
    }
    int status = cp_requirements_cli_run(argc, env->argv, stream);
    if (fflush(stream) != 0 || fseek(stream, 0L, SEEK_SET) != 0) {
        if (fclose(stream) != 0) {
            return -1;
        }
        return -1;
    }
    size_t got = fread(out, 1U, cap - 1U, stream);
    bool bad = (bool)(ferror(stream) != 0);
    out[got] = '\0';
    if (len_out != NULL) {
        *len_out = got;
    }
    if (fclose(stream) != 0) {
        bad = true;
    }
    return bad ? -1 : status;
}

static int run_list(CliTestEnv *env, char *const *args, size_t count,
                    char *out, size_t cap, size_t *len_out)
{
    if (count == 0U || count >= (size_t)CLI_TEST_MAX_ARGS) {
        return -1;
    }
    for (size_t i = 0U; i < count; ++i) {
        env->argv[i] = args[i];
    }
    return run_argv(env, (int)count, out, cap, len_out);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static int run_fixture(CliTestEnv *env, const char *file,
                       char *const *opts, size_t opt_count,
                       char *out, size_t cap, size_t *len_out)
{
    if (!join_fixture(env, file)) {
        return -1;
    }
    env->argv[0] = "copperline";
    env->argv[1] = "check";
    env->argv[2] = "requirements";
    env->argv[3] = env->path;
    if (4U + opt_count >= (size_t)CLI_TEST_MAX_ARGS) {
        return -1;
    }
    for (size_t i = 0U; i < opt_count; ++i) {
        env->argv[4U + i] = opts[i];
    }
    return run_argv(env, (int)(4U + opt_count), out, cap, len_out);
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void expect_ok(CliTestEnv *env, int status, const char *json,
                      const char *label)
{
    check_cond(env, status == 0 ? 1 : 0, label);
    check_contains(env, json, "\"schema\":\"copperline.requirements.v1\"", label);
    check_contains(env, json, "\"operation\":\"check_requirements\"", label);
    check_contains(env, json, "\"ok\":true", label);
}

/* A check that ran, but that is not complete or has a failure, has status 3.
 * reason is NULL for a complete check with a failure. */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static void expect_open(CliTestEnv *env, int status, const char *json,
                        const char *reason, const char *label)
{
    char needle[128] = {0};
    check_cond(env, status == 3 ? 1 : 0, label);
    check_contains(env, json, "\"operation\":\"check_requirements\",\"ok\":false,",
                   label);
    check_cond(env, snprintf(needle, sizeof needle,
        "\"complete\":%s,\"truncated\":false,\"changed\":false,"
        "\"incomplete_reason\":%s%s%s,", reason == NULL ? "true" : "false",
        reason == NULL ? "" : "\"", reason == NULL ? "null" : reason,
        reason == NULL ? "" : "\"") > 0 ? 1 : 0, label);
    check_contains(env, json, needle, label);
}

typedef struct {
    const char *reason;
    const char *message;
} ExpectedError;

#define EXPECT_ERROR(env, status, json, reason, message, label) \
    expect_error((env), (status), (json), \
                 &(ExpectedError){(reason), (message)}, (label))

static void expect_error(CliTestEnv *env, int status, const char *json,
                         const ExpectedError *expected, const char *label)
{
    char needle[512] = {0};
    size_t used = 0U;
    check_cond(env, status == 2 ? 1 : 0, label);
    check_contains(env, json, "\"schema\":\"copperline.requirements.v1\"", label);
    check_contains(env, json, "\"operation\":\"check_requirements\"", label);
    check_contains(env, json, "\"ok\":false,\"complete\":false,\"truncated\":false,\"changed\":false", label);
    check_contains(env, json, "\"brief\":null", label);
    check_contains(env, json, "\"counts\":{\"requirements\":0,\"pass\":0,\"fail\":0,\"not_checked\":0,\"cases_pass\":0,\"cases_fail\":0,\"cases_not_checked\":0,\"questions\":0,\"resolutions\":0,\"validation_issues\":0}", label);
    check_contains(env, json, "\"requirements\":[],\"questions\":[],\"resolutions\":[],\"validation\":[]", label);
    if (!append_text(needle, sizeof needle, &used, "\"error\":{\"category\":\"invalid_input\",\"reason\":\"")
        || !append_text(needle, sizeof needle, &used, expected->reason)
        || !append_text(needle, sizeof needle, &used, "\",\"message\":\"")
        || !append_text(needle, sizeof needle, &used, expected->message)
        || !append_text(needle, sizeof needle, &used, "\"}")) {
        check_cond(env, 0, label);
        return;
    }
    check_contains(env, json, needle, label);
    used = 0U;
    needle[0] = '\0';
    if (!append_text(needle, sizeof needle, &used, "\"summary\":\"Requirements check failed: ")
        || !append_text(needle, sizeof needle, &used, expected->reason)
        || !append_text(needle, sizeof needle, &used, ".\"")) {
        check_cond(env, 0, label);
        return;
    }
    check_contains(env, json, needle, label);
}

typedef struct {
    const char *value;
    const char *unit;
    int64_t micro;
    CpUnit parsed_unit;
    bool valid;
} QtyCase;

static void test_parse_quantity(CliTestEnv *env)
{
    const QtyCase cases[] = {
        {"4.75", "V", INT64_C(4750000), CP_UNIT_V, true},
        {"5", "V", INT64_C(5000000), CP_UNIT_V, true},
        {"5000", "mV", INT64_C(5000000000), CP_UNIT_MV, true},
        {"5.4", "V", INT64_C(5400000), CP_UNIT_V, true},
        {"0", "V", INT64_C(0), CP_UNIT_V, true},
        {"-2.5", "degC", INT64_C(-2500000), CP_UNIT_DEGC, true},
        {"-0.000001", "A", INT64_C(-1), CP_UNIT_A, true},
        {"0.000001", "A", INT64_C(1), CP_UNIT_A, true},
        {"01.500000", "mV", INT64_C(1500000), CP_UNIT_MV, true},
        {"9223372036854.775807", "uV", INT64_MAX, CP_UNIT_UV, true},
        {"-9223372036854.775808", "uV", INT64_MIN, CP_UNIT_UV, true},
        {"", "V", INT64_C(0), CP_UNIT_NONE, false},
        {"-", "V", INT64_C(0), CP_UNIT_NONE, false},
        {".5", "V", INT64_C(0), CP_UNIT_NONE, false},
        {"5.", "V", INT64_C(0), CP_UNIT_NONE, false},
        {"+5", "V", INT64_C(0), CP_UNIT_NONE, false},
        {"1e3", "V", INT64_C(0), CP_UNIT_NONE, false},
        {"5 V", "V", INT64_C(0), CP_UNIT_NONE, false},
        {" 5", "V", INT64_C(0), CP_UNIT_NONE, false},
        {"1.1234567", "V", INT64_C(0), CP_UNIT_NONE, false},
        {"9223372036854.775808", "uV", INT64_C(0), CP_UNIT_NONE, false},
        {"-9223372036854.775809", "uV", INT64_C(0), CP_UNIT_NONE, false},
        {"10000000000000", "uV", INT64_C(0), CP_UNIT_NONE, false},
        {"00000000000000", "uV", INT64_C(0), CP_UNIT_NONE, false},
        {"5", "nope", INT64_C(0), CP_UNIT_NONE, false},
        {"5", "", INT64_C(0), CP_UNIT_NONE, false}
    };
    for (size_t i = 0U; i < sizeof cases / sizeof cases[0]; ++i) {
        CpQuantity quantity = {INT64_C(123), CP_UNIT_V};
        bool ok = cp_requirements_parse_quantity(
            cases[i].value, cases[i].unit, &quantity);
        check_cond(env, ok == cases[i].valid ? 1 : 0, "quantity validity");
        if (cases[i].valid) {
            check_cond(env,
                quantity.value_micro == cases[i].micro
                && quantity.unit == cases[i].parsed_unit ? 1 : 0,
                "quantity value and unit");
        } else {
            check_cond(env,
                quantity.value_micro == 0 && quantity.unit == CP_UNIT_NONE
                    ? 1 : 0,
                "invalid quantity clears output");
        }
    }
    check_cond(env, cp_requirements_parse_quantity("5", "V", NULL) ? 0 : 1,
               "quantity null output");
    check_cond(env, cp_requirements_parse_quantity(NULL, "V", &(CpQuantity){0}) ? 0 : 1,
               "quantity null value");
    check_cond(env, cp_requirements_parse_quantity("5", NULL, &(CpQuantity){0}) ? 0 : 1,
               "quantity null unit");
}

static void test_help(CliTestEnv *env)
{
    char *help_args[] = {"copperline", "check", "requirements", "--help"};
    int status = run_list(env, help_args, 4U, env->out, sizeof env->out, NULL);
    check_cond(env, status == 0 ? 1 : 0, "help exit status");
    check_contains(env, env->out, "Usage: copperline check requirements <file>",
                   "help usage line");
    check_contains(env, env->out, "--measure", "help measure option");
    check_contains(env, env->out, "--resolve", "help resolve option");
    status = run_list(env, help_args, 4U, env->out2, sizeof env->out2, NULL);
    check_cond(env, status == 0 && strcmp(env->out, env->out2) == 0 ? 1 : 0,
               "help deterministic");
}

static void test_usage_commands(CliTestEnv *env)
{
    char *no_command[] = {"copperline"};
    char *no_subcommand[] = {"copperline", "check"};
    char *bad_subcommand[] = {"copperline", "check", "other"};
    char *no_file[] = {"copperline", "check", "requirements"};
    char *extra_file[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "extra"};
    char *unknown[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--bogus"};
    int s = run_list(env, no_command, 1U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Use 'copperline check requirements <file>'.", "missing command");
    s = run_list(env, no_subcommand, 2U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Use 'copperline check requirements <file>'.", "missing subcommand");
    s = run_list(env, bad_subcommand, 3U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Use 'copperline check requirements <file>'.", "wrong subcommand");
    s = run_list(env, no_file, 3U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "A requirements file path is required.", "missing file");
    s = run_list(env, extra_file, 5U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Provide exactly one requirements file.", "extra file");
    s = run_list(env, unknown, 5U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Unknown option.", "unknown option");
}

static void test_usage_measure_values(CliTestEnv *env)
{
    char *missing_measure[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--measure"};
    char *short_measure[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--measure", "PWR-01", "nominal", "5"};
    char *bad_id[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--measure", "BAD!", "nominal", "5", "V"};
    char *bad_point[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--measure", "PWR-01", "peak", "5", "V"};
    char *bad_precision[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--measure", "PWR-01", "nominal", "5.1234567", "V"};
    char *bad_overflow[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--measure", "PWR-01", "nominal", "9223372036854.775808", "V"};
    char *bad_unit[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--measure", "PWR-01", "nominal", "5", "VV"};
    char *bad_exponent[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--measure", "PWR-01", "nominal", "1e3", "V"};
    int s = run_list(env, missing_measure, 5U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Missing --measure arguments.", "missing measure arguments");
    s = run_list(env, short_measure, 8U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Missing --measure arguments.", "short measure arguments");
    s = run_list(env, bad_id, 9U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Invalid --measure requirement ID.", "invalid measure ID");
    s = run_list(env, bad_point, 9U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Invalid --measure operating point.", "invalid measure point");
    s = run_list(env, bad_precision, 9U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Invalid --measure value or unit.", "invalid precision");
    s = run_list(env, bad_overflow, 9U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Invalid --measure value or unit.", "invalid overflow");
    s = run_list(env, bad_unit, 9U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Invalid --measure value or unit.", "invalid unit");
    s = run_list(env, bad_exponent, 9U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Invalid --measure value or unit.", "invalid exponent");
}

static void test_usage_resolve_values(CliTestEnv *env)
{
    char *missing_resolve[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--resolve", "PWR-01", "nominal", "continuous", "--measure"};
    char *bad_mode[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--resolve", "PWR-01", "nominal", "unspecified", "engineer:review-1"};
    char *bad_source[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--resolve", "PWR-01", "nominal", "continuous", "bad source"};
    char *two_resolve[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json", "--resolve", "PWR-01", "nominal", "continuous", "engineer:review-1", "--resolve", "PWR-01", "nominal", "peak", "engineer:review-1"};
    int s = run_list(env, missing_resolve, 9U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Missing --resolve arguments.", "missing resolve source");
    s = run_list(env, bad_mode, 9U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Invalid --resolve mode.", "invalid resolve mode");
    s = run_list(env, bad_source, 9U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Invalid --resolve source.", "invalid resolve source");
    s = run_list(env, two_resolve, 14U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Only one --resolve option is allowed.", "duplicate resolve");
}

static void test_file_errors(CliTestEnv *env)
{
    char *missing[] = {"copperline", "check", "requirements", "fixtures/requirements/missing.json"};
    char *directory[] = {"copperline", "check", "requirements", "fixtures/requirements"};
    int s = run_list(env, missing, 4U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "missing_file", "The requirements file is missing.", "missing file error");
    s = run_list(env, directory, 4U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "unreadable_file", "The requirements file could not be read.", "unreadable file error");
}

static void test_ambiguous_fixture(CliTestEnv *env)
{
    size_t len = 0U;
    int s = run_fixture(env, "requirements-ambiguous.json", NULL, 0U,
                        env->out, sizeof env->out, &len);
    expect_open(env, s, env->out, "open_questions", "ambiguous exit");
    check_cond(env, len > 0U && env->out[len - 1U] == '\n' ? 1 : 0,
               "ambiguous trailing newline");
    check_contains(env, env->out,
        "\"ok\":false,\"complete\":false,\"truncated\":false,\"changed\":false",
        "ambiguous flags");
    check_contains(env, env->out, "\"brief\":\"fixtures/requirements/brief.md\"",
                   "ambiguous brief");
    check_contains(env, env->out,
        "\"summary\":\"Requirements check: 1 requirement, 0 pass, 0 fail, "
        "1 not checked, 1 question, 0 resolutions, 1 validation issue.\"",
        "ambiguous summary");
    check_contains(env, env->out,
        "\"counts\":{\"requirements\":1,\"pass\":0,\"fail\":0,\"not_checked\":1,"
        "\"cases_pass\":0,\"cases_fail\":0,\"cases_not_checked\":1,"
        "\"questions\":1,\"resolutions\":0,\"validation_issues\":1}",
        "ambiguous counts");
    check_contains(env, env->out,
        "{\"id\":\"PWR-01\",\"subject\":\"+5V\","
        "\"measurement\":\"steady_state_voltage\",\"mandatory\":true,"
        "\"state\":\"not_checked\",\"reason\":\"ambiguous_load_mode\","
        "\"cases\":[{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"ambiguous_load_mode\",\"measured\":null}]}",
        "ambiguous requirement");
    check_contains(env, env->out,
        "{\"kind\":\"ambiguous_load_mode\",\"requirement_id\":\"PWR-01\","
        "\"subject\":\"+5V\",\"point\":\"nominal\",\"condition_name\":\"load\","
        "\"source_reference\":\"brief#load\","
        "\"source_excerpt\":\"The supply shall deliver 2 A.\","
        "\"min\":\"2 A\",\"max\":\"2 A\","
        "\"prompt\":\"PWR-01 (brief#load): is the 2 A load continuous or peak?\"}",
        "ambiguous question");
    check_contains(env, env->out,
        "{\"issue\":\"ambiguous_load_mode\",\"requirement_id\":\"PWR-01\","
        "\"index\":0,\"detail\":\"load_mode\",\"class\":\"missing\"}",
        "ambiguous validation");
    s = run_fixture(env, "requirements-ambiguous.json", NULL, 0U,
                    env->out2, sizeof env->out2, NULL);
    check_cond(env, s == 3 && strcmp(env->out, env->out2) == 0 ? 1 : 0,
               "ambiguous deterministic");
}

static void test_resolved_fixture_states(CliTestEnv *env)
{
    char *mixed[] = {"--measure", "PWR-01", "nominal", "5", "V", "--measure", "PWR-01", "worst_case", "5.4", "V"};
    char *all_pass[] = {"--measure", "PWR-01", "nominal", "5", "V", "--measure", "PWR-01", "worst_case", "5", "V", "--measure", "PWR-01", "transient", "5200", "mV"};
    char *nominal_only[] = {"--measure", "PWR-01", "nominal", "5", "V"};
    int s = run_fixture(env, "requirements-resolved.json", NULL, 0U, env->out, sizeof env->out, NULL);
    expect_open(env, s, env->out, "not_checked", "resolved no evidence exit");
    check_contains(env, env->out, "\"state\":\"not_checked\",\"reason\":\"missing_measurement\",\"cases\":[{\"point\":\"nominal\",\"state\":\"not_checked\",\"reason\":\"missing_measurement\",\"measured\":null},{\"point\":\"worst_case\",\"state\":\"not_checked\",\"reason\":\"missing_measurement\",\"measured\":null},{\"point\":\"transient\",\"state\":\"not_checked\",\"reason\":\"missing_measurement\",\"measured\":null}]", "resolved no evidence cases");
    check_contains(env, env->out, "{\"requirement_id\":\"PWR-01\",\"subject\":\"+5V\",\"point\":\"nominal\",\"condition_name\":\"load\",\"source_reference\":\"brief#load\",\"source_excerpt\":\"The supply shall deliver 2 A.\",\"min\":\"2 A\",\"max\":\"2 A\",\"resolved_mode\":\"continuous\",\"resolution_source\":\"engineer:review-1\"}", "resolved fixture trace");
    s = run_fixture(env, "requirements-resolved.json", mixed, sizeof mixed / sizeof mixed[0], env->out, sizeof env->out, NULL);
    expect_open(env, s, env->out, "not_checked", "resolved mixed exit");
    check_contains(env, env->out, "\"counts\":{\"requirements\":1,\"pass\":0,\"fail\":1,\"not_checked\":0,\"cases_pass\":1,\"cases_fail\":1,\"cases_not_checked\":1,\"questions\":0,\"resolutions\":1,\"validation_issues\":0}", "resolved mixed counts");
    check_contains(env, env->out, "{\"id\":\"PWR-01\",\"subject\":\"+5V\",\"measurement\":\"steady_state_voltage\",\"mandatory\":true,\"state\":\"fail\",\"reason\":\"above_max\",\"cases\":[{\"point\":\"nominal\",\"state\":\"pass\",\"reason\":\"none\",\"measured\":\"5 V\"},{\"point\":\"worst_case\",\"state\":\"fail\",\"reason\":\"above_max\",\"measured\":\"5.4 V\"},{\"point\":\"transient\",\"state\":\"not_checked\",\"reason\":\"missing_measurement\",\"measured\":null}]}", "resolved mixed requirement");
    s = run_fixture(env, "requirements-resolved.json", all_pass, sizeof all_pass / sizeof all_pass[0], env->out, sizeof env->out, NULL);
    expect_ok(env, s, env->out, "resolved pass exit");
    check_contains(env, env->out, "\"counts\":{\"requirements\":1,\"pass\":1,\"fail\":0,\"not_checked\":0,\"cases_pass\":3,\"cases_fail\":0,\"cases_not_checked\":0,\"questions\":0,\"resolutions\":1,\"validation_issues\":0}", "resolved pass counts");
    check_contains(env, env->out, "\"state\":\"pass\",\"reason\":\"none\",\"cases\":[{\"point\":\"nominal\",\"state\":\"pass\",\"reason\":\"none\",\"measured\":\"5 V\"},{\"point\":\"worst_case\",\"state\":\"pass\",\"reason\":\"none\",\"measured\":\"5 V\"},{\"point\":\"transient\",\"state\":\"pass\",\"reason\":\"none\",\"measured\":\"5200 mV\"}]", "resolved pass cases");
    s = run_fixture(env, "requirements-resolved.json", nominal_only, sizeof nominal_only / sizeof nominal_only[0], env->out, sizeof env->out, NULL);
    expect_open(env, s, env->out, "not_checked", "resolved nominal exit");
    check_contains(env, env->out, "\"state\":\"not_checked\",\"reason\":\"missing_measurement\"", "resolved nominal missing aggregate");
    check_contains(env, env->out, "\"cases_pass\":1,\"cases_fail\":0,\"cases_not_checked\":2", "resolved nominal independent counts");
}

static void test_measurement_edge_states(CliTestEnv *env)
{
    char *incompatible[] = {"--measure", "PWR-01", "nominal", "5", "A"};
    char *duplicate[] = {"--measure", "PWR-01", "nominal", "5", "V",
                         "--measure", "PWR-01", "nominal", "5", "V"};
    int s = run_fixture(env, "requirements-resolved.json", incompatible,
                        sizeof incompatible / sizeof incompatible[0], env->out,
                        sizeof env->out, NULL);
    expect_open(env, s, env->out, "not_checked", "incompatible exit");
    check_contains(env, env->out,
        "\"state\":\"not_checked\",\"reason\":\"incompatible_unit\","
        "\"cases\":[{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"incompatible_unit\",\"measured\":\"5 A\"}",
        "incompatible case");
    s = run_fixture(env, "requirements-resolved.json", duplicate,
                    sizeof duplicate / sizeof duplicate[0], env->out,
                    sizeof env->out, NULL);
    expect_open(env, s, env->out, "not_checked", "duplicate exit");
    check_contains(env, env->out,
        "\"state\":\"not_checked\",\"reason\":\"duplicate_measurement\","
        "\"cases\":[{\"point\":\"nominal\",\"state\":\"not_checked\","
        "\"reason\":\"duplicate_measurement\",\"measured\":null}",
        "duplicate case");
}

static void test_resolution_cli(CliTestEnv *env)
{
    char *resolve[] = {"--resolve", "PWR-01", "nominal", "continuous", "engineer:review-1"};
    char *resolve_fail[] = {"--resolve", "PWR-01", "nominal", "continuous", "engineer:review-1", "--measure", "PWR-01", "nominal", "5.4", "V"};
    char *resolve_again[] = {"--resolve", "PWR-01", "nominal", "peak", "engineer:review-1"};
    char *unknown_req[] = {"--resolve", "NOPE", "nominal", "continuous", "engineer:review-1"};
    char *unknown_case[] = {"--resolve", "PWR-01", "worst_case", "continuous", "engineer:review-1"};
    int s = run_fixture(env, "requirements-ambiguous.json", resolve, sizeof resolve / sizeof resolve[0], env->out, sizeof env->out, NULL);
    expect_open(env, s, env->out, "not_checked", "resolve exit");
    check_contains(env, env->out, "\"counts\":{\"requirements\":1,\"pass\":0,\"fail\":0,\"not_checked\":1,\"cases_pass\":0,\"cases_fail\":0,\"cases_not_checked\":1,\"questions\":0,\"resolutions\":1,\"validation_issues\":0}", "resolve counts");
    check_contains(env, env->out, "\"state\":\"not_checked\",\"reason\":\"missing_measurement\"", "resolve requirement state");
    check_contains(env, env->out, "{\"requirement_id\":\"PWR-01\",\"subject\":\"+5V\",\"point\":\"nominal\",\"condition_name\":\"load\",\"source_reference\":\"brief#load\",\"source_excerpt\":\"The supply shall deliver 2 A.\",\"min\":\"2 A\",\"max\":\"2 A\",\"resolved_mode\":\"continuous\",\"resolution_source\":\"engineer:review-1\"}", "resolve trace");
    s = run_fixture(env, "requirements-ambiguous.json", resolve_fail, sizeof resolve_fail / sizeof resolve_fail[0], env->out, sizeof env->out, NULL);
    expect_open(env, s, env->out, NULL, "resolve fail exit");
    check_contains(env, env->out, "\"state\":\"fail\",\"reason\":\"above_max\",\"cases\":[{\"point\":\"nominal\",\"state\":\"fail\",\"reason\":\"above_max\",\"measured\":\"5.4 V\"}]", "resolve fail case");
    check_contains(env, env->out, "\"counts\":{\"requirements\":1,\"pass\":0,\"fail\":1,\"not_checked\":0,\"cases_pass\":0,\"cases_fail\":1,\"cases_not_checked\":0,\"questions\":0,\"resolutions\":1,\"validation_issues\":0}", "resolve fail counts");
    s = run_fixture(env, "requirements-resolved.json", resolve_again, sizeof resolve_again / sizeof resolve_again[0], env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "not_ambiguous", "The load-mode resolution was rejected: not_ambiguous.", "resolve not ambiguous");
    s = run_fixture(env, "requirements-ambiguous.json", unknown_req, sizeof unknown_req / sizeof unknown_req[0], env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "unknown_requirement", "The load-mode resolution was rejected: unknown_requirement.", "resolve unknown requirement");
    s = run_fixture(env, "requirements-ambiguous.json", unknown_case, sizeof unknown_case / sizeof unknown_case[0], env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "unknown_case", "The load-mode resolution was rejected: unknown_case.", "resolve unknown case");
}

static void test_partial_fixture(CliTestEnv *env)
{
    char *fail_only[] = {"--measure", "PWR-01", "nominal", "5.4", "V"};
    char *resolve_partial[] = {"--resolve", "PWR-01", "transient", "continuous", "engineer:review-1", "--measure", "PWR-01", "nominal", "5.4", "V"};
    int s = run_fixture(env, "requirements-partial.json", NULL, 0U, env->out, sizeof env->out, NULL);
    expect_open(env, s, env->out, "open_questions", "partial no evidence exit");
    check_contains(env, env->out, "\"state\":\"not_checked\",\"reason\":\"missing_measurement\",\"cases\":[{\"point\":\"nominal\",\"state\":\"not_checked\",\"reason\":\"missing_measurement\",\"measured\":null},{\"point\":\"transient\",\"state\":\"not_checked\",\"reason\":\"ambiguous_load_mode\",\"measured\":null}]", "partial no evidence cases");
    check_contains(env, env->out, "\"questions\":1,\"resolutions\":0,\"validation_issues\":1", "partial no evidence counts");
    s = run_fixture(env, "requirements-partial.json", fail_only, sizeof fail_only / sizeof fail_only[0], env->out, sizeof env->out, NULL);
    expect_open(env, s, env->out, "open_questions", "partial fail exit");
    check_contains(env, env->out, "{\"id\":\"PWR-01\",\"subject\":\"+5V\",\"measurement\":\"steady_state_voltage\",\"mandatory\":true,\"state\":\"fail\",\"reason\":\"above_max\",\"cases\":[{\"point\":\"nominal\",\"state\":\"fail\",\"reason\":\"above_max\",\"measured\":\"5.4 V\"},{\"point\":\"transient\",\"state\":\"not_checked\",\"reason\":\"ambiguous_load_mode\",\"measured\":null}]}", "partial fail precedence");
    check_contains(env, env->out, "\"counts\":{\"requirements\":1,\"pass\":0,\"fail\":1,\"not_checked\":0,\"cases_pass\":0,\"cases_fail\":1,\"cases_not_checked\":1,\"questions\":1,\"resolutions\":0,\"validation_issues\":1}", "partial fail counts");
    check_contains(env, env->out, "\"prompt\":\"PWR-01 (brief#load): is the 2 A load continuous or peak?\"", "partial fail question prompt");
    s = run_fixture(env, "requirements-partial.json", resolve_partial, sizeof resolve_partial / sizeof resolve_partial[0], env->out, sizeof env->out, NULL);
    expect_open(env, s, env->out, "not_checked", "partial resolve exit");
    check_contains(env, env->out, "\"state\":\"fail\",\"reason\":\"above_max\",\"cases\":[{\"point\":\"nominal\",\"state\":\"fail\",\"reason\":\"above_max\",\"measured\":\"5.4 V\"},{\"point\":\"transient\",\"state\":\"not_checked\",\"reason\":\"missing_measurement\",\"measured\":null}]", "partial resolve fail precedence");
    check_contains(env, env->out, "\"counts\":{\"requirements\":1,\"pass\":0,\"fail\":1,\"not_checked\":0,\"cases_pass\":0,\"cases_fail\":1,\"cases_not_checked\":1,\"questions\":0,\"resolutions\":1,\"validation_issues\":0}", "partial resolve counts");
    check_contains(env, env->out, "{\"requirement_id\":\"PWR-01\",\"subject\":\"+5V\",\"point\":\"transient\",\"condition_name\":\"load\",\"source_reference\":\"brief#load\",\"source_excerpt\":\"The supply shall deliver 2 A.\",\"min\":\"2 A\",\"max\":\"2 A\",\"resolved_mode\":\"continuous\",\"resolution_source\":\"engineer:review-1\"}", "partial resolve trace");
}

static void test_evidence_errors(CliTestEnv *env)
{
    char *unknown[] = {"--measure", "NOPE", "nominal", "5", "V"};
    char *nine[] = {"--measure", "PWR-01", "nominal", "5", "V", "--measure", "PWR-01", "nominal", "5", "V", "--measure", "PWR-01", "nominal", "5", "V", "--measure", "PWR-01", "nominal", "5", "V", "--measure", "PWR-01", "nominal", "5", "V", "--measure", "PWR-01", "nominal", "5", "V", "--measure", "PWR-01", "nominal", "5", "V", "--measure", "PWR-01", "nominal", "5", "V", "--measure", "PWR-01", "nominal", "5", "V"};
    int s = run_fixture(env, "requirements-resolved.json", unknown, sizeof unknown / sizeof unknown[0], env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "unknown_requirement", "The measured evidence was rejected: unknown_requirement.", "measure unknown requirement");
    s = run_fixture(env, "requirements-resolved.json", nine, sizeof nine / sizeof nine[0], env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "limit_exceeded", "The measured evidence was rejected: limit_exceeded.", "measure per requirement budget");
    char *undeclared[] = {"--measure", "PWR-01", "nominal", "5", "V", "--measure", "PWR-01", "worst_case", "9", "V"};
    s = run_fixture(env, "requirements-ambiguous.json", undeclared, sizeof undeclared / sizeof undeclared[0], env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "unknown_case", "The measured evidence was rejected: unknown_case.", "measure undeclared case");
    env->argv[0] = "copperline";
    env->argv[1] = "check";
    env->argv[2] = "requirements";
    env->argv[3] = "fixtures/requirements/missing.json";
    size_t argc = 4U;
    for (size_t i = 0U; i < 256U; ++i) {
        env->argv[argc++] = "--measure";
        env->argv[argc++] = "PWR-01";
        env->argv[argc++] = "nominal";
        env->argv[argc++] = "5";
        env->argv[argc++] = "V";
    }
    s = run_argv(env, (int)argc, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "missing_file", "The requirements file is missing.", "measure 256 pre-read proceeds");
    env->argv[argc++] = "--measure";
    env->argv[argc++] = "PWR-01";
    env->argv[argc++] = "nominal";
    env->argv[argc++] = "5";
    env->argv[argc++] = "V";
    s = run_argv(env, (int)argc, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "limit_exceeded", "Too many --measure options.", "measure 257 CLI budget");
}

static void test_boundary_arguments(CliTestEnv *env)
{
    char overlong[1025];
    char quoted_path[] = "bad\"path.json";
    char id31[32];
    char id32[33];
    char source63[64];
    char source64[65];
    for (size_t i = 0U; i < 1024U; ++i) {
        overlong[i] = 'a';
    }
    overlong[1024] = '\0';
    for (size_t i = 0U; i < 31U; ++i) {
        id31[i] = 'A';
    }
    id31[31] = '\0';
    for (size_t i = 0U; i < 32U; ++i) {
        id32[i] = 'A';
    }
    id32[32] = '\0';
    for (size_t i = 0U; i < 63U; ++i) {
        source63[i] = 'S';
    }
    source63[63] = '\0';
    for (size_t i = 0U; i < 64U; ++i) {
        source64[i] = 'S';
    }
    source64[64] = '\0';
    char *path_over[] = {"copperline", "check", "requirements", overlong};
    char *path_quote[] = {"copperline", "check", "requirements", quoted_path};
    int s = run_list(env, path_over, 4U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Invalid requirements file path.", "path over limit");
    s = run_list(env, path_quote, 4U, env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Invalid requirements file path.", "path quote");
    char *max_id[] = {"--measure", id31, "nominal", "5", "V"};
    s = run_fixture(env, "requirements-ambiguous.json", max_id, 5U,
                    env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "unknown_requirement",
                 "The measured evidence was rejected: unknown_requirement.",
                 "max length measure id");
    char *long_id[] = {"--measure", id32, "nominal", "5", "V"};
    s = run_fixture(env, "requirements-ambiguous.json", long_id, 5U,
                    env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Invalid --measure requirement ID.",
                 "too long measure id");
    char *max_source[] = {"--resolve", "PWR-01", "nominal", "continuous",
                          source63};
    s = run_fixture(env, "requirements-ambiguous.json", max_source, 5U,
                    env->out, sizeof env->out, NULL);
    expect_open(env, s, env->out, "not_checked", "max length resolve source");
    check_contains(env, env->out, source63, "max source trace");
    char *long_source[] = {"--resolve", "PWR-01", "nominal", "continuous",
                           source64};
    s = run_fixture(env, "requirements-ambiguous.json", long_source, 5U,
                    env->out, sizeof env->out, NULL);
    EXPECT_ERROR(env, s, env->out, "usage", "Invalid --resolve source.",
                 "too long resolve source");
}

static void test_null_arguments(CliTestEnv *env)
{
    FILE *stream = tmpfile();
    check_cond(env, stream != NULL ? 1 : 0, "null stream tmpfile");
    if (stream == NULL) {
        return;
    }
    env->argv[0] = "copperline";
    env->argv[1] = "check";
    env->argv[2] = "requirements";
    env->argv[3] = "fixtures/requirements/requirements-ambiguous.json";
    int status = cp_requirements_cli_run(4, env->argv, NULL);
    check_cond(env, status == 1 ? 1 : 0, "null output returns internal");
    status = cp_requirements_cli_run(0, NULL, stream);
    check_cond(env, status == 1 ? 1 : 0, "null argv returns internal");
    if (fclose(stream) != 0) {
        env->failures++;
    }
}

static void test_determinism(CliTestEnv *env)
{
    char *args[] = {"--measure", "PWR-01", "nominal", "5", "V",
                    "--measure", "PWR-01", "worst_case", "5.4", "V"};
    int s1 = run_fixture(env, "requirements-resolved.json", args,
                         sizeof args / sizeof args[0], env->out,
                         sizeof env->out, NULL);
    int s2 = run_fixture(env, "requirements-resolved.json", args,
                         sizeof args / sizeof args[0], env->out2,
                         sizeof env->out2, NULL);
    check_cond(env, s1 == 3 && s2 == 3 && strcmp(env->out, env->out2) == 0
                   ? 1 : 0,
               "resolved deterministic");
}

static void check_fixture_signature(CliTestEnv *env, const char *name,
                                    const FileSig *expected)
{
    if (!join_fixture(env, name)) {
        check_cond(env, 0, "fixture preservation");
        return;
    }
    FileSig after = {0U, 0U};
    if (!file_signature(env, env->path, &after)) {
        check_cond(env, 0, "fixture preservation");
        return;
    }
    check_cond(env, after.hash == expected->hash && after.size == expected->size ? 1 : 0, "fixture preservation");
}

static void run_all(CliTestEnv *env)
{
    const char *names[] = {"requirements-ambiguous.json", "requirements-resolved.json", "requirements-partial.json"};
    FileSig sigs[3] = {{0U, 0U}, {0U, 0U}, {0U, 0U}};
    bool loaded = true;
    for (size_t i = 0U; i < 3U; ++i) {
        if (!join_fixture(env, names[i]) || !file_signature(env, env->path, &sigs[i])) {
            loaded = false;
        }
    }
    check_cond(env, loaded ? 1 : 0, "fixtures readable");
    test_parse_quantity(env);
    test_help(env);
    test_usage_commands(env);
    test_usage_measure_values(env);
    test_usage_resolve_values(env);
    test_file_errors(env);
    test_ambiguous_fixture(env);
    test_resolved_fixture_states(env);
    test_measurement_edge_states(env);
    test_resolution_cli(env);
    test_partial_fixture(env);
    test_evidence_errors(env);
    test_boundary_arguments(env);
    test_null_arguments(env);
    test_determinism(env);
    if (loaded) {
        for (size_t i = 0U; i < 3U; ++i) {
            check_fixture_signature(env, names[i], &sigs[i]);
        }
    }
}

int main(int argc, char **argv)
{
    static CliTestEnv env;
    copy_text(env.fixture_dir, sizeof env.fixture_dir, "fixtures/requirements");
    if (argc >= 2 && argv[1] != NULL && argv[1][0] != '\0') {
        copy_text(env.fixture_dir, sizeof env.fixture_dir, argv[1]);
    }
    run_all(&env);
    if (env.failures != 0) {
        return 1;
    }
    if (puts("PASS requirements cli") == EOF) {
        return 1;
    }
    return 0;
}
