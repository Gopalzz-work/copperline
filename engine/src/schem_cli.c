#include "platform/platform.h"
#include "command_storage.h"
#include "schem_cli.h"
#include "schem_run.h"
#include "text.h"

/* The state is too large for the process stack. */
static CpSchemRun *const cli_run = &cp_command_storage.schematic; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

typedef struct {
    CpSchemRequest request;
    const char *problem;
    bool help;
} Arguments;

static bool value_ok(const char *value)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && value[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && length < (size_t)CP_PATH_CAP
                  && value[0] != '-' && cp_platform_path_ok(value));
}

static int write_help(FILE *out)
{
    static const char text[] =
        "Usage: copperline generate schematic <plan.json> --output <new-directory>\n"
        "           [--previous <project-directory>]\n"
        "           [--local-symbols keep|replace --review <digest>]\n"
        "Write an editable KiCad 10 project from a Circuit JSON file and part\n"
        "records. The project is a draft. The output directory must not exist.\n"
        "--previous reads the local symbols of an earlier revision. It is not\n"
        "changed. Changed evidence gives a preview and needs a decision.\n"
        "Trusted machine settings: KICAD_CLI, KICAD_SHARE, COPPERLINE_KICAD_TIMEOUT_MS.\n"
        "Exits: 0 generated, 1 internal error, 2 invalid input or refused design,\n"
        "       3 a decision is necessary, 5 external tool failure, 6 timeout,\n"
        "       7 unavailable installation.\n";
    return fputs(text, out) == EOF || fflush(out) != 0
        ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
}

static int usage_error(FILE *out, const char *message)
{
    cp_error_set(&cli_run->error.error, CP_STATUS_INPUT, "invalid_input",
        "usage", message,
        "Usage: copperline generate schematic <plan.json> --output <new-directory> [--previous <project-directory>] [--local-symbols keep|replace --review <digest>]");
    return cp_schem_report_write(cli_run, out) ? (int)CP_STATUS_INPUT
                                               : (int)CP_STATUS_INTERNAL;
}

static void set_local(Arguments *a, const char *value)
{
    if (cp_text_is(value, "keep")) {
        a->request.local = CP_LOCAL_KEEP;
    } else if (cp_text_is(value, "replace")) {
        a->request.local = CP_LOCAL_REPLACE;
    } else {
        a->problem = "The value of --local-symbols is keep or replace.";
    }
}

/* Read the argument at index. Return the index of its last value. */
static int read_argument(int argc, char **argv, int index, Arguments *a)
{
    const char *arg = argv[index];
    const char *local = NULL;
    const char **slot = NULL;
    if (cp_text_is(arg, "--help") || cp_text_is(arg, "-h")) {
        a->help = true;
        return index;
    }
    if (arg[0] != '-') {
        a->problem = a->request.plan != NULL || !value_ok(arg)
            ? "Provide exactly one plan path." : NULL;
        a->request.plan = arg;
        return index;
    }
    if (cp_text_is(arg, "--output")) {
        slot = &a->request.output;
    } else if (cp_text_is(arg, "--previous")) {
        slot = &a->request.previous;
    } else if (cp_text_is(arg, "--review")) {
        slot = &a->request.review;
    } else if (cp_text_is(arg, "--local-symbols")
               && a->request.local == CP_LOCAL_UNSTATED) {
        slot = &local;
    }
    if (slot == NULL || *slot != NULL || index + 1 >= argc
        || !value_ok(argv[index + 1])) {
        a->problem = "Unknown or repeated option, or an option without a value.";
        return index;
    }
    *slot = argv[index + 1];
    if (local != NULL) {
        set_local(a, local);
    }
    return index + 1;
}

static const char *check_arguments(const Arguments *a)
{
    if (a->request.plan == NULL || a->request.output == NULL) {
        return "A plan path and --output are required.";
    }
    if ((a->request.local == CP_LOCAL_UNSTATED) != (a->request.review == NULL)) {
        return "Use --local-symbols and --review together.";
    }
    if (a->request.local != CP_LOCAL_UNSTATED && a->request.previous == NULL) {
        return "The option --local-symbols needs --previous.";
    }
    return NULL;
}

int cp_schem_cli_run(int argc, char **argv, FILE *out)
{
    if (argv == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    Arguments a;
    cp_zero_bytes(&a, sizeof a);
    for (int i = 3; i < argc && a.problem == NULL && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return write_help(out);
    }
    if (a.problem == NULL) {
        a.problem = check_arguments(&a);
    }
    if (a.problem != NULL) {
        return usage_error(out, a.problem);
    }
    CpStatus status = cp_schem_run(&a.request, cli_run);
    return cp_schem_report_write(cli_run, out) ? (int)status
                                               : (int)CP_STATUS_INTERNAL;
}
