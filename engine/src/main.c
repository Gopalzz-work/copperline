#include <stdio.h>
#include "circuit_inspect.h"
#include "circuit_report.h"
#include "copperline/copperline.h"
#include "inspect.h"
#include "report.h"
#include "status.h"
#include "text.h"

/* Fixed storage; keep the roughly 2.7 MiB Circuit JSON workspace off the
 * process stack. */
static CpCircuitInspect g_circuit_inspect; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static size_t text_len(const char *text, size_t cap)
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

static bool write_usage(FILE *out)
{
    const char *usage =
        "Usage: copperline inspect <project-dir-or-file> [--part REF] [--net NAME]\n"
        "       copperline inspect --circuit-json <file>\n"
        "Read-only inspection of a local KiCad 10 project.\n"
        "Offline inspection of a prebuilt Circuit JSON file with --circuit-json.\n"
        "Trusted machine settings: KICAD_CLI, KICAD_SHARE, COPPERLINE_KICAD_TIMEOUT_MS.\n"
        "Exits: 0 success, 2 invalid input, 4 unsupported format, 5 external tool failure, 6 timeout, 7 environment.\n";
    if (fputs(usage, out) == EOF) {
        return false;
    }
    return true;
}

static int usage_error(CpContext *context, const char *reason, const char *message)
{
    cp_error_set(&context->error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Usage: copperline inspect <project-dir-or-file> [--part REF] [--net NAME] | "
        "copperline inspect --circuit-json <file>");
    if (!cp_report_write(context, stdout) || fflush(stdout) != 0) {
        return 1;
    }
    return (int)CP_STATUS_INPUT;
}

static bool query_valid(const char *value)
{
    size_t len = text_len(value, CP_NAME_CAP);
    return (bool)(len > 0U && len < CP_NAME_CAP && cp_printable(value));
}

static bool path_valid(const char *value)
{
    return (bool)(cp_printable(value)
                  && text_len(value, CP_PATH_CAP) < CP_PATH_CAP);
}

static bool known_option(const char *arg)
{
    return (bool)(cp_text_is(arg, "--part") || cp_text_is(arg, "--net")
                  || cp_text_is(arg, "--circuit-json")
                  || cp_text_is(arg, "--help") || cp_text_is(arg, "-h"));
}

typedef struct {
    const char *path;
    const char *part;
    const char *net;
    const char *circuit_json;
} ArgState;

static int parse_arg(CpContext *context, int argc, char **argv, int *index, ArgState *state)
{
    const char *arg = argv[*index];
    if (cp_text_is(arg, "--part")) {
        if (state->part != NULL || *index + 1 >= argc
            || argv[*index + 1][0] == '-' || !query_valid(argv[*index + 1])) {
            return usage_error(context, "usage", "Invalid or missing --part value.");
        }
        (*index)++;
        state->part = argv[*index];
        return -1;
    }
    if (cp_text_is(arg, "--net")) {
        if (state->net != NULL || *index + 1 >= argc
            || known_option(argv[*index + 1]) || !query_valid(argv[*index + 1])) {
            return usage_error(context, "usage", "Invalid or missing --net value.");
        }
        (*index)++;
        state->net = argv[*index];
        return -1;
    }
    if (cp_text_is(arg, "--circuit-json")) {
        if (state->circuit_json != NULL || *index + 1 >= argc
            || argv[*index + 1][0] == '-' || !path_valid(argv[*index + 1])) {
            return usage_error(context, "usage",
                "Invalid or missing --circuit-json value.");
        }
        (*index)++;
        state->circuit_json = argv[*index];
        return -1;
    }
    if (arg[0] == '-') {
        return usage_error(context, "usage", "Unknown option.");
    }
    if (state->path == NULL && path_valid(arg)) {
        state->path = arg;
        return -1;
    }
    return usage_error(context, "usage", "Provide exactly one project path.");
}

static int parse_args(CpContext *context, int argc, char **argv,
                      CpInspectRequest *request, const char **circuit_json)
{
    ArgState state = {NULL, NULL, NULL, NULL};
    *circuit_json = NULL;
    for (int i = 2; i < argc; ++i) {
        int status = parse_arg(context, argc, argv, &i, &state);
        if (status >= 0) {
            return status;
        }
    }
    if (state.circuit_json != NULL) {
        if (state.path != NULL || state.part != NULL || state.net != NULL) {
            return usage_error(context, "usage",
                "Use --circuit-json <file> without a project path, --part or --net.");
        }
        *circuit_json = state.circuit_json;
        return -1;
    }
    if (state.path == NULL) {
        return usage_error(context, "usage", "A project path is required.");
    }
    if (state.part != NULL && state.net != NULL) {
        return usage_error(context, "usage", "Select a part or a net, not both.");
    }
    request->project_path = state.path;
    request->part_query = state.part;
    request->net_query = state.net;
    return -1;
}

static int run_circuit_inspect(const char *path)
{
    CpCircuitInspectRequest request;
    request.path = path;
    request.root = NULL;
    bool ok = cp_circuit_inspect_file(&request, &g_circuit_inspect);
    if (!cp_circuit_report_write(&g_circuit_inspect, stdout)
        || fflush(stdout) != 0) {
        return 1;
    }
    return ok ? 0 : (int)g_circuit_inspect.error.status;
}

int copperline_main(int argc, char **argv)
{
    CpContext context;
    cp_context_init(&context);
    if (argc >= 2 && cp_text_is(argv[1], "--version")) {
        if (fputs("copperline " COPPERLINE_VERSION "\n", stdout) == EOF
            || fflush(stdout) != 0) {
            return 1;
        }
        return 0;
    }
    if (argc >= 2 && (cp_text_is(argv[1], "--help") || cp_text_is(argv[1], "-h"))) {
        if (!write_usage(stdout) || fflush(stdout) != 0) {
            return 1;
        }
        return 0;
    }
    if (argc < 3 || !cp_text_is(argv[1], "inspect")) {
        return usage_error(&context, "usage",
            "Use 'copperline inspect <project-dir-or-file>' or --help.");
    }
    CpInspectRequest request = {NULL, NULL, NULL};
    const char *circuit_json = NULL;
    int parsed = parse_args(&context, argc, argv, &request, &circuit_json);
    if (parsed >= 0) {
        return parsed;
    }
    if (circuit_json != NULL) {
        return run_circuit_inspect(circuit_json);
    }
    int status = cp_inspect_run(&context, &request);
    if (!cp_report_write(&context, stdout) || fflush(stdout) != 0) {
        return 1;
    }
    return status;
}

int main(int argc, char **argv)
{
    return copperline_main(argc, argv);
}
