#include "platform/platform.h"
#include "command_storage.h"
#include "part_cli.h"
#include "part_report.h"
#include "part_resolve.h"
#include "status.h"
#include "text.h"

/* The libraries are too large for the process stack. */
static CpPartWork *const cli_work = &cp_command_storage.part.work; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpPartCheck *const cli_check = &cp_command_storage.part.check; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool path_valid(const char *path)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && path[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && length < (size_t)CP_PATH_CAP
                  && path[0] != '-' && cp_platform_path_ok(path));
}

static int write_help(FILE *out)
{
    const char *text =
        "Usage: copperline check part <record.json> [--reviewed <binding.json>]\n"
        "                                           [--open-symbols]\n"
        "Read-only, offline check of one part record against the installed\n"
        "KiCad 10 symbol and footprint libraries.\n"
        "--reviewed compares an earlier binding object with the installed\n"
        "libraries. Copperline does not replace a reviewed symbol.\n"
        "--open-symbols lists each stock symbol that no proof rules out, with\n"
        "the best agreement first.\n"
        "Trusted machine settings: KICAD_CLI, KICAD_SHARE, COPPERLINE_KICAD_TIMEOUT_MS.\n"
        "Exits: 0 verified match, 1 internal error, 2 invalid input,\n"
        "       3 confirmed miss or unresolved evidence,\n"
        "       5 external tool failure, 6 timeout, 7 unavailable installation.\n";
    if (fputs(text, out) == EOF || fflush(out) != 0) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)CP_STATUS_OK;
}

static int usage_error(FILE *out, const char *message)
{
    cp_zero_bytes(cli_check, sizeof *cli_check);
    cp_error_set(&cli_check->error, CP_STATUS_INPUT, "invalid_input", "usage",
        message,
        "Usage: copperline check part <record.json> [--reviewed <binding.json>] [--open-symbols]");
    return cp_part_report_write(cli_check, out) ? (int)CP_STATUS_INPUT
                                                : (int)CP_STATUS_INTERNAL;
}

typedef struct {
    CpPartRequest request;
    const char *problem;
    bool help;
} CliArguments;

/* Read the argument at index. Return the index of its last value. */
static int read_argument(int argc, char **argv, int index, CliArguments *a)
{
    const char *arg = argv[index];
    if (cp_text_is(arg, "--help") || cp_text_is(arg, "-h")) {
        a->help = true;
        return index;
    }
    if (cp_text_is(arg, "--reviewed")) {
        if (a->request.reviewed_path != NULL || index + 1 >= argc
            || !path_valid(argv[index + 1])) {
            a->problem = "Invalid, missing or repeated --reviewed value.";
            return index;
        }
        a->request.reviewed_path = argv[index + 1];
        return index + 1;
    }
    if (cp_text_is(arg, "--open-symbols")) {
        a->problem = a->request.list_open ? "Repeated --open-symbols." : NULL;
        a->request.list_open = true;
        return index;
    }
    if (arg[0] == '-') {
        a->problem = "Unknown option.";
    } else if (a->request.record_path != NULL || !path_valid(arg)) {
        a->problem = "Provide exactly one part record path.";
    } else {
        a->request.record_path = arg;
    }
    return index;
}

int cp_part_cli_run(int argc, char **argv, FILE *out)
{
    if (argv == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    CliArguments arguments;
    cp_zero_bytes(&arguments, sizeof arguments);
    for (int i = 3; i < argc && arguments.problem == NULL && !arguments.help;
         ++i) {
        i = read_argument(argc, argv, i, &arguments);
    }
    if (arguments.help) {
        return write_help(out);
    }
    if (arguments.problem == NULL && arguments.request.record_path == NULL) {
        arguments.problem = "A part record path is required.";
    }
    if (arguments.problem != NULL) {
        return usage_error(out, arguments.problem);
    }
    CpStatus status = cp_part_check_run(&arguments.request, cli_work, cli_check);
    if (!cp_part_report_write(cli_check, out)) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)status;
}
