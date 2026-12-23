#include "board_proof_cli.h"
#include "board_proof.h"
#include "board_proof_run.h"
#include "command_storage.h"
#include "text.h"

static const char usage[] =
    "Usage: copperline check board <board.kicad_pcb> [--baseline <earlier.kicad_pcb>]";

static const char help[] =
    "\nProve a board with the design rules check of KiCad. KiCad works on private\n"
    "copies, and the project is not changed. The result says pass only if each\n"
    "mandatory check ran with a complete list and found nothing. With --baseline,\n"
    "the result also compares the findings with an earlier state of the board. It\n"
    "never makes a violation acceptable.\n";

typedef struct {
    CpProofRequest request;
    const char *problem;
    bool help;
} Arguments;

bool cp_proof_cli_accepts(int argc, char **argv)
{
    return (bool)(argc > 2 && cp_text_is(argv[1], "check")
                  && cp_text_is(argv[2], "board"));
}

static bool value_ok(const char *value)
{
    return (bool)(value[0] != '\0' && value[0] != '-');
}

/* Return the index of the last argument that was used. */
static int read_argument(int argc, char **argv, int index, Arguments *a)
{
    const char *arg = argv[index];
    if (cp_text_is(arg, "--help") || cp_text_is(arg, "-h")) {
        a->help = true;
        return index;
    }
    if (cp_text_is(arg, "--baseline")) {
        if (index + 1 >= argc || !value_ok(argv[index + 1])
            || a->request.baseline != NULL) {
            a->problem = "The option --baseline needs one path of an earlier board.";
            return index;
        }
        a->request.baseline = argv[index + 1];
        return index + 1;
    }
    if (!value_ok(arg) || a->request.board != NULL) {
        a->problem = "Provide one board path and no unknown option.";
        return index;
    }
    a->request.board = arg;
    return index;
}

static Arguments read_arguments(int argc, char **argv)
{
    static const Arguments none = {{NULL, NULL, NULL}, NULL, false};
    Arguments a = none;
    for (int i = 3; i < argc && a.problem == NULL; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.problem == NULL && a.request.board == NULL) {
        a.problem = "A board path is required.";
    }
    return a;
}

/* A result has the name of the board without its directory. */
static const char *file_name(const char *path)
{
    const char *name = path == NULL ? "" : path;
    for (size_t i = 0U; path != NULL && path[i] != '\0'; ++i) {
        if (path[i] == '/' || path[i] == '\\') {
            name = &path[i + 1U];
        }
    }
    return name;
}

static int write_result(const CpProofRun *run, const char *board,
                        CpStatus status, FILE *out)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    const bool written = run->error.status == CP_STATUS_OK
        ? cp_proof_write(&run->input, &run->result, &sink)
        : cp_proof_write_error(file_name(board), &run->error, &sink);
    if (!written || fputc('\n', out) == EOF || fflush(out) != 0) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)status;
}

int cp_proof_cli_run(int argc, char **argv, FILE *out)
{
    CpProofRun *run = &cp_command_storage.proof;
    const Arguments a = read_arguments(argc, argv);
    if (a.help) {
        return fputs(usage, out) != EOF && fputs(help, out) != EOF
            && fflush(out) == 0 ? (int)CP_STATUS_OK : (int)CP_STATUS_INTERNAL;
    }
    if (a.problem != NULL) {
        cp_error_set(&run->error, CP_STATUS_INPUT, "invalid_input", "usage",
                     a.problem, usage);
        return write_result(run, a.request.board, CP_STATUS_INPUT, out);
    }
    const CpStatus status = cp_proof_run(&a.request, run);
    return write_result(run, a.request.board, status, out);
}
