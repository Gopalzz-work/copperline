#include "platform/platform.h"
#include "requirements_cli.h"
#include "requirements_input.h"
#include "status.h"
#include "text.h"

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static CpRequirementsWork cli_state;

typedef enum {
    CLI_PARSE_OK = 0,
    CLI_PARSE_ERROR = 1,
    CLI_PARSE_LIMIT = 2
} CliParseResult;

typedef struct {
    const char *reason;
    const char *message;
} CliParseError;

static size_t cli_text_len(const char *text, size_t cap)
{
    size_t len = 0U;
    if (text == NULL) {
        return 0U;
    }
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

static bool cli_text_equal(const char *left, const char *right, size_t cap)
{
    if (left == NULL || right == NULL || cap == 0U) {
        return false;
    }
    for (size_t i = 0U; i < cap; ++i) {
        if (left[i] != right[i]) {
            return false;
        }
        if (left[i] == '\0') {
            return true;
        }
    }
    return false;
}

static bool cli_path_valid(const char *path)
{
    if (path == NULL) {
        return false;
    }
    size_t len = cli_text_len(path, (size_t)CP_PATH_CAP);
    return (bool)(len > 0U && len < (size_t)CP_PATH_CAP && cp_platform_path_ok(path));
}

static bool cli_known_option(const char *arg)
{
    return (bool)(cli_text_equal(arg, "--measure", 16U)
                  || cli_text_equal(arg, "--resolve", 16U)
                  || cli_text_equal(arg, "--help", 16U)
                  || cli_text_equal(arg, "-h", 8U));
}

static bool cli_has_option_token(char **argv, int start)
{
    for (size_t i = 0U; i < 4U; ++i) {
        if (cli_known_option(argv[start + (int)i])) {
            return true;
        }
    }
    return false;
}

static int cli_emit_json(FILE *out, const char *json, size_t len)
{
    if (out == NULL || json == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (len > 0U && fwrite(json, 1U, len, out) != len) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (fputc('\n', out) == EOF || fflush(out) != 0) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)CP_STATUS_OK;
}

static bool cli_write_state(FILE *out)
{
    size_t len = 0U;
    if (!cp_requirements_check_write_json(&cli_state.result, cli_state.json,
                                          sizeof cli_state.json, &len)) {
        return false;
    }
    return cli_emit_json(out, cli_state.json, len) == 0;
}

static int cli_fail(FILE *out, CpRequirementsOperationStatus status,
                    const char *reason, const char *message)
{
    cp_requirements_fail(&cli_state.result, status, reason, message);
    if (!cli_write_state(out)) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)CP_STATUS_INPUT;
}

static bool cli_write_help(FILE *out)
{
    const char *text =
        "Usage: copperline check requirements <file> "
        "[--measure ID POINT VALUE UNIT]... "
        "[--resolve ID POINT MODE SOURCE]\n"
        "Read-only check of structured requirements with optional measured "
        "evidence.\n"
        "POINT is nominal, worst_case or transient. MODE is continuous or peak.\n"
        "VALUE is an exact decimal with at most six fractional digits. "
        "UNIT is a supported unit name.\n"
        "Exits: 0 complete check without a failure, 3 failed or incomplete check, "
        "2 invalid input or rejected document, 1 internal error.\n";
    if (out == NULL) {
        return false;
    }
    if (fputs(text, out) == EOF) {
        return false;
    }
    return (bool)(fflush(out) == 0);
}

static const char *measure_message(CpRequirementsArgument result)
{
    switch (result) {
    case CP_REQ_ARG_LIMIT: return "Too many --measure options.";
    case CP_REQ_ARG_ID: return "Invalid --measure requirement ID.";
    case CP_REQ_ARG_POINT: return "Invalid --measure operating point.";
    default: return "Invalid --measure value or unit.";
    }
}

static const char *resolve_message(CpRequirementsArgument result)
{
    switch (result) {
    case CP_REQ_ARG_REPEATED: return "Only one --resolve option is allowed.";
    case CP_REQ_ARG_ID: return "Invalid --resolve requirement ID.";
    case CP_REQ_ARG_POINT: return "Invalid --resolve operating point.";
    case CP_REQ_ARG_MODE: return "Invalid --resolve mode.";
    default: return "Invalid --resolve source.";
    }
}

static CliParseResult cli_parse_measure(int argc, char **argv, int *index,
                                        CpRequirementsCheckRequest *request,
                                        const char **message)
{
    int base = *index;
    *message = "Missing --measure arguments.";
    if (base > argc - 5) {
        return CLI_PARSE_ERROR;
    }
    if (cli_has_option_token(argv, base + 1)) {
        return CLI_PARSE_ERROR;
    }
    const CpMeasureText text = {argv[base + 1], argv[base + 2], argv[base + 3],
                                argv[base + 4]};
    CpRequirementsArgument result = cp_requirements_add_measure(
        &text, cli_state.evidence, request);
    *message = measure_message(result);
    if (result != CP_REQ_ARG_OK) {
        return result == CP_REQ_ARG_LIMIT ? CLI_PARSE_LIMIT : CLI_PARSE_ERROR;
    }
    *index = base + 4;
    return CLI_PARSE_OK;
}

