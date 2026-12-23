#include "vary_cli.h"
#include <signal.h>
#include "check_cli.h"
#include "text.h"
#include "vary_run.h"

/* Too large for the stack. One process runs one command. */
static CpVariation cli_study; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* The user asked to stop. Only the handler sets it. */
static volatile sig_atomic_t stop_requested; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

typedef void (*Action)(int);

/* The actions of SIGINT and SIGTERM before the study. */
static Action earlier_actions[2]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

typedef struct {
    CpVaryRequest request;
    const char *problem;
    bool help;
} Arguments;

static const char usage[] =
    "Usage: copperline simulate variation <project> --study <study.json> --bench <bench.json> --requirements <requirements.json> --output <new-directory> [--replay <earlier-directory>]";

static const char help[] =
    "\nRun the corners of a reviewed test bench, and then the nominal circuit, a\n"
    "sensitivity study and random samples of a reviewed variation study with\n"
    "ngspice. A study never replaces a limit, a corner or a physical test. The\n"
    "output directory gets the evidence of the corners, variation.json and\n"
    "samples.csv. --replay compares each sample with an earlier output directory.\n"
    "Ctrl+C stops the study after the current simulation and keeps its results.\n"
    "Before the first simulation, it ends the command without an output directory.\n"
    "The project is not changed.\n"
    "Trusted machine settings: COPPERLINE_NGSPICE, COPPERLINE_SIM_TIMEOUT_MS,\n"
    "KICAD_CLI, KICAD_SHARE, COPPERLINE_KICAD_TIMEOUT_MS.\n"
    "Exits: 0 pass, 1 internal error, 2 invalid input, 3 a violation, a missing\n"
    "       result, a missing review or a different replay, 4 unsupported format,\n"
    "       5 external tool failure, 6 timeout, 7 unavailable installation.\n";

/* Signals */

/* Some systems restore the default action before they call the handler. So it
 * is installed again: a second signal has no other effect, and the simulator
 * never runs without the program that limits its time. */
static void request_stop(int number)
{
    (void)signal(number, request_stop);
    stop_requested = 1;
}

/* A signal that the caller ignores stays ignored. */
static Action install(int number)
{
    const Action before = signal(number, request_stop);
    if (before == SIG_IGN) {
        (void)signal(number, SIG_IGN);
    }
    return before;
}

static void restore(int number, Action before)
{
    if (before != SIG_ERR) {
        (void)signal(number, before);
    }
}

static void watch_signals(bool on)
{
    if (on) {
        stop_requested = 0;
        earlier_actions[0] = install(SIGINT);
        earlier_actions[1] = install(SIGTERM);
    } else {
        restore(SIGINT, earlier_actions[0]);
        restore(SIGTERM, earlier_actions[1]);
    }
}

#ifdef COPPERLINE_TEST_FAULTS
/* A test of the program sends the signal after a number of simulations. */
static void raise_for_test(const char *name, size_t done)
{
    char text[CP_NAME_CAP] = {0};
    size_t value = 0U;
    size_t i = 0U;
    if (stop_requested != 0
        || cp_platform_env_get(name, text, sizeof text) != CP_ENV_OK) {
        return;
    }
    while (i < 6U && text[i] >= '0' && text[i] <= '9') {
        value = value * 10U + (size_t)(text[i] - '0');
        i++;
    }
    if (i > 0U && text[i] == '\0' && done >= value) {
        (void)raise(SIGTERM);
    }
}
#endif

static bool must_stop(bool corners, size_t done)
{
#ifdef COPPERLINE_TEST_FAULTS
    raise_for_test(corners ? "COPPERLINE_TEST_CANCEL_CORNERS"
                           : "COPPERLINE_TEST_CANCEL_AFTER", done);
#else
    (void)corners;
    (void)done;
#endif
    return (bool)(stop_requested != 0);
}

/* Arguments */

static const char wrong_path[] =
    "A path is empty or too long, it starts with '-', or it has a quotation mark or a control character.";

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
    if (cp_text_is(name, "--study")) {
        return &a->request.study;
    }
    if (cp_text_is(name, "--bench")) {
        return &a->request.simulation.bench;
    }
    if (cp_text_is(name, "--requirements")) {
        return &a->request.simulation.requirements;
    }
    if (cp_text_is(name, "--replay")) {
        return &a->request.replay;
    }
    return cp_text_is(name, "--output") ? &a->request.simulation.output : NULL;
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
        if (a->request.simulation.project != NULL) {
            a->problem = "Provide exactly one project path.";
        } else if (!value_ok(arg)) {
            a->problem = wrong_path;
        }
        a->request.simulation.project = arg;
        return index;
    }
    const char **slot = find_slot(a, arg);
    if (slot == NULL || *slot != NULL || index + 1 >= argc) {
        a->problem = "Unknown or repeated option, or an option without a value.";
        return index;
    }
    if (!value_ok(argv[index + 1])) {
        a->problem = wrong_path;
        return index;
    }
    *slot = argv[index + 1];
    return index + 1;
}

static bool is_complete(const CpVaryRequest *request)
{
    return (bool)(request->simulation.project != NULL
                  && request->simulation.bench != NULL
                  && request->simulation.requirements != NULL
                  && request->simulation.output != NULL
                  && request->study != NULL);
}

/* Output */

static int write_report(FILE *out, CpStatus status)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    cp_sink_bytes(&sink, cli_study.json, cli_study.json_length);
    return cli_study.json_length > 0U && cp_sink_flush(&sink)
        && fflush(out) == 0 ? (int)status : (int)CP_STATUS_INTERNAL;
}

static int usage_error(const char *problem, FILE *out)
{
    CpSink sink;
    CpSimReport *report = &cli_study.simulation.report;
    cp_sim_report_reset(report, "simulate_circuit", "ngspice");
    cp_error_set(&report->error, CP_STATUS_INPUT, "invalid_input", "usage",
                 problem, usage);
    cp_sink_buffer(&sink, cli_study.json, sizeof cli_study.json);
    if (!cp_vary_report_write(&cli_study, &sink)
        || cp_sink_overflowed(&sink)) {
        return (int)CP_STATUS_INTERNAL;
    }
    cli_study.json_length = sink.len;
    return write_report(out, CP_STATUS_INPUT);
}

static int run_study(const CpVaryRequest *request, CpContext *context,
                     FILE *out)
{
    cli_study.simulation.check = cp_check_cli_storage();
    return write_report(out, cp_vary_simulate(request, context, &cli_study));
}

int cp_vary_cli_run(int argc, char **argv, CpContext *context, FILE *out)
{
    Arguments a;
    if (argc < 3 || argv == NULL || context == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    cp_zero_bytes(&a, sizeof a);
    a.request.stop = must_stop;
    a.request.watch = watch_signals;
    for (int i = 3; i < argc && a.problem == NULL && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return fputs(usage, out) == EOF || fputs(help, out) == EOF
            || fflush(out) != 0 ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
    }
    if (a.problem == NULL && !is_complete(&a.request)) {
        a.problem = "A project path, --study, --bench, --requirements and --output are required.";
    }
    return a.problem != NULL ? usage_error(a.problem, out)
                             : run_study(&a.request, context, out);
}
