#include "command_storage.h"
#include "pcb.h"
#include "platform/platform.h"
#include "text.h"

/* The storage is too large for the process stack. */
static CpPcbRun *const cli_run = &cp_command_storage.pcb; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char check_usage[] =
    "Usage: copperline check constraints <model.json>";
static const char generate_usage[] =
    "Usage: copperline generate constraints <model.json> --project <schematic directory> --output <new directory>";

static bool path_valid(const char *path)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && path[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && length < (size_t)CP_PATH_CAP
                  && path[0] != '-' && cp_platform_path_ok(path));
}

static int write_help(FILE *out, bool generate)
{
    static const char check[] =
        "\nRead-only, offline calculation of the net classes, the track widths, the\n"
        "clearances and the creepage distances of a circuit. The model names a rail\n"
        "model and a process profile. A missing, unreviewed or stale input does not\n"
        "pass. The report has the digest that each review needs.\n"
        "Exits: 0 complete and without a conflict, 1 internal error,\n"
        "       2 invalid input, 3 conflict or incomplete input.\n";
    static const char write[] =
        "\nDo the check constraints, and then write the project settings and the custom\n"
        "rules for KiCad 10 to a new directory. The project directory is one that\n"
        "copperline generate schematic made. It is only read.\n"
        "Exits: 0 written, 1 internal error, 2 invalid input,\n"
        "       3 conflict or incomplete input. Then nothing is written.\n";
    if (fputs(generate ? generate_usage : check_usage, out) == EOF
        || fputs(generate ? write : check, out) == EOF || fflush(out) != 0) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)CP_STATUS_OK;
}

static int usage_error(FILE *out, const char *message)
{
    cp_error_clear(&cli_run->error);
    cp_error_set(&cli_run->error, CP_STATUS_INPUT, "invalid_input", "usage",
                 message, cli_run->generate ? generate_usage : check_usage);
    return cp_pcb_report_write(cli_run, out) ? (int)CP_STATUS_INPUT
                                              : (int)CP_STATUS_INTERNAL;
}

/* Take one argument, and its value for an option. Return the number of
 * arguments, or 0 for an error. */
static int take(CpPcbRequest *request, bool generate, int left, char **argv)
{
    const char **out = &request->model;
    int used = 1;
    if (generate && cp_text_is(argv[0], "--project")) {
        out = &request->project;
        used = 2;
    } else if (generate && cp_text_is(argv[0], "--output")) {
        out = &request->output;
        used = 2;
    }
    if (*out != NULL || left < used || !path_valid(argv[used - 1])) {
        return 0;
    }
    *out = argv[used - 1];
    return used;
}

int cp_pcb_cli_run(int argc, char **argv, FILE *out)
{
    if (argv == NULL || out == NULL || argc < 2) {
        return (int)CP_STATUS_INTERNAL;
    }
    const bool generate = cp_text_is(argv[1], "generate");
    CpPcbRequest request = {NULL, NULL, NULL};
    cli_run->generate = generate;
    for (int i = 3; i < argc; ++i) {
        if (cp_text_is(argv[i], "--help") || cp_text_is(argv[i], "-h")) {
            return write_help(out, generate);
        }
    }
    for (int i = 3; i < argc;) {
        int used = take(&request, generate, argc - i, &argv[i]);
        if (used == 0) {
            return usage_error(out, argv[i][0] == '-'
                ? "An option is unknown, or it has no valid value."
                : "Provide exactly one constraint model path.");
        }
        i += used;
    }
    if (request.model == NULL
        || (generate && (request.project == NULL || request.output == NULL))) {
        return usage_error(out, generate
            ? "A constraint model, a project and an output are required."
            : "A constraint model path is required.");
    }
    CpStatus status = cp_pcb_run(&request, cli_run);
    return cp_pcb_report_write(cli_run, out) ? (int)status
                                              : (int)CP_STATUS_INTERNAL;
}
