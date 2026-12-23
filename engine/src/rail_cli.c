#include "command_storage.h"
#include "platform/platform.h"
#include "rail.h"
#include "text.h"

static CpRailRun *const cli_run = &cp_command_storage.rail; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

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
        "Usage: copperline check rails <model.json>\n"
        "Read-only, offline check of the rails and interfaces of a circuit.\n"
        "The rail model names a schematic plan and a requirements file. It states\n"
        "the sources, loads, logic levels, connector roles and sequences.\n"
        "The report gives the margin and the limiting pin of each result. A\n"
        "missing, unreviewed or stale statement does not pass.\n"
        "The check does not verify the design. See not_checked in the report.\n"
        "Exits: 0 complete and inside all stated limits, 1 internal error,\n"
        "       2 invalid input, 3 failed or incomplete check.\n";
    if (fputs(text, out) == EOF || fflush(out) != 0) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)CP_STATUS_OK;
}

static int usage_error(FILE *out, const char *message)
{
    cp_zero_bytes(&cli_run->error, sizeof cli_run->error);
    cp_error_set(&cli_run->error.error, CP_STATUS_INPUT, "invalid_input",
                 "usage", message, "Usage: copperline check rails <model.json>");
    return cp_rail_report_write(cli_run, out) ? (int)CP_STATUS_INPUT
                                               : (int)CP_STATUS_INTERNAL;
}

int cp_rail_cli_run(int argc, char **argv, FILE *out)
{
    if (argv == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    const char *path = NULL;
    for (int i = 3; i < argc; ++i) {
        if (cp_text_is(argv[i], "--help") || cp_text_is(argv[i], "-h")) {
            return write_help(out);
        }
        if (path != NULL || !path_valid(argv[i])) {
            return usage_error(out, argv[i][0] == '-'
                ? "Unknown option." : "Provide exactly one rail model path.");
        }
        path = argv[i];
    }
    if (path == NULL) {
        return usage_error(out, "A rail model path is required.");
    }
    CpStatus status = cp_rail_check_run(path, NULL, cli_run);
    return cp_rail_report_write(cli_run, out) ? (int)status
                                               : (int)CP_STATUS_INTERNAL;
}
