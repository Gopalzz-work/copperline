#include "part_import_cli.h"
#include "part_import.h"
#include "part_import_report.h"
#include "text.h"

/* The inputs are too large for the process stack. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static CpImportWork cli_work;
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static CpPartImport cli_import;

typedef struct {
    CpImportRequest request;
    const char *problem;
    bool aged;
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
        "Usage: copperline import part <request.json> --as-of <YYYY-MM-DD>\n"
        "           [--response <file>] [--markdown <file>]\n"
        "           [--reviewed <record.json>] [--max-age-days <1..3650>]\n"
        "           [--output <draft.json>]\n"
        "Offline conversion of a saved datasheets.md response to a draft part record.\n"
        "The command has no network access and no option for a credential.\n"
        "--as-of is the date of this import. The command does not read the clock.\n"
        "--markdown is the data sheet text with anchors. It gives the pages.\n"
        "--reviewed compares the response with a completed record.\n"
        "--output writes the draft to a new file. It never replaces a file.\n"
        "A draft is not verified. Complete it and run copperline check part.\n"
        "Exits: 0 draft, 1 internal error, 2 invalid input,\n"
        "       3 missing, conflicting, expired or unavailable evidence.\n";
    if (fputs(text, out) == EOF || fflush(out) != 0) {
        return (int)CP_STATUS_INTERNAL;
    }
    return (int)CP_STATUS_OK;
}

static bool write_report(FILE *out)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_part_import_report_write(&cli_import, cli_work.draft, &sink);
}

static int usage_error(FILE *out, const char *message)
{
    cp_zero_bytes(&cli_import, sizeof cli_import);
    cp_error_set(&cli_import.error, CP_STATUS_INPUT, "invalid_input", "usage",
        message,
        "Usage: copperline import part <request.json> --as-of <YYYY-MM-DD> [--response <file>] [--markdown <file>] [--reviewed <record.json>] [--max-age-days <1..3650>] [--output <draft.json>]");
    return write_report(out) ? (int)CP_STATUS_INPUT : (int)CP_STATUS_INTERNAL;
}

static bool read_days(const char *text, unsigned *days)
{
    unsigned value = 0U;
    size_t i = 0U;
    for (; i < 5U && text[i] >= '0' && text[i] <= '9'; ++i) {
        value = value * 10U + (unsigned)(text[i] - '0');
    }
    *days = value;
    return (bool)(i > 0U && text[i] == '\0' && text[0] != '0'
                  && value <= (unsigned)CP_IMPORT_MAX_AGE_DAYS);
}

/* Return the storage of a path option, or NULL. */
static const char **path_option(CpImportRequest *request, const char *arg)
{
    if (cp_text_is(arg, "--response")) {
        return &request->response_path;
    }
    if (cp_text_is(arg, "--markdown")) {
        return &request->markdown_path;
    }
    if (cp_text_is(arg, "--reviewed")) {
        return &request->reviewed_path;
    }
    return cp_text_is(arg, "--output") ? &request->output_path : NULL;
}

/* Read the option at arg. value is NULL at the end of the arguments. */
static void read_option(CliArguments *a, const char *arg, const char *value) // NOLINT(bugprone-easily-swappable-parameters)
{
    const char **path = path_option(&a->request, arg);
    int64_t day = 0;
    if (path != NULL) {
        if (*path != NULL || value == NULL || !path_valid(value)) {
            a->problem = "A path option has an invalid, missing or repeated value.";
            return;
        }
        *path = value;
    } else if (cp_text_is(arg, "--as-of")) {
        if (a->request.as_of != NULL || value == NULL
            || !cp_import_date(value, &day)) {
            a->problem = "Invalid, missing or repeated --as-of value. Use YYYY-MM-DD.";
            return;
        }
        a->request.as_of = value;
    } else if (cp_text_is(arg, "--max-age-days")) {
        if (a->aged || value == NULL
            || !read_days(value, &a->request.max_age_days)) {
            a->problem = "Invalid, missing or repeated --max-age-days value. Use 1 to 3650.";
            return;
        }
        a->aged = true;
    } else {
        a->problem = "Unknown option.";
    }
}

static void read_arguments(int argc, char **argv, CliArguments *a)
{
    for (int i = 3; i < argc && a->problem == NULL && !a->help; ++i) {
        const char *arg = argv[i];
        if (cp_text_is(arg, "--help") || cp_text_is(arg, "-h")) {
            a->help = true;
        } else if (arg[0] == '-') {
            read_option(a, arg, i + 1 < argc ? argv[i + 1] : NULL);
            i++;
        } else if (a->request.request_path != NULL || !path_valid(arg)) {
            a->problem = "Provide exactly one import request path.";
        } else {
            a->request.request_path = arg;
        }
    }
    if (!a->help && a->problem == NULL && a->request.request_path == NULL) {
        a->problem = "An import request path is required.";
    }
    if (!a->help && a->problem == NULL && a->request.as_of == NULL) {
        a->problem = "The option --as-of is required.";
    }
}

int cp_part_import_cli_run(int argc, char **argv, FILE *out)
{
    if (argv == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    CliArguments arguments;
    cp_zero_bytes(&arguments, sizeof arguments);
    arguments.request.max_age_days = (unsigned)CP_IMPORT_DEFAULT_AGE_DAYS;
    if (argc < 3 || !cp_text_is(argv[2], "part")) {
        return usage_error(out, "Use 'copperline import part <request.json>'.");
    }
    read_arguments(argc, argv, &arguments);
    if (arguments.help) {
        return write_help(out);
    }
    if (arguments.problem != NULL) {
        return usage_error(out, arguments.problem);
    }
    CpStatus status = cp_part_import_run(&arguments.request, &cli_work,
                                         &cli_import);
    return write_report(out) ? (int)status : (int)CP_STATUS_INTERNAL;
}
