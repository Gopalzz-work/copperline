#include "review_cli.h"
#include "command_storage.h"
#include "platform/platform.h"
#include "review_decide.h"
#include "review_internal.h"
#include "review_sign.h"
#include "text.h"

/* What the command does. The first values are those of CpDecisionAction. */
typedef enum {
    MODE_APPROVE = 0,
    MODE_REJECT = 1,
    MODE_WAIVE = 2,
    MODE_REOPEN = 3,
    MODE_SIGN = 4,
    MODE_SHOW = 5
} Mode;

enum {
    OPTION_MANIFEST = 0,
    OPTION_PERSON = 1,
    OPTION_REASON = 2,
    OPTION_RISK = 3,
    OPTION_EXPIRES = 4,
    OPTION_KEY = 5,
    OPTION_COUNT = 6,
    MODES = 6
};

typedef struct {
    const char *input;
    const char *problem;
    /* The items or rows, or the number of the record to sign. */
    const char *targets[CP_DECISION_TARGETS];
    size_t target_count;
    const char *values[OPTION_COUNT];
    Mode mode;
    bool require_approved;
    bool help;
} Arguments;

/* Too large for the stack. One process runs one command. */
static CpReview *const cli_review = &cp_command_storage.review; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpReviewRecord record; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

/* One line for each mode, in the order of the modes. */
static const char *const usage[MODES] = {
    "copperline review <name.review.json> --approve all|<item>... --manifest <digest> --person <name> [--reason <text>]",
    "copperline review <name.review.json> --reject <item>... --person <name> --reason <text> [--manifest <digest>]",
    "copperline review <name.review.json> --waive <row> --manifest <digest> --person <name> --reason <text> --risk <text> --expires <date>|revision",
    "copperline review <name.review.json> --reopen <item-or-row>... --person <name> --reason <text> [--manifest <digest>]",
    "copperline review <name.review.json> --sign <number> --key <key-file>",
    "copperline review <name.review.json> [--require approved]"};

static const char *const help_text =
    "\nShow what the evidence of a design proves, which decisions of a person are\n"
    "open, and if this exact revision is approved. This writes no file, and it does\n"
    "not need KiCad. The report has the digest for --manifest.\n"
    "  --require approved  Exit with 3 when the revision is a draft.\n"
    "\nThe other commands add one record to '<name>.decisions' and change no other file.\n"
    "An approval or a waiver has NO effect until the person signs it with --sign.\n"
    "  --approve  Accept items. 'all' is each item, and never a waiver.\n"
    "  --waive    Accept one result that is 'fail' or 'not_checked'. It stays in the report.\n"
    "  --reject   Refuse items. This has effect immediately.\n"
    "  --reopen   Remove the effect of earlier decisions. This has effect immediately.\n"
    "  --sign     Show one record in the terminal and sign it. Only the person does this.\n"
    "\nExits: 0 the report is complete, also for a draft, or the record is written,\n"
    "       1 internal error, 2 invalid input, 3 a draft with --require approved, an open\n"
    "       transaction, a damaged history, a blocked approval or a refused key, 4 another\n"
    "       manifest or history than the one that was seen, 5 ssh-keygen gave no good\n"
    "       signature, 6 no password in time, 7 environment.\n";

/* Arguments */

static size_t find_name(const char *arg, const char *const *names, size_t count)
{
    size_t i = 0U;
    while (i < count && !cp_text_is(arg, names[i])) {
        i++;
    }
    return i;
}

/* The arguments after the name of a mode, up to the next option. */
static int read_targets(int argc, char **argv, int index, Arguments *a)
{
    int last = index;
    while (last + 1 < argc && argv[last + 1][0] != '-') {
        last++;
        if (a->target_count >= (size_t)CP_DECISION_TARGETS) {
            a->problem = "A decision can have 64 items at most.";
            return last;
        }
        a->targets[a->target_count] = argv[last];
        a->target_count++;
    }
    if (a->target_count == 0U
        || (a->target_count > 1U
            && (a->mode == MODE_WAIVE || a->mode == MODE_SIGN))) {
        a->problem = a->mode == MODE_SIGN
            ? "Provide the number of exactly one record after --sign."
            : (a->mode == MODE_WAIVE
               ? "Provide exactly one row after --waive."
               : "Provide the names after the option.");
    }
    return last;
}

/* Return the index of the last argument that was used. */
static int read_option(int argc, char **argv, int index, Arguments *a)
{
    static const char *const modes[MODE_SHOW] = {
        "--approve", "--reject", "--waive", "--reopen", "--sign"};
    static const char *const options[OPTION_COUNT] = {
        "--manifest", "--person", "--reason", "--risk", "--expires", "--key"};
    const char *arg = argv[index];
    const size_t mode = find_name(arg, modes, (size_t)MODE_SHOW);
    const size_t option = find_name(arg, options, (size_t)OPTION_COUNT);
    const char *value = index + 1 < argc ? argv[index + 1] : "";
    if (mode < (size_t)MODE_SHOW && a->mode == MODE_SHOW) {
        a->mode = (Mode)mode;
        return read_targets(argc, argv, index, a);
    }
    if (option < (size_t)OPTION_COUNT && a->values[option] == NULL
        && value[0] != '\0' && value[0] != '-') {
        a->values[option] = value;
        return index + 1;
    }
    if (cp_text_is(arg, "--require") && !a->require_approved
        && cp_text_is(value, "approved")) {
        a->require_approved = true;
        return index + 1;
    }
    a->problem = "Unknown or repeated option, two actions, or an option without a good value.";
    return index;
}

