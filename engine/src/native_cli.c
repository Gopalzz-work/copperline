#include "native.h"
#include "text.h"

/* The commands lookup and preview. Each run starts with an empty session, so it
 * is a full computation. */

typedef struct {
    CpNativeRequest request;
    bool place;
    const char *problem;
    bool help;
} Arguments;

static const char lookup_usage[] =
    "Usage: copperline lookup <project-dir-or-file> --net <NAME>\n"
    "           [--revision <sha256>]\n"
    "Find the pins of a net in the files of a KiCad 10 project. The name is that of a\n"
    "label or a power symbol, or a full name such as /CH_A/OUT. A name that the project\n"
    "does not have gives found=false.\n"
    "--revision refuses a project with other files than those of an earlier report.\n"
    "KiCad does not check the result. The command writes no file.\n"
    "Exits: 0 result, 1 internal error, 2 invalid input, 4 stale, 5 tool, 6 timeout,\n"
    "7 environment.\n";

static const char preview_usage[] =
    "Usage: copperline preview <project-dir-or-file> --sheet <file> --reference <REF>\n"
    "           (--value <VALUE> | --place) [--revision <sha256>]\n"
    "Show the result of one edit without a change to a file. --value gives the part\n"
    "another Value. --place gives the block of the part, at most 25 parts, a new place\n"
    "on its sheet. The report lists the native checks that passed and each external\n"
    "check that did not run.\n"
    "--revision refuses a project with other files than those of an earlier report.\n"
    "Exits: 0 result, 1 internal error, 2 invalid input, 4 stale, 5 tool, 6 timeout,\n"
    "7 environment.\n";

static const char *usage_of(const Arguments *a)
{
    return a->request.kind == CP_NATIVE_LOOKUP ? lookup_usage : preview_usage;
}

static bool value_ok(const char *value)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && value[length] != '\0') {
        length++;
    }
    return (bool)(length < (size_t)CP_PATH_CAP);
}

static const char **slot_of(Arguments *a, const char *option)
{
    CpNativeRequest *r = &a->request;
    if (cp_text_is(option, "--revision")) {
        return &r->session.revision;
    }
    if (r->kind == CP_NATIVE_LOOKUP) {
        return cp_text_is(option, "--net") ? &r->name : NULL;
    }
    if (cp_text_is(option, "--sheet")) {
        return &r->sheet;
    }
    if (cp_text_is(option, "--reference")) {
        return &r->reference;
    }
    return cp_text_is(option, "--value") ? &r->value : NULL;
}

/* Read the argument at index. Return the index of its last value. */
static int read_argument(int argc, char **argv, int index, Arguments *a)
{
    const char *arg = argv[index];
    if (cp_text_is(arg, "--help") || cp_text_is(arg, "-h")) {
        a->help = true;
        return index;
    }
    if (a->request.kind != CP_NATIVE_LOOKUP && cp_text_is(arg, "--place")) {
        a->problem = a->place ? "An option is given twice." : NULL;
        a->place = true;
        return index;
    }
    if (arg[0] != '-') {
        a->problem = a->request.session.project != NULL || !value_ok(arg)
            ? "Provide exactly one project path." : NULL;
        a->request.session.project = arg;
        return index;
    }
    const char **slot = slot_of(a, arg);
    if (slot == NULL || *slot != NULL || index + 1 >= argc
        || !value_ok(argv[index + 1])) {
        a->problem =
            "Unknown or repeated option, or an option without a value.";
        return index;
    }
    *slot = argv[index + 1];
    return index + 1;
}

static const char *missing(Arguments *a)
{
    CpNativeRequest *r = &a->request;
    if (r->session.project == NULL) {
        return "A project path is required.";
    }
    if (r->session.revision != NULL
        && !cp_sha256_text_ok(r->session.revision)) {
        return "--revision needs the 64 digits of an earlier report.";
    }
    if (r->kind == CP_NATIVE_LOOKUP) {
        return r->name != NULL && cp_text_is_name(r->name)
            ? NULL : "--net needs a name.";
    }
    if (r->sheet == NULL || r->reference == NULL
        || !cp_text_is_name(r->reference) || !cp_is_relative_name(r->sheet)) {
        return "--sheet and --reference are required.";
    }
    if ((r->value != NULL) == a->place) {
        return "Use exactly one of --value and --place.";
    }
    r->kind = a->place ? CP_NATIVE_BLOCK : CP_NATIVE_VALUE;
    return NULL;
}

static int finish(const CpNative *n, CpStatus status, FILE *out)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_native_report_write(n, &sink) && fflush(out) == 0
        ? (int)status : (int)CP_STATUS_INTERNAL;
}

int cp_native_cli_run(int argc, char **argv, FILE *out)
{
    if (argc < 2 || argv == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    Arguments a;
    cp_zero_bytes(&a, sizeof a);
    a.request.kind = cp_text_is(argv[1], "lookup") ? CP_NATIVE_LOOKUP
                                                   : CP_NATIVE_VALUE;
    for (int i = 2; i < argc && a.problem == NULL && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return fputs(usage_of(&a), out) == EOF || fflush(out) != 0
            ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
    }
    a.problem = a.problem == NULL ? missing(&a) : a.problem;
    CpNative *n = cp_native();
    if (a.problem != NULL) {
        n->request = a.request;
        cp_error_set(&n->error.error, CP_STATUS_INPUT, "invalid_input",
            "usage", a.problem,
            a.request.kind == CP_NATIVE_LOOKUP
                ? "See copperline lookup --help."
                : "See copperline preview --help.");
        return finish(n, CP_STATUS_INPUT, out);
    }
    return finish(n, cp_native_run(n, &a.request), out);
}
