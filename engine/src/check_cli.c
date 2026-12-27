#include "check_cli.h"
#include "check.h"
#include "command_storage.h"
#include "json_write.h"
#include "schem_expect.h"
#include "schem_run.h"
#include "text.h"

/* The storage of all commands. One process runs one command. */
CpCommandStorage cp_command_storage; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCheck *const cli_check = &cp_command_storage.check.check; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpSchemRun *const cli_design = &cp_command_storage.check.design; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

CpCheck *cp_check_cli_work(void)
{
    return cli_check;
}

typedef enum {
    COMMAND_SCHEMATIC = 0,
    COMMAND_UPGRADE = 1,
    COMMAND_EXPECTATION = 2
} Command;

typedef struct {
    Command command;
    const char *input;
    const char *expect;
    const char *target;
    const char *evidence;
    const char *project;
    const char *findings;
    const char *output;
    const char *problem;
    bool help;
} Arguments;

static const char *const usages[] = {
    "Usage: copperline check schematic <project> --expect <expectation.json>",
    "Usage: copperline check upgrade <project> [--target <upgraded-project>] [--evidence <expectation.json>]",
    "Usage: copperline generate expectation (<plan.json> [--findings-from <project>] | --project <project>) --output <new-file>"
};

static const char *const helps[] = {
    "\nRead a private copy of a KiCad 10 project with kicad-cli and compare it with\n"
    "a reviewed expectation: sheets, parts, fields, fitted states, connected pins\n"
    "and findings of the electrical rules check. The project is not changed.\n",
    "\nCompare a KiCad project with an upgraded copy. Without --target, Copperline\n"
    "makes a private upgraded copy with the selected KiCad. The report starts with\n"
    "one verdict and one summary. The project is not changed.\n",
    "\nWrite an expectation file for 'check schematic'. A plan states the intent\n"
    "before a schematic exists. --project states an accepted project. Review the\n"
    "file: Copperline never makes it from the project that a check reads.\n"
};

static bool value_ok(const char *value)
{
    size_t length = 0U;
    while (length < (size_t)CP_PATH_CAP && value[length] != '\0') {
        length++;
    }
    return (bool)(length > 0U && length < (size_t)CP_PATH_CAP
                  && value[0] != '-' && cp_platform_path_ok(value));
}

static const char **find_slot(Arguments *a, const char *name)
{
    const struct {
        Command command;
        const char *name;
        const char **slot;
    } options[] = {
        {COMMAND_SCHEMATIC, "--expect", &a->expect},
        {COMMAND_UPGRADE, "--target", &a->target},
        {COMMAND_UPGRADE, "--evidence", &a->evidence},
        {COMMAND_EXPECTATION, "--project", &a->project},
        {COMMAND_EXPECTATION, "--findings-from", &a->findings},
        {COMMAND_EXPECTATION, "--output", &a->output}};
    for (size_t i = 0U; i < sizeof options / sizeof options[0]; ++i) {
        if (options[i].command == a->command
            && cp_text_is(options[i].name, name)) {
            return options[i].slot;
        }
    }
    return NULL;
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
        a->problem = a->input != NULL || !value_ok(arg)
            ? "Provide exactly one input path." : NULL;
        a->input = arg;
        return index;
    }
    const char **slot = find_slot(a, arg);
    if (slot == NULL || *slot != NULL || index + 1 >= argc
        || !value_ok(argv[index + 1])) {
        a->problem = "Unknown or repeated option, or an option without a value.";
        return index;
    }
    *slot = argv[index + 1];
    return index + 1;
}

static const char *check_arguments(const Arguments *a)
{
    if (a->command != COMMAND_EXPECTATION) {
        if (a->input == NULL) {
            return "A project path is required.";
        }
        return a->command == COMMAND_SCHEMATIC && a->expect == NULL
            ? "The option --expect is required." : NULL;
    }
    if ((a->input == NULL) == (a->project == NULL)) {
        return "Provide a plan path or --project, and not both.";
    }
    if (a->output == NULL) {
        return "The option --output is required.";
    }
    return a->findings != NULL && a->input == NULL
        ? "The option --findings-from needs a plan path." : NULL;
}

static int write_check(FILE *out, CpStatus status)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_check_report_write(cli_check, &sink) && cp_sink_flush(&sink)
        && fflush(out) == 0 ? (int)status : (int)CP_STATUS_INTERNAL;
}

/* Expectation */

static bool refuse(CpCheck *c, CpStatus status, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *message)
{
    if (c->error.status == CP_STATUS_OK) {
        cp_error_set(&c->error, status, status == CP_STATUS_INPUT
            ? "invalid_input" : "internal", reason, message,
            "Give a new file name in an existing directory outside the project, and run the command again.");
    }
    return false;
}