static CliParseResult cli_parse_resolve(int argc, char **argv, int *index,
                                        CpRequirementsCheckRequest *request,
                                        const char **message)
{
    int base = *index;
    *message = "Missing --resolve arguments.";
    if (base > argc - 5) {
        return CLI_PARSE_ERROR;
    }
    if (cli_has_option_token(argv, base + 1)) {
        return CLI_PARSE_ERROR;
    }
    const CpResolutionText text = {argv[base + 1], argv[base + 2],
                                   argv[base + 3], argv[base + 4]};
    CpRequirementsArgument result = cp_requirements_set_resolution(&text,
                                                                   request);
    *message = resolve_message(result);
    if (result != CP_REQ_ARG_OK) {
        return CLI_PARSE_ERROR;
    }
    *index = base + 4;
    return CLI_PARSE_OK;
}

static bool cli_apply_measure(int argc, char **argv, int *index,
                              CpRequirementsCheckRequest *request,
                              CliParseError *error)
{
    const char *message = "Missing --measure arguments.";
    CliParseResult result = cli_parse_measure(argc, argv, index, request,
                                              &message);
    if (result == CLI_PARSE_OK) {
        return true;
    }
    error->reason = result == CLI_PARSE_LIMIT ? "limit_exceeded" : "usage";
    error->message = message;
    return false;
}

static bool cli_apply_resolve(int argc, char **argv, int *index,
                              CpRequirementsCheckRequest *request,
                              CliParseError *error)
{
    const char *message = "Missing --resolve arguments.";
    CliParseResult result = cli_parse_resolve(argc, argv, index, request,
                                              &message);
    if (result == CLI_PARSE_OK) {
        return true;
    }
    error->reason = "usage";
    error->message = message;
    return false;
}

static bool cli_usage_error(CliParseError *error, const char *message)
{
    error->reason = "usage";
    error->message = message;
    return false;
}

static bool cli_parse_one_arg(int argc, char **argv, int *index,
                              const char **path,
                              CpRequirementsCheckRequest *request,
                              CliParseError *error)
{
    const char *arg = argv[*index];
    if (cli_text_equal(arg, "--measure", 16U)) {
        return cli_apply_measure(argc, argv, index, request, error);
    }
    if (cli_text_equal(arg, "--resolve", 16U)) {
        return cli_apply_resolve(argc, argv, index, request, error);
    }
    if (arg[0] == '-') {
        return cli_usage_error(error, "Unknown option.");
    }
    if (*path != NULL) {
        return cli_usage_error(error,
            "Provide exactly one requirements file.");
    }
    if (!cli_path_valid(arg)) {
        return cli_usage_error(error, "Invalid requirements file path.");
    }
    *path = arg;
    return true;
}

static bool cli_parse_args(int argc, char **argv, const char **path_out,
                           CpRequirementsCheckRequest *request,
                           CliParseError *error)
{
    const char *path = NULL;
    for (int i = 3; i < argc; ++i) {
        if (!cli_parse_one_arg(argc, argv, &i, &path, request, error)) {
            return false;
        }
    }
    if (path == NULL) {
        return cli_usage_error(error,
            "A requirements file path is required.");
    }
    *path_out = path;
    return true;
}

int cp_requirements_cli_run(int argc, char **argv, FILE *out)
{
    if (out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (argv == NULL || argc < 1 || argv[0] == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (argc < 2 || !cli_text_equal(argv[1], "check", 16U)) {
        return cli_fail(out, CP_REQ_OP_INVALID_ARGUMENT, "usage",
                        "Use 'copperline check requirements <file>'.");
    }
    if (argc < 3 || !cli_text_equal(argv[2], "requirements", 16U)) {
        return cli_fail(out, CP_REQ_OP_INVALID_ARGUMENT, "usage",
                        "Use 'copperline check requirements <file>'.");
    }
    if (argc == 4 && (cli_text_equal(argv[3], "--help", 16U)
                      || cli_text_equal(argv[3], "-h", 8U))) {
        return cli_write_help(out) ? (int)CP_STATUS_OK
                                   : (int)CP_STATUS_INTERNAL;
    }
    CpRequirementsCheckRequest request;
    cp_zero_bytes(&request, sizeof request);
    CliParseError error = {"usage", "Invalid arguments."};
    const char *path = NULL;
    if (!cli_parse_args(argc, argv, &path, &request, &error)) {
        return cli_fail(out, CP_REQ_OP_INVALID_ARGUMENT, error.reason,
                        error.message);
    }
    const CpRequirementsFile file = {NULL, path};
    CpStatus status = cp_requirements_check_file(&file, &request, &cli_state);
    return cli_write_state(out) ? (int)status : (int)CP_STATUS_INTERNAL;
}
