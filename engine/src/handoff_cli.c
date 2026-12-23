#include "command_storage.h"
#include "handoff.h"
#include "review_sign.h"
#include "text.h"

/* Too large for the stack. One process runs one command. */
static CpHandoff *const cli_handoff = &cp_command_storage.handoff; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char generate_usage[] =
    "Usage: copperline generate handoff <name.review.json> --output <new-directory> [--require approved]";
static const char check_usage[] =
    "Usage: copperline check handoff <directory> [--require approved]";

static const char generate_help[] =
    "\nCopy each file of a review to a new directory, with a list of all digests, a\n"
    "page for the person who reviews it, and the requirements matrix. Without a\n"
    "valid approval, the package has the mark of a draft. --require approved\n"
    "writes nothing without an approval. No option can set an approval.\n"
    "Exits: 0 complete, 1 internal error, 2 invalid input, 3 incomplete. Then the\n"
    "       report says if the package was written.\n";
static const char check_help[] =
    "\nCalculate each digest, each result and the approval of a package again. This\n"
    "changes no file and does not need KiCad.\n"
    "Exits: 0 complete and unchanged, 1 internal error, 2 invalid input,\n"
    "       3 incomplete, changed, or not approved with --require approved.\n";

static bool value_ok(const char *value)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && value[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && length < (size_t)CP_PATH_CAP
                  && value[0] != '-' && cp_platform_path_ok(value));
}

/* Return the index of the last argument that was used, or 0 for an error. */
static int read_argument(int argc, char **argv, int index, bool generate,
                         CpHandoffRequest *request)
{
    const char *arg = argv[index];
    const char *value = index + 1 < argc ? argv[index + 1] : "";
    if (cp_text_is(arg, "--require")) {
        if (request->require_approved || !cp_text_is(value, "approved")) {
            return 0;
        }
        request->require_approved = true;
        return index + 1;
    }
    if (generate && cp_text_is(arg, "--output")) {
        if (request->output != NULL || !value_ok(value)) {
            return 0;
        }
        request->output = value;
        return index + 1;
    }
    if (request->input != NULL || !value_ok(arg)) {
        return 0;
    }
    request->input = arg;
    return index;
}

static const char *read_arguments(int argc, char **argv, bool generate,
                                  CpHandoffRequest *request)
{
    for (int i = 3; i < argc; ++i) {
        i = read_argument(argc, argv, i, generate, request);
        if (i == 0) {
            return "Unknown or repeated option, or an option without a valid value.";
        }
    }
    if (request->input == NULL || (generate && request->output == NULL)) {
        return generate ? "A review file and --output are required."
                        : "The directory of a package is required.";
    }
    return NULL;
}

int cp_handoff_cli_run(int argc, char **argv, FILE *out)
{
    CpHandoffRequest request = {NULL, NULL, false};
    CpSink sink;
    if (argc < 3 || argv == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    const bool generate = cp_text_is(argv[1], "generate");
    for (int i = 3; i < argc; ++i) {
        if (cp_text_is(argv[i], "--help") || cp_text_is(argv[i], "-h")) {
            return fputs(generate ? generate_usage : check_usage, out) == EOF
                || fputs(generate ? generate_help : check_help, out) == EOF
                || fflush(out) != 0 ? (int)CP_STATUS_INTERNAL
                                    : (int)CP_STATUS_OK;
        }
    }
    const char *problem = read_arguments(argc, argv, generate, &request);
    if (problem != NULL) {
        cli_handoff->generate = generate;
        cp_error_set(&cli_handoff->error, CP_STATUS_INPUT, "invalid_input",
                     "usage", problem, generate ? generate_usage : check_usage);
    } else if (generate) {
        (void)cp_handoff_generate(&request, cp_review_authority(),
                                  cli_handoff);
    } else {
        (void)cp_handoff_check(&request, cp_review_authority(), cli_handoff);
    }
    cp_sink_file(&sink, out);
    return cp_handoff_report(cli_handoff, &sink) && cp_sink_flush(&sink)
        ? (int)cli_handoff->error.status : (int)CP_STATUS_INTERNAL;
}