static bool add_inputs(CpCheck *c, const char *plan)
{
    CpExpectation *e = &c->expectation;
    const CpSchematic *d = &cli_design->design;
    char name[CP_NAME_CAP];
    bool good = (bool)(cp_copy(e->kind, sizeof e->kind, "design")
        && cp_copy(e->project, sizeof e->project, d->project)
        && cp_path_basename(name, plan) == CP_PATH_NAME_OK
        && cp_expect_add_input(e, name, cli_design->plan_hash)
        && cp_expect_add_input(e, cli_design->plan.circuit,
                               cli_design->circuit_hash));
    for (size_t i = 0U; i < d->part_count && good; ++i) {
        good = cp_expect_add_input(e, d->parts[i].id, d->parts[i].record_hash);
    }
    return (bool)(good || refuse(c, CP_STATUS_INPUT, "limit_exceeded",
        "The origin of the expectation exceeds a documented budget."));
}

/* Take only the findings and the ignored rules of an accepted project. */
static bool take_findings(CpCheck *c, const Arguments *a, CpContext *context)
{
    if (a->findings == NULL) {
        return true;
    }
    const CpCheckRequest request = {CP_CHECK_BASELINE, a->findings, NULL, NULL,
                                    NULL, false};
    if (cp_check_baseline(&request, context, c) != CP_STATUS_OK) {
        return false;
    }
    /* The origin of the findings stays visible in the list of inputs. */
    cp_expect_reset(&c->expectation);
    return true;
}

static bool design_expectation(CpCheck *c, const Arguments *a,
                               CpContext *context)
{
    const CpSchemRequest request = {a->input, NULL, NULL, CP_LOCAL_UNSTATED,
                                    NULL};
    if (!take_findings(c, a, context)) {
        return false;
    }
    if (cp_schem_design(&request, cli_design) != CP_STATUS_OK) {
        c->error = cli_design->error.error;
        return refuse(c, CP_STATUS_INTERNAL, "design_failed",
                      "The design cannot be made.");
    }
    if (!cp_schem_expect(&cli_design->design, &c->expected)
        || (a->findings != NULL
            && (!cp_snap_take_findings(&c->expected, &c->sides[0].snapshot)
                || !cp_expect_add_input(&c->expectation, "findings",
                                        c->sides[0].digest)))) {
        return refuse(c, CP_STATUS_INPUT, "limit_exceeded",
                      "The design exceeds a documented budget of the check.");
    }
    return add_inputs(c, a->input);
}

/* A name without a directory is in the working directory. */
static bool split_output(char parent[CP_PATH_CAP], char name[CP_NAME_CAP],
                         const char *output)
{
    char local[CP_PATH_CAP];
    CpText text;
    if (cp_path_split_parent(parent, name, output)) {
        return true;
    }
    cp_text_init(&text, local, sizeof local);
    cp_text_add(&text, "./");
    cp_text_add(&text, output);
    return (bool)(!text.failed && cp_path_split_parent(parent, name, local));
}

