#include "drawings_cli.h"
#include "drawings.h"
#include "text.h"

/* Too large for the stack. One process runs one command. */
static CpDrawings cli_review; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

typedef struct {
    CpDrawingsRequest request;
    bool help;
    bool failed;
} Arguments;

static const char usage[] =
    "Usage: copperline generate review <project> --output <new-directory> [--facts <review-facts.json>]";

static const char help[] =
    "\nMake a review package from a KiCad 10 project: drawings in black on white,\n"
    "a page for each sheet, a pin index from the netlist, connector tables and\n"
    "separate lists for electrical findings, open pins, unfitted parts and\n"
    "drawing findings. Open index.html. The project is not changed.\n"
    "--facts adds what a person states: socket positions, mating views, harness\n"
    "wires, destinations, operating ranges, test points and the print paper.\n"
    "Trusted machine settings: KICAD_CLI, KICAD_SHARE, COPPERLINE_KICAD_TIMEOUT_MS.\n"
    "Exits: 0 complete without an error, 1 internal error, 2 invalid input,\n"
    "       3 an electrical error, a drawing error or an incomplete review,\n"
    "       4 unsupported format, 5 external tool failure, 6 timeout,\n"
    "       7 unavailable installation. With 3 the package is there.\n";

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
        a->failed = (bool)(a->request.project != NULL || !value_ok(arg));
        a->request.project = arg;
        return index;
    }
    const char **slot = NULL;
    if (cp_text_is(arg, "--output")) {
        slot = &a->request.output;
    } else if (cp_text_is(arg, "--facts")) {
        slot = &a->request.facts;
    }
    if (slot == NULL || *slot != NULL || index + 1 >= argc
        || !value_ok(argv[index + 1])) {
        a->failed = true;
        return index;
    }
    *slot = argv[index + 1];
    return index + 1;
}

int cp_drawings_cli_run(int argc, char **argv, CpContext *context, FILE *out)
{
    if (argc < 3 || argv == NULL || context == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    Arguments a;
    cp_zero_bytes(&a, sizeof a);
    for (int i = 3; i < argc && !a.failed && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return fputs(usage, out) == EOF || fputs(help, out) == EOF
            || fflush(out) != 0 ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
    }
    CpStatus status = CP_STATUS_INPUT;
    if (a.failed || a.request.project == NULL || a.request.output == NULL) {
        cp_error_set(&cli_review.error, CP_STATUS_INPUT, "invalid_input",
            "usage", "Provide one project and one --output directory.", usage);
    } else {
        status = cp_drawings_run(context, &a.request, &cli_review);
    }
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_drawings_report_write(&cli_review, &sink, false)
        ? (int)status : (int)CP_STATUS_INTERNAL;
}
