#include "command_storage.h"
#include "relayout.h"
#include "text.h"

/* The state is too large for the process stack. */
static CpRelayout *const cli_run = &cp_command_storage.relayout; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

typedef struct {
    CpRelayoutRequest request;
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
        "Usage: copperline relayout <project-dir-or-file> --sheet <file>\n"
        "           --output <new-directory> [--block <REF>] [--lock <uuid>]...\n"
        "Move the blocks of one KiCad 10 sheet to new places. The result is a copy of\n"
        "the project. Connections, symbols, texts and identifiers do not change. The\n"
        "output directory must not exist, and the source project is not changed.\n"
        "--sheet is the file name of the sheet, for example power.kicad_sch.\n"
        "--block moves only the group of blocks with this part, at most 25 parts.\n"
        "--lock keeps the block of the element with this identifier in its place.\n"
        "Exits: 0 written, 1 internal error, 2 invalid input or refused sheet.\n";
    return fputs(text, out) == EOF || fflush(out) != 0
        ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
}

static int usage_error(FILE *out, const char *message)
{
    cp_error_set(&cli_run->error.error, CP_STATUS_INPUT, "invalid_input",
        "usage", message,
        "Usage: copperline relayout <project-dir-or-file> --sheet <file> --output <new-directory> [--block <REF>] [--lock <uuid>]...");
    return cp_relayout_report_write(cli_run, out) ? (int)CP_STATUS_INPUT
                                                   : (int)CP_STATUS_INTERNAL;
}

/* Read the argument at index. Return the index of its last value. */
static int read_argument(int argc, char **argv, int index, Arguments *a)
{
    const char *arg = argv[index];
    const char **slot = NULL;
    CpRelayoutRequest *r = &a->request;
    if (cp_text_is(arg, "--help") || cp_text_is(arg, "-h")) {
        a->help = true;
        return index;
    }
    if (arg[0] != '-') {
        a->problem = r->project != NULL || !value_ok(arg)
            ? "Provide exactly one project path." : NULL;
        r->project = arg;
        return index;
    }
    if (cp_text_is(arg, "--sheet")) {
        slot = &r->sheet;
    } else if (cp_text_is(arg, "--output")) {
        slot = &r->output;
    } else if (cp_text_is(arg, "--block")) {
        slot = &r->block;
    } else if (cp_text_is(arg, "--lock")
               && r->lock_count < (size_t)CP_RELAYOUT_MAX_LOCKS) {
        slot = &r->locks[r->lock_count];
        r->lock_count++;
    }
    if (slot == NULL || *slot != NULL || index + 1 >= argc
        || !value_ok(argv[index + 1])) {
        a->problem = "Unknown or repeated option, too many locks, or an option without a value.";
        return index;
    }
    *slot = argv[index + 1];
    return index + 1;
}

int cp_relayout_cli_run(CpContext *context, int argc, char **argv, FILE *out)
{
    if (context == NULL || argv == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    Arguments a;
    cp_zero_bytes(&a, sizeof a);
    for (int i = 2; i < argc && a.problem == NULL && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return write_help(out);
    }
    if (a.problem == NULL && (a.request.project == NULL
                              || a.request.sheet == NULL
                              || a.request.output == NULL)) {
        a.problem = "A project path, --sheet and --output are required.";
    }
    if (a.problem != NULL) {
        return usage_error(out, a.problem);
    }
    const CpStatus status = cp_relayout_run(context, &a.request, cli_run);
    return cp_relayout_report_write(cli_run, out) ? (int)status
                                                   : (int)CP_STATUS_INTERNAL;
}
