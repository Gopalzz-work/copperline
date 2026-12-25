#include "upgrade_cli.h"
#include "check_cli.h"
#include "platform/platform.h"
#include "text.h"
#include "upgrade.h"

/* Too large for the stack. One process runs one command. */
static CpUpgrade cli_upgrade; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char usage_text[] =
    "Usage: copperline upgrade <project> [--to <version>[+<commit>]] [--evidence <file>] [--preview <new-directory>]\n"
    "       copperline upgrade <project> --adopt <digest> [--reviewed] [--preview <directory>] [--output <new-directory>]\n"
    "       copperline upgrade <copy> --back\n"
    "       copperline upgrade <project> --back --from <directory>\n";

static const char help_text[] =
    "\nMove a KiCad project to a newer installed KiCad in two steps. The first\n"
    "command makes a preview and compares it with the original. Its member 'next'\n"
    "has the second command. That command makes a new directory. The original and\n"
    "its KiCad stay as they are, and --back opens the original again.\n"
    "If a newer KiCad saved the project, the first command explains the choices.\n"
    "--back --from then opens the last good revision in another directory.\n"
    "Without --to, the target is the newest installed KiCad that Copperline\n"
    "supports. Copperline does not install software.\n"
    "Trusted machine settings: KICAD_CLI, KICAD_SHARE, COPPERLINE_KICAD_TIMEOUT_MS.\n"
    "Exits: 0 success, 1 internal error, 2 invalid input, 3 blocked or needs a\n"
    "       review, 4 old preview or not in scope, 5 external tool failure,\n"
    "       6 timeout, 7 unavailable installation.\n";

typedef struct {
    CpUpgradeRequest request;
    bool back;
    bool help;
    const char *problem;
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

static const char **find_slot(CpUpgradeRequest *r, const char *name)
{
    const struct {
        const char *name;
        const char **slot;
    } options[] = {
        {"--to", &r->target}, {"--evidence", &r->evidence},
        {"--preview", &r->preview}, {"--adopt", &r->digest},
        {"--output", &r->output}, {"--from", &r->from}};
    for (size_t i = 0U; i < sizeof options / sizeof options[0]; ++i) {
        if (cp_text_is(options[i].name, name)) {
            return options[i].slot;
        }
    }
    return NULL;
}

static bool read_flag(const char *arg, Arguments *a)
{
    bool *flag = NULL;
    if (cp_text_is(arg, "--help") || cp_text_is(arg, "-h")) {
        a->help = true;
        return true;
    }
    if (cp_text_is(arg, "--reviewed")) {
        flag = &a->request.reviewed;
    } else if (cp_text_is(arg, "--back")) {
        flag = &a->back;
    }
    if (flag == NULL) {
        return false;
    }
    a->problem = *flag ? "An option is there two times." : NULL;
    *flag = true;
    return true;
}

/* Return the index of the last argument that was used. */
static int read_argument(int argc, char **argv, int index, Arguments *a)
{
    const char *arg = argv[index];
    if (read_flag(arg, a)) {
        return index;
    }
    if (arg[0] != '-') {
        a->problem = a->request.project != NULL || !value_ok(arg)
            ? "Provide exactly one project path." : NULL;
        a->request.project = arg;
        return index;
    }
    const char **slot = find_slot(&a->request, arg);
    if (slot == NULL || *slot != NULL || index + 1 >= argc
        || !value_ok(argv[index + 1])) {
        a->problem = "Unknown or repeated option, or an option without a value.";
        return index;
    }
    *slot = argv[index + 1];
    return index + 1;
}

static const char *check_arguments(Arguments *a)
{
    CpUpgradeRequest *r = &a->request;
    if (r->project == NULL) {
        return "A project path is required.";
    }
    if (a->back) {
        r->mode = CP_UPGRADE_BACK;
        return r->target != NULL || r->evidence != NULL || r->preview != NULL
            || r->digest != NULL || r->output != NULL || r->reviewed
            ? "The option --back goes with no other option than --from." : NULL;
    }
    if (r->from != NULL) {
        return "The option --from needs --back.";
    }
    if (r->digest == NULL) {
        return r->output != NULL || r->reviewed
            ? "The options --output and --reviewed need --adopt." : NULL;
    }
    r->mode = CP_UPGRADE_ADOPT;
    if (!cp_sha256_text_ok(r->digest)) {
        return "The value of --adopt must be the complete digest of the preview.";
    }
    return r->target != NULL || r->evidence != NULL
        ? "The options --to and --evidence are for a preview, not for --adopt."
        : NULL;
}

static int write_report(FILE *out, CpStatus status)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_upgrade_report_write(&cli_upgrade, false, &sink)
        && cp_sink_flush(&sink) && fflush(out) == 0
        ? (int)status : (int)CP_STATUS_INTERNAL;
}

int cp_upgrade_cli_with(int argc, char **argv, const CpUpgradeCliWork *work,
                        FILE *out)
{
    if (argc < 2 || argv == NULL || work == NULL || work->context == NULL
        || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    /* This is the start of the longest call paths. The engine has one thread. */
    static Arguments a; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    cp_zero_bytes(&a, sizeof a);
    for (int i = 2; i < argc && a.problem == NULL && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return fputs(usage_text, out) == EOF || fputs(help_text, out) == EOF
            || fflush(out) != 0 ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
    }
    a.problem = a.problem == NULL ? check_arguments(&a) : a.problem;
    if (a.problem != NULL) {
        cli_upgrade.request = &a.request;
        cp_error_set(&cli_upgrade.error, CP_STATUS_INPUT, "invalid_input",
                     "usage", a.problem, usage_text);
        (void)cp_copy(cli_upgrade.summary, sizeof cli_upgrade.summary,
                      a.problem);
        return write_report(out, CP_STATUS_INPUT);
    }
    a.request.board = work->board;
    return write_report(out, cp_upgrade_run(&a.request, work->context,
                                            work->check, &cli_upgrade));
}

int cp_upgrade_cli_run(int argc, char **argv, CpContext *context, FILE *out)
{
    const CpUpgradeCliWork work = {context, cp_check_cli_work(), NULL};
    return cp_upgrade_cli_with(argc, argv, &work, out);
}
