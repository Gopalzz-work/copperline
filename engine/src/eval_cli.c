#include "eval_cli.h"
#include "command_storage.h"
#include "eval.h"
#include "text.h"

/* Too large for the stack. One process runs one command. */
static CpEval *const cli_eval = &cp_command_storage.preview.eval; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpEvalRequest cli_request; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static const char usage[] =
    "Usage: copperline eval <project> --edit-sheet <sheet-file> --edit-ref <REF>\n"
    "           (--edit-value <VALUE> | --fitted yes|no) [--preview <new-directory>]\n"
    "       copperline eval <project> --baseline <project> --proposed <project>\n"
    "           --scope all|<file>[:<REF>] ... [--keep <id>] ... [--take <id>] ...\n"
    "           [--preview <new-directory>]\n"
    "       copperline eval <project> --apply <digest> [--preview <directory>]\n";

static const char help[] =
    "\nPreview a change of a KiCad project, and apply exactly the previewed files.\n"
    "The first form changes one part. The second form puts a regenerated design into\n"
    "the project and keeps the edits of a person since the accepted baseline.\n"
    "Neither form writes the project. They write a preview directory with a complete\n"
    "project that KiCad can open, a report and a digest. The default directory is\n"
    "'<project>.copperline-preview'. The third form applies the preview with this\n"
    "digest. It stops if a file, the KiCad or the preview changed.\n\n"
    "--keep keeps the item of the current project. --take uses the proposal.\n\n"
    "Trusted machine settings: KICAD_CLI, KICAD_SHARE, COPPERLINE_KICAD_TIMEOUT_MS.\n"
    "Exits: 0 ready, no change or applied, 1 internal error, 2 invalid input,\n"
    "       3 a decision, a review or a blocked change, 4 outside the scope or an\n"
    "       old digest, 5 external tool failure, 6 timeout, 7 unavailable\n"
    "       installation.\n";

typedef struct {
    CpEvalRequest *request;
    const char *problem;
    const char *fitted;
    bool help;
} Arguments;

static size_t length_of(const char *text, size_t cap)
{
    size_t length = 0U;
    while (length < cap && text[length] != '\0') {
        length++;
    }
    return length;
}

/* A value of a part can start with a minus sign, and a path cannot. */
static bool value_ok(const char *value, bool path)
{
    const size_t length = length_of(value, (size_t)CP_PATH_CAP);
    return (bool)(length > 0U && length < (size_t)CP_PATH_CAP
                  && (!path || (value[0] != '-'
                                && cp_platform_path_ok(value))));
}

static const char **find_slot(Arguments *a, const char *name, bool *path)
{
    CpEvalRequest *r = a->request;
    const struct {
        const char *name;
        const char **slot;
        bool path;
    } options[] = {
        {"--edit-sheet", &r->sheet, true},
        {"--edit-ref", &r->reference, false},
        {"--edit-value", &r->value, false},
        {"--fitted", &a->fitted, false},
        {"--baseline", &r->baseline, true},
        {"--proposed", &r->proposed, true},
        {"--preview", &r->preview, true},
        {"--apply", &r->digest, false}};
    for (size_t i = 0U; i < sizeof options / sizeof options[0]; ++i) {
        if (cp_text_is(options[i].name, name)) {
            *path = options[i].path;
            return options[i].slot;
        }
    }
    return NULL;
}

/* The reference is after the last colon. A sheet name can also have a colon,
 * so a name that ends with ".kicad_sch" has no reference. */
static const char *add_scope(CpEvalRequest *r, const char *value)
{
    static const char end[] = ".kicad_sch";
    const size_t length = length_of(value, (size_t)CP_SHEET_FILE_CAP);
    size_t colon = length;
    if (cp_text_is(value, "all")) {
        r->scope_all = true;
        return NULL;
    }
    if (r->scope_count >= (size_t)CP_EVAL_MAX_SCOPES
        || length >= (size_t)CP_SHEET_FILE_CAP) {
        return "The option --scope is too long or is used too often.";
    }
    for (size_t i = 0U; i < length; ++i) {
        colon = value[i] == ':' ? i : colon;
    }
    if (length >= sizeof end
        && cp_text_is(&value[length - (sizeof end - 1U)], end)) {
        colon = length;
    }
    CpEvalScope *scope = &r->scopes[r->scope_count];
    (void)cp_copy(scope->file, sizeof scope->file, value);
    scope->file[colon] = '\0';
    scope->reference[0] = '\0';
    if (!cp_is_relative_name(scope->file)
        || (colon < length
            && (!cp_copy(scope->reference, sizeof scope->reference,
                         &value[colon + 1U])
                || !cp_text_is_name(scope->reference)))) {
        return "The option --scope needs 'all', a file of the project, or <file>:<REF>.";
    }
    r->scope_count++;
    return NULL;
}

