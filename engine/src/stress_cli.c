#include "command_storage.h"
#include "platform/platform.h"
#include "stress.h"
#include "text.h"

/* The storage is too large for the process stack. */
static CpStressRun *const cli_run = &cp_command_storage.stress; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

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
        "Usage: copperline check stress <model.json>\n"
        "Read-only, offline check of derating, tolerances and faults.\n"
        "The stress model names a rail model. It states the ambient temperature,\n"
        "the derating policy, the stress and the limits of each part, what each pin\n"
        "survives, the protection parts and the faults.\n"
        "The report gives the margin of each result, its curve and its policy, and\n"
        "it follows each fault to all pins that it reaches. A missing, unreviewed\n"
        "or stale statement does not pass.\n"
        "A pass is a calculation. It is not a test and does not show compliance.\n"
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
                 "usage", message, "Usage: copperline check stress <model.json>");
    return cp_stress_report_write(cli_run, out) ? (int)CP_STATUS_INPUT
                                               : (int)CP_STATUS_INTERNAL;
}

int cp_stress_cli_run(int argc, char **argv, FILE *out)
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
                ? "Unknown option." : "Provide exactly one stress model path.");
        }
        path = argv[i];
    }
    if (path == NULL) {
        return usage_error(out, "A stress model path is required.");
    }
    CpStatus status = cp_stress_check_run(path, NULL, cli_run);
    return cp_stress_report_write(cli_run, out) ? (int)status
                                               : (int)CP_STATUS_INTERNAL;
}
