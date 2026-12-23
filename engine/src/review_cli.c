#include "review_cli.h"
#include "platform/platform.h"
#include "review_internal.h"
#include "text.h"

typedef struct {
    const char *input;
    const char *problem;
    bool require_approved;
    bool help;
} Arguments;

/* Too large for the stack. One process runs one command. */
static CpReview review; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char *const usage =
    "Usage: copperline review <name.review.json> [--require approved]";

static const char *const help_text =
    "\nShow what the evidence of a design proves, which decisions of a person are\n"
    "open, and if this exact revision is approved. This writes no file, and it does\n"
    "not need KiCad.\n"
    "  --require approved  Exit with 3 when the revision is a draft.\n"
    "The report names each result and each item that blocks the approval.\n"
    "Exits: 0 the report is complete, also for a draft, 1 internal error, 2 invalid\n"
    "       input, 3 a draft with --require approved or an open transaction.\n";

/* Return the index of the last argument that was used. */
static int read_argument(int argc, char **argv, int index, Arguments *a)
{
    const char *arg = argv[index];
    if (cp_text_is(arg, "--help") || cp_text_is(arg, "-h")) {
        a->help = true;
        return index;
    }
    if (arg[0] != '-') {
        a->problem = a->input != NULL || !cp_platform_path_ok(arg)
            ? "Provide exactly one review file." : NULL;
        a->input = arg;
        return index;
    }
    if (!cp_text_is(arg, "--require") || a->require_approved
        || index + 1 >= argc || !cp_text_is(argv[index + 1], "approved")) {
        a->problem = "Unknown or repeated option, or another value than 'approved' for --require.";
        return index;
    }
    a->require_approved = true;
    return index + 1;
}

/* Write the report. The exit status is that of the error in it. */
static int finish(FILE *out)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_review_report(&review, &sink) && cp_sink_flush(&sink)
        ? (int)review.error.status : (int)CP_STATUS_INTERNAL;
}

static int show(const Arguments *a, const CpAuthoritySource *source, FILE *out)
{
    char summary[CP_SUMMARY_CAP];
    if (cp_review_read(a->input, source, &review) && a->require_approved
        && !review.approved) {
        cp_review_summary(&review, summary);
        cp_error_set(&review.error, CP_STATUS_GATE, "not_approved",
            "not_approved", summary,
            "Correct each result in 'blocking', and ask a person for a decision about each item in it.");
    }
    return finish(out);
}

int cp_review_cli_run(int argc, char **argv, FILE *out)
{
    Arguments a = {NULL, NULL, false, false};
    /* The method that proves a person is not decided. Until then no record is
     * proved, and each approval and each waiver in a history is refused. */
    const CpAuthoritySource *source = NULL;
    if (argc < 2 || argv == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    cp_error_clear(&review.error);
    /* The commands that write a decision start here, before the options. */
    for (int i = 2; i < argc && a.problem == NULL && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return fputs(usage, out) == EOF || fputs(help_text, out) == EOF
            || fflush(out) != 0 ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
    }
    if (a.problem == NULL && a.input == NULL) {
        a.problem = "A review file is required.";
    }
    if (a.problem != NULL) {
        cp_error_set(&review.error, CP_STATUS_INPUT, "invalid_input", "usage",
                     a.problem, usage);
        return finish(out);
    }
    return show(&a, source, out);
}
