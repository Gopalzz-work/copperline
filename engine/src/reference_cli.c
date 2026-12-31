#include "reference_cli.h"
#include "reference_report.h"
#include "text.h"

/* The state is too large for the process stack. One process runs one check. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static CpRefWork cli_work;

typedef struct {
    CpRefRequest request;
    const char *problem;
    bool circuit;
    bool help;
} CliArguments;

static bool path_valid(const char *path)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && path[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && length < (size_t)CP_PATH_CAP
                  && path[0] != '-' && cp_printable(path));
}

static int write_help(FILE *out)
{
    const char *text =
        "Usage: copperline check reference <file.json> [--reviewed <binding.json>]\n"
        "                                              [--circuit-json]\n"
        "Read-only, offline check of the instances of reference circuits.\n"
        "With a design file, it checks each instance against the limits of its\n"
        "reviewed circuit. With a circuit file, it gives the digest and the\n"
        "status of the review of the circuit.\n"
        "--reviewed compares an earlier binding object and names each\n"
        "requirement, calculation and test that needs a review.\n"
        "--circuit-json writes the instances as Circuit JSON if the check has\n"
        "no blockers. Otherwise it writes the report.\n"
        "Exits: 0 no blockers, 1 internal error, 2 invalid input,\n"
        "       3 failed or incomplete check, 4 a pin number that Circuit JSON\n"
        "       cannot state.\n";
    if (fputs(text, out) == EOF || fflush(out) != 0) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)CP_STATUS_OK;
}

static int write_report(CpStatus status, FILE *out)
{
    return cp_ref_report_write(&cli_work, status, out)
               ? (int)status : (int)CP_STATUS_INTERNAL;
}

static int usage_error(FILE *out, const char *message)
{
    cp_zero_bytes(&cli_work, sizeof cli_work);
    cp_error_set(&cli_work.error, CP_STATUS_INPUT, "invalid_input", "usage",
        message,
        "Usage: copperline check reference <file.json> [--reviewed <binding.json>] [--circuit-json]");
    return write_report(CP_STATUS_INPUT, out);
}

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
    if (cp_text_is(arg, "--circuit-json")) {
        a->problem = a->circuit ? "Repeated --circuit-json." : NULL;
        a->circuit = true;
        return index;
    }
    if (arg[0] == '-') {
        a->problem = "Unknown option.";
    } else if (a->request.path != NULL || !path_valid(arg)) {
        a->problem = "Provide exactly one file path.";
    } else {
        a->request.path = arg;
    }
    return index;
}

static int write_circuit(FILE *out)
{
    if (!cli_work.has_design) {
        return usage_error(out, "--circuit-json needs a design file.");
    }
    if (cp_ref_circuit_write(&cli_work, out)) {
        return (int)CP_STATUS_OK;
    }
    return cli_work.error.status == CP_STATUS_SCOPE
               ? write_report(CP_STATUS_SCOPE, out) : (int)CP_STATUS_INTERNAL;
}

int cp_ref_cli_run(int argc, char **argv, FILE *out)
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
    if (arguments.problem == NULL && arguments.request.path == NULL) {
        arguments.problem = "A design or circuit file is required.";
    }
    if (arguments.problem != NULL) {
        return usage_error(out, arguments.problem);
    }
    CpStatus status = cp_ref_run(&arguments.request, &cli_work);
    return status == CP_STATUS_OK && arguments.circuit
               ? write_circuit(out) : write_report(status, out);
}