static const char *add_choice(CpEvalRequest *r, const char *id,
                              CpMergeDecision decision)
{
    CpMergeChoices *list = &r->choices;
    if (list->count >= (size_t)CP_MERGE_MAX_CHOICES
        || !cp_is_hex(id, (size_t)CP_MERGE_ID_CAP - 1U,
                      (size_t)CP_MERGE_ID_CAP - 1U)) {
        return "The options --keep and --take need an identifier of the report.";
    }
    for (size_t i = 0U; i < list->count; ++i) {
        if (cp_text_is(list->items[i].id, id)) {
            return "An item can have only one decision.";
        }
    }
    (void)cp_copy(list->items[list->count].id, sizeof list->items[0].id, id);
    list->items[list->count].decision = decision;
    list->items[list->count].used = false;
    list->count++;
    return NULL;
}

/* Return the index of the last argument that was used. */
static int read_option(int argc, char **argv, int index, Arguments *a)
{
    const char *name = argv[index];
    const char *value = index + 1 < argc ? argv[index + 1] : NULL;
    bool path = false;
    if (value == NULL) {
        a->problem = "An option is unknown or has no value.";
        return index;
    }
    if (cp_text_is(name, "--scope")) {
        a->problem = add_scope(a->request, value);
    } else if (cp_text_is(name, "--keep")) {
        a->problem = add_choice(a->request, value, CP_MERGE_KEEP);
    } else if (cp_text_is(name, "--take")) {
        a->problem = add_choice(a->request, value, CP_MERGE_TAKE);
    } else {
        const char **slot = find_slot(a, name, &path);
        if (slot == NULL || *slot != NULL || !value_ok(value, path)) {
            a->problem = "An option is unknown or repeated, or its value is not valid.";
            return index;
        }
        *slot = value;
    }
    return index + 1;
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
    if (a->request->project != NULL || !value_ok(arg, true)) {
        a->problem = "Give exactly one project path.";
    }
    a->request->project = arg;
    return index;
}

static const char *check_edit(Arguments *a)
{
    CpEvalRequest *r = a->request;
    if (r->sheet == NULL || r->reference == NULL
        || (r->value == NULL) == (a->fitted == NULL)) {
        return "An edit needs --edit-sheet, --edit-ref, and one of --edit-value and --fitted.";
    }
    if (a->fitted != NULL) {
        if (!cp_text_is(a->fitted, "yes") && !cp_text_is(a->fitted, "no")) {
            return "The option --fitted needs yes or no.";
        }
        r->fit = cp_text_is(a->fitted, "yes") ? CP_FIT_YES : CP_FIT_NO;
    }
    r->mode = CP_EVAL_EDIT;
    return r->scope_all || r->scope_count > 0U || r->choices.count > 0U
        ? "The options --scope, --keep and --take are only for a proposal." : NULL;
}

static const char *check_arguments(Arguments *a)
{
    CpEvalRequest *r = a->request;
    const bool edit = (bool)(r->sheet != NULL || r->reference != NULL
                             || r->value != NULL || a->fitted != NULL);
    const bool proposal = (bool)(r->baseline != NULL || r->proposed != NULL
        || r->scope_all || r->scope_count > 0U || r->choices.count > 0U);
    if (r->project == NULL) {
        return "Give exactly one project path.";
    }
    if (r->digest != NULL) {
        r->mode = CP_EVAL_APPLY;
        if (edit || proposal) {
            return "The option --apply uses the preview as it is. Give no other option than --preview.";
        }
        return cp_sha256_text_ok(r->digest) ? NULL
            : "The option --apply needs the digest of a preview: 64 lowercase hexadecimal digits.";
    }
    if (edit) {
        return r->baseline != NULL || r->proposed != NULL
            ? "Give an edit or a proposal, and not both." : check_edit(a);
    }
    r->mode = CP_EVAL_REGENERATE;
    if (r->baseline == NULL || r->proposed == NULL) {
        return "Give an edit, or a proposal with --baseline and --proposed, or --apply.";
    }
    return r->scope_all || r->scope_count > 0U ? NULL
        : "A proposal needs --scope: the files that it can change, or all.";
}

static int write_report(FILE *out, CpStatus status)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_eval_report(cli_eval, false, &sink) && cp_sink_flush(&sink)
        && fflush(out) == 0 ? (int)status : (int)CP_STATUS_INTERNAL;
}

int cp_eval_cli_run(int argc, char **argv, CpContext *context, FILE *out)
{
    if (argc < 2 || argv == NULL || context == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    Arguments a = {&cli_request, NULL, NULL, false};
    cp_zero_bytes(&cli_request, sizeof cli_request);
    for (int i = 2; i < argc && a.problem == NULL && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return fputs(usage, out) == EOF || fputs(help, out) == EOF
            || fflush(out) != 0 ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
    }
    a.problem = a.problem == NULL ? check_arguments(&a) : a.problem;
    if (a.problem != NULL) {
        cli_eval->request = &cli_request;
        cli_eval->mode = cli_request.mode;
        (void)cp_eval_refuse(cli_eval, CP_STATUS_INPUT, "usage", a.problem,
                             "Run 'copperline eval --help' to see the options.");
        return write_report(out, cp_eval_summarize(cli_eval));
    }
    return write_report(out, cp_eval_run(&cli_request, context,
                                         &cp_command_storage.preview.check,
                                         cli_eval));
}