/* The directory of the output must exist, and the file must not. */
static bool store_output(CpCheck *c, const char *output, size_t length)
{
    char raw[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    char name[CP_NAME_CAP];
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (!split_output(raw, name, output)
        || !cp_platform_canonical(parent, raw)
        || !cp_path_join(path, parent, name)
        || cp_platform_entry_kind(path) != CP_ENTRY_NONE) {
        return refuse(c, CP_STATUS_INPUT, "destination_exists",
            "The output file already exists, or its directory does not exist. Copperline never replaces an expectation.");
    }
    if (cp_platform_file_create(&file, parent, path) != CP_FILE_OK) {
        return refuse(c, CP_STATUS_INTERNAL, "write_failed",
                      "The output file cannot be made.");
    }
    const CpFileResult wrote = cp_platform_file_write(&file, c->text, length);
    if (!cp_platform_file_close(&file) || wrote != CP_FILE_OK) {
        (void)cp_platform_unlink(path);
        return refuse(c, CP_STATUS_INTERNAL, "write_failed",
                      "The output file cannot be written.");
    }
    return true;
}

static bool make_expectation(CpCheck *c, const Arguments *a,
                             CpContext *context)
{
    const CpSnapshot *snapshot = &c->expected;
    size_t length = 0U;
    if (a->project != NULL) {
        const CpCheckRequest request = {CP_CHECK_BASELINE, a->project, NULL,
                                        NULL, NULL, false};
        snapshot = &c->sides[0].snapshot;
        if (cp_check_baseline(&request, context, c) != CP_STATUS_OK) {
            return false;
        }
    } else if (!design_expectation(c, a, context)) {
        return false;
    }
    if (!cp_expect_write(snapshot, &c->expectation, &c->expect_work, c->text,
                         sizeof c->text, &length)) {
        return refuse(c, CP_STATUS_INPUT, "limit_exceeded",
                      "The expectation exceeds the documented size.");
    }
    return store_output(c, a->output, length);
}

static bool write_expectation_report(const CpCheck *c, const Arguments *a,
                                     FILE *out)
{
    const bool good = (bool)(c->error.status == CP_STATUS_OK);
    const CpSnapshot *s = a->project != NULL ? &c->sides[0].snapshot
                                             : &c->expected;
    CpJsonWriter w;
    cp_json_write_init(&w, out);
    cp_json_write_object(&w, NULL);
    cp_json_write_text(&w, "schema", "copperline.expectation-report.v1");
    cp_json_write_text(&w, "operation", "generate_expectation");
    cp_json_write_bool(&w, "ok", good);
    if (good) {
        cp_json_write_text(&w, "output", a->output);
        cp_json_write_text(&w, "digest", c->expectation.digest);
        cp_json_write_text(&w, "origin", c->expectation.kind);
        cp_json_write_text(&w, "review", "not_verified");
        cp_json_write_uint(&w, "sheets", s->sheet_count);
        cp_json_write_uint(&w, "components", s->component_count);
        cp_json_write_uint(&w, "pins", s->pin_count);
        cp_json_write_uint(&w, "nets", s->net_count);
        cp_json_write_uint(&w, "findings", s->finding_count);
        cp_json_write_uint(&w, "rule_settings", s->setting_count);
        cp_json_write_text(&w, "summary",
            "The file states what a schematic must have. Review it before you use it for a check.");
        cp_json_write_null(&w, "error");
    } else {
        cp_json_write_object(&w, "error");
        cp_json_write_text(&w, "category", c->error.category);
        cp_json_write_uint(&w, "code", (unsigned long long)c->error.status);
        cp_json_write_text(&w, "reason", c->error.reason);
        cp_json_write_text(&w, "message", c->error.message);
        cp_json_write_text(&w, "recovery", c->error.recovery);
        cp_json_write_end(&w);
    }
    cp_json_write_end(&w);
    return (bool)(cp_json_write_finish(&w) && fflush(out) == 0);
}

static int run_expectation(const Arguments *a, CpContext *context, FILE *out)
{
    cp_error_clear(&cli_check->error);
    cp_expect_reset(&cli_check->expectation);
    if (!make_expectation(cli_check, a, context)) {
        (void)refuse(cli_check, CP_STATUS_INTERNAL, "internal",
                     "The expectation cannot be made.");
    }
    return write_expectation_report(cli_check, a, out)
        ? (int)cli_check->error.status : (int)CP_STATUS_INTERNAL;
}

static int usage_error(const Arguments *a, FILE *out)
{
    cp_error_set(&cli_check->error, CP_STATUS_INPUT, "invalid_input", "usage",
                 a->problem, usages[a->command]);
    if (a->command == COMMAND_EXPECTATION) {
        return write_expectation_report(cli_check, a, out)
            ? (int)CP_STATUS_INPUT : (int)CP_STATUS_INTERNAL;
    }
    cli_check->mode = a->command == COMMAND_UPGRADE ? CP_CHECK_UPGRADE
                                                    : CP_CHECK_DESIGN;
    (void)cp_copy(cli_check->summary, sizeof cli_check->summary, a->problem);
    return write_check(out, CP_STATUS_INPUT);
}

static int write_help(const Arguments *a, FILE *out)
{
    static const char tail[] =
        "Trusted machine settings: KICAD_CLI, KICAD_SHARE, COPPERLINE_KICAD_TIMEOUT_MS.\n"
        "Exits: 0 pass, 1 internal error, 2 invalid input, 3 a difference or an\n"
        "       incomplete check, 4 unsupported format, 5 external tool failure,\n"
        "       6 timeout, 7 unavailable installation.\n";
    return fputs(usages[a->command], out) == EOF
        || fputs(helps[a->command], out) == EOF || fputs(tail, out) == EOF
        || fflush(out) != 0 ? (int)CP_STATUS_INTERNAL : (int)CP_STATUS_OK;
}

int cp_check_cli_run(int argc, char **argv, CpContext *context, FILE *out)
{
    if (argc < 3 || argv == NULL || context == NULL || out == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    Arguments a;
    cp_zero_bytes(&a, sizeof a);
    if (cp_text_is(argv[1], "generate")) {
        a.command = COMMAND_EXPECTATION;
    } else if (cp_text_is(argv[2], "upgrade")) {
        a.command = COMMAND_UPGRADE;
    }
    for (int i = 3; i < argc && a.problem == NULL && !a.help; ++i) {
        i = read_argument(argc, argv, i, &a);
    }
    if (a.help) {
        return write_help(&a, out);
    }
    a.problem = a.problem == NULL ? check_arguments(&a) : a.problem;
    if (a.problem != NULL) {
        return usage_error(&a, out);
    }
    if (a.command == COMMAND_EXPECTATION) {
        return run_expectation(&a, context, out);
    }
    const bool upgrade = (bool)(a.command == COMMAND_UPGRADE);
    const CpCheckRequest request = {
        upgrade ? CP_CHECK_UPGRADE : CP_CHECK_DESIGN, a.input, a.target,
        upgrade ? a.evidence : a.expect, NULL, false};
    return write_check(out, cp_check_run(&request, context, cli_check));
}
