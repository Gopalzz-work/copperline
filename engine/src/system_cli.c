#include "command_storage.h"
#include "system_cli.h"
#include "system_operation.h"
#include "text.h"

/* Too large for the stack. One process runs one command. */
static CpSystemWork *const cli_work = &cp_command_storage.system; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSimReport cli_report; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

typedef struct {
    const char *scenario;
    const char *output;
    const char *problem;
    bool help;
} Arguments;

static const char usage[] =
    "Usage: copperline simulate system <scenario.json> --output <new-directory>";

static bool value_ok(const char *value)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && value[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && length < (size_t)CP_PATH_CAP
                  && value[0] != '-' && cp_platform_path_ok(value));
}

/* Return the index of the last argument that was used. */
static int read_argument(int argc, char **argv, int index, Arguments *a)
{
    const char *arg = argv[index];
    if (cp_text_is(arg, "--help") || cp_text_is(arg, "-h")) {
        a->help = true;
        return index;
    }
    if (arg[0] != '-') {
        a->problem = a->scenario != NULL || !value_ok(arg)
            ? "Provide exactly one scenario path." : NULL;
        a->scenario = arg;
        return index;
    }
    if (!cp_text_is(arg, "--output") || a->output != NULL || index + 1 >= argc
        || !value_ok(argv[index + 1])) {
        a->problem = "Unknown or repeated option, or an option without a value.";
        return index;
    }
    a->output = argv[index + 1];
    return index + 1;
}

static const char *check_arguments(const Arguments *a)
{
    if (a->problem != NULL) {
        return a->problem;
    }
    if (a->scenario == NULL) {
        return "A scenario path is required.";
    }
    return a->output == NULL ? "The option --output is required." : NULL;
}

static int write_help(FILE *out)
{
    static const char text[] =
        "\nCompile the reviewed Modelica model of a scenario with OpenModelica and run it\n"
        "for each corner of each operating point. Compare the measured values with the\n"
        "requirements. The new directory gets report.json and the values of each run.\n"
        "No input is changed, and an existing path is never replaced.\n"
        "The model is a program that runs as your user. Use only a model that you trust.\n"
        "A pass is evidence for the model only. It is not an approval of the circuit.\n"
        "Trusted machine settings: COPPERLINE_OMC, COPPERLINE_SIM_TIMEOUT_MS.\n"
        "Exits: 0 pass, 1 internal error, 2 invalid input, 3 a limit is not met or the\n"
        "       check is not complete, 4 unsupported model, 5 compile error or external\n"
        "       tool failure, 6 timeout, 7 unavailable installation.\n";
    return fputs(usage, out) == EOF || fputs(text, out) == EOF
        || fflush(out) != 0 ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
}

static int write_report(FILE *out, CpStatus status)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_sim_report_write(&cli_report, &sink) && cp_sink_flush(&sink)
        && fflush(out) == 0 ? (int)status : (int)CP_STATUS_INTERNAL;
}

static int usage_error(const char *problem, FILE *out)
{
    cp_sim_report_reset(&cli_report, cp_system_operation, cp_system_solver);
    cp_error_set(&cli_report.error, CP_STATUS_INPUT, "invalid_input", "usage",
                 problem, usage);
    return write_report(out, cp_sim_conclude(&cli_report));
}

int cp_system_cli_run(int argc, char **argv, FILE *out)
{
    Arguments a = {NULL, NULL, NULL, false};
    if (argc < 3 || argv == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    for (int i = 3; i < argc && a.problem == NULL && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return write_help(out);
    }
    const char *problem = check_arguments(&a);
    if (problem != NULL) {
        return usage_error(problem, out);
    }
    const CpSystemRequest request = {a.scenario, a.output};
    return write_report(out, cp_system_simulate(&request, cli_work,
                                                &cli_report));
}