static int read_argument(int argc, char **argv, int index, Arguments *a)
{
    const char *arg = argv[index];
    if (cp_text_is(arg, "--help") || cp_text_is(arg, "-h")) {
        a->help = true;
        return index;
    }
    if (arg[0] == '-') {
        return read_option(argc, argv, index, a);
    }
    a->problem = a->input != NULL || !cp_platform_path_ok(arg)
        ? "Provide exactly one review file, before the options." : NULL;
    a->input = arg;
    return index;
}

/* Each mode has its own options. An option without an effect is an error, so
 * that nobody expects one. */
static const char *mode_problem(const Arguments *a)
{
    static const struct {
        unsigned needed;
        unsigned more;
    } rules[MODES] = {
        {1U << OPTION_MANIFEST | 1U << OPTION_PERSON, 1U << OPTION_REASON},
        {1U << OPTION_PERSON | 1U << OPTION_REASON, 1U << OPTION_MANIFEST},
        {1U << OPTION_MANIFEST | 1U << OPTION_PERSON | 1U << OPTION_REASON
            | 1U << OPTION_RISK | 1U << OPTION_EXPIRES, 0U},
        {1U << OPTION_PERSON | 1U << OPTION_REASON, 1U << OPTION_MANIFEST},
        {1U << OPTION_KEY, 0U},
        {0U, 0U}};
    unsigned given = 0U;
    for (unsigned i = 0U; i < (unsigned)OPTION_COUNT; ++i) {
        given |= a->values[i] == NULL ? 0U : 1U << i;
    }
    if (a->input == NULL) {
        return "A review file is required, before the options.";
    }
    if ((rules[a->mode].needed & ~given) != 0U) {
        return "A necessary option is missing.";
    }
    return (given & ~(rules[a->mode].needed | rules[a->mode].more)) != 0U
        || (a->require_approved && a->mode != MODE_SHOW)
        ? "An option does not belong to this action." : NULL;
}

/* Commands */

/* Write the report. The exit status is that of the error in it. */
static int finish(const Arguments *a, FILE *out)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    const bool wrote = a->mode == MODE_SHOW
        ? cp_review_report(cli_review, &sink)
        : cp_review_record_report(cli_review, &record, &sink);
    return wrote && cp_sink_flush(&sink) ? (int)cli_review->error.status
                                         : (int)CP_STATUS_INTERNAL;
}

static void show(const Arguments *a)
{
    char summary[CP_SUMMARY_CAP];
    if (cp_review_read(a->input, cp_review_authority(), cli_review)
        && a->require_approved && !cli_review->approved) {
        cp_review_summary(cli_review, summary);
        cp_error_set(&cli_review->error, CP_STATUS_GATE, "not_approved",
            "not_approved", summary,
            "Correct each result in 'blocking', and ask a person for a decision about each item in it.");
    }
}

static bool add(const Arguments *a)
{
    CpReviewRequest request = {a->input, (CpDecisionAction)a->mode, {NULL},
        a->target_count, a->values[OPTION_MANIFEST], a->values[OPTION_PERSON],
        a->values[OPTION_REASON], a->values[OPTION_RISK],
        a->values[OPTION_EXPIRES]};
    for (size_t i = 0U; i < a->target_count; ++i) {
        request.targets[i] = a->targets[i];
    }
    return cp_review_add(&request, cp_review_authority(), cli_review, &record);
}

static bool to_terminal(void *context, const char *data, size_t len)
{
    (void)context;
    return cp_platform_terminal_write(data, len);
}

/* The text for the person goes to the terminal that ssh-keygen also uses. The
 * caller can send standard error to another place, and then the person sees
 * only the question for the password. */
static bool sign(const Arguments *a)
{
    static char block[4096]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    const CpReviewSigning signing = {a->input, a->targets[0],
                                     a->values[OPTION_KEY]};
    CpSink display;
    cp_sink_blocks(&display, block, sizeof block, to_terminal, NULL);
    return cp_review_sign_record(&signing, cp_review_authority(),
                                 cp_review_sign, &display, cli_review, &record);
}

static int run(const Arguments *a, FILE *out)
{
    bool good = true;
    if (a->mode == MODE_SHOW) {
        show(a);
    } else {
        good = a->mode == MODE_SIGN ? sign(a) : add(a);
    }
    if (!good && cli_review->error.status == CP_STATUS_OK) {
        cp_error_set(&cli_review->error, CP_STATUS_INTERNAL, "internal", "internal",
                     "The decision cannot be recorded.",
                     "Read the review again before you repeat the decision.");
    }
    return finish(a, out);
}

static int help(FILE *out)
{
    bool good = true;
    for (size_t i = 0U; good && i < (size_t)MODES; ++i) {
        /* The command without a decision comes first. */
        good = (bool)(fputs(i == 0U ? "Usage: " : "       ", out) != EOF
            && fputs(usage[(i + (size_t)MODE_SHOW) % (size_t)MODES], out) != EOF
            && fputc('\n', out) != EOF);
    }
    return good && fputs(help_text, out) != EOF && fflush(out) == 0
        ? (int)CP_STATUS_OK : (int)CP_STATUS_INTERNAL;
}

int cp_review_cli_run(int argc, char **argv, FILE *out)
{
    static Arguments a; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    if (argc < 2 || argv == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    cp_zero_bytes(&a, sizeof a);
    a.mode = MODE_SHOW;
    cp_error_clear(&cli_review->error);
    for (int i = 2; i < argc && a.problem == NULL && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return help(out);
    }
    if (a.problem == NULL) {
        a.problem = mode_problem(&a);
    }
    if (a.problem != NULL) {
        cp_error_set(&cli_review->error, CP_STATUS_INPUT, "invalid_input", "usage",
                     a.problem, usage[a.mode]);
        return finish(&a, out);
    }
    return run(&a, out);
}
