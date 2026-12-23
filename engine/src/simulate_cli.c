#include "simulate_cli.h"
#include "check_cli.h"
#include "simulate.h"
#include "text.h"

/* Too large for the stack. One process runs one command. */
static CpSimulation cli_simulation; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

typedef struct {
    CpSimulateRequest request;
    const char *problem;
    bool help;
} Arguments;

static const char usage[] =
    "Usage: copperline simulate circuit <project> --bench <bench.json> --requirements <requirements.json> --output <new-directory>";

static const char help[] =
    "\nRun the tests of a reviewed test bench with ngspice on the netlist that KiCad\n"
    "exports from a private copy of the project. Compare each measured value with\n"
    "the limits of a requirement. The output directory gets the input, the result\n"
    "and the log of each run, and the report. The project is not changed.\n"
    "Trusted machine settings: COPPERLINE_NGSPICE, COPPERLINE_SIM_TIMEOUT_MS,\n"
    "KICAD_CLI, KICAD_SHARE, COPPERLINE_KICAD_TIMEOUT_MS.\n"
    "Exits: 0 pass, 1 internal error, 2 invalid input, 3 a violation or a missing\n"
    "       result, 4 unsupported format, 5 external tool failure, 6 timeout,\n"
    "       7 unavailable installation.\n";

static bool value_ok(const char *value)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && value[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && length < (size_t)CP_PATH_CAP
                  && value[0] != '-' && cp_platform_path_ok(value));
}

static const char **find_slot(Arguments *a, const char *name)
{
    if (cp_text_is(name, "--bench")) {
        return &a->request.bench;
    }
    if (cp_text_is(name, "--requirements")) {
        return &a->request.requirements;
    }
    return cp_text_is(name, "--output") ? &a->request.output : NULL;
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
        a->problem = a->request.project != NULL || !value_ok(arg)
            ? "Provide exactly one project path." : NULL;
        a->request.project = arg;
        return index;
    }
    const char **slot = find_slot(a, arg);
    if (slot == NULL || *slot != NULL || index + 1 >= argc
        || !value_ok(argv[index + 1])) {
        a->problem = "Unknown or repeated option, or an option without a value.";
        return index;
    }
    *slot = argv[index + 1];
    return index + 1;
}

static int write_report(FILE *out, CpStatus status)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_sim_report_write(&cli_simulation.report, &sink)
        && cp_sink_flush(&sink) && fflush(out) == 0
        ? (int)status : (int)CP_STATUS_INTERNAL;
}

static int usage_error(const char *problem, FILE *out)
{
    CpSimReport *report = &cli_simulation.report;
    cp_sim_report_reset(report, "simulate_circuit", "ngspice");
    cp_error_set(&report->error, CP_STATUS_INPUT, "invalid_input", "usage",
                 problem, usage);
    return write_report(out, cp_sim_conclude(report));
}

static int run_circuit(int argc, char **argv, CpContext *context, FILE *out)
{
    Arguments a;
    cp_zero_bytes(&a, sizeof a);
    for (int i = 3; i < argc && a.problem == NULL && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return fputs(usage, out) == EOF || fputs(help, out) == EOF
            || fflush(out) != 0 ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
    }
    if (a.problem == NULL
        && (a.request.project == NULL || a.request.bench == NULL
            || a.request.requirements == NULL || a.request.output == NULL)) {
        a.problem = "A project path, --bench, --requirements and --output are required.";
    }
    cli_simulation.check = cp_check_cli_storage();
    return a.problem != NULL ? usage_error(a.problem, out)
        : write_report(out, cp_simulate_circuit(&a.request, context,
                                                &cli_simulation));
}

int cp_simulate_cli_run(int argc, char **argv, CpContext *context, FILE *out)
{
    if (argc < 2 || argv == NULL || context == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (argc >= 3 && cp_text_is(argv[2], "circuit")) {
        return run_circuit(argc, argv, context, out);
    }
    return usage_error("Use 'copperline simulate circuit'.", out);
}
