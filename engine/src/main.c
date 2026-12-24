#include <stdio.h>
#include "bom.h"
#include "check_cli.h"
#include "circuit_inspect.h"
#include "circuit_report.h"
#include "copperline/copperline.h"
#include "drawings_cli.h"
#include "eval_cli.h"
#include "handoff.h"
#include "inspect.h"
#include "mcp_cli.h"
#include "part_cli.h"
#include "part_import_cli.h"
#include "pcb.h"
#include "platform/platform.h"
#include "native.h"
#include "rail.h"
#include "reference_cli.h"
#include "relayout.h"
#include "report.h"
#include "requirements_cli.h"
#include "roundtrip.h"
#include "schem_cli.h"
#include "simulate_cli.h"
#include "status.h"
#include "stock_cli.h"
#include "stress.h"
#include "system_cli.h"
#include "text.h"
#include "tx_cli.h"
#include "upgrade_cli.h"
#include "vary_cli.h"
#include "review_cli.h"
#include "copperline_parts_commands.h"

/* Fixed storage; keep the roughly 3.9 MiB Circuit JSON workspace off the
 * process stack. */
/* One process runs one command. The state is too large for the stack. */
static CpContext g_context; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpRoundtripResult g_roundtrip; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
static CpCircuitInspect g_circuit_inspect; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static size_t text_len(const char *text, size_t cap)
{
    size_t len = 0U;
    if (text == NULL) {
        return 0U;
    }
    while (len < cap && text[len] != '\0') {
        len++;
    }
    return len;
}

static const char usage[] =
    "Usage: copperline inspect <project-dir-or-file> [--part REF] [--net NAME]\n"
    "       copperline inspect --circuit-json <file>\n"
    "       copperline roundtrip <project-dir-or-file> --copy <new-directory> [options]\n"
    "       copperline check requirements <file> [--measure ID POINT VALUE UNIT]... [--resolve ID POINT MODE SOURCE]\n"
    "       copperline check part <record.json> [--reviewed <binding.json>]\n"
    "       copperline check stock <request.json> [--response <response.json>] [options]\n"
    "       copperline check reference <file.json> [--reviewed <binding.json>] [--circuit-json]\n"
    "       copperline check rails <model.json>\n"
    "       copperline check constraints <model.json>\n"
    "       copperline check stress <model.json>\n"
    "       copperline check schematic <project> --expect <expectation.json>\n"
    "       copperline check upgrade <project> [--target <upgraded-project>] [--evidence <expectation.json>]\n"
    "       copperline check handoff <directory> [--require approved]\n"
    "       copperline import part <request.json> --as-of <YYYY-MM-DD> [options]\n"
    "       copperline generate schematic <plan.json> --output <new-directory>\n"
    "       copperline generate expectation (<plan.json> | --project <project>) --output <new-file>\n"
    "       copperline generate constraints <model.json> --project <directory> --output <new-directory>\n"
    "       copperline generate bom <project> --output <new-directory>\n"
    "       copperline generate handoff <name.review.json> --output <new-directory> [--require approved]\n"
    "       copperline generate review <project> --output <new-directory> [--facts <review-facts.json>]\n"
    "       copperline relayout <project-dir-or-file> --sheet <file> --output <new-directory>\n"
    "       copperline simulate system <scenario.json> --output <new-directory>\n"
    "       copperline simulate circuit <project> --bench <bench.json> --requirements <requirements.json> --output <new-directory>\n"
    "       copperline simulate variation <project> --study <study.json> --bench <bench.json> --requirements <requirements.json> --output <new-directory> [--replay <earlier-directory>]\n"
    "       copperline eval <project> (--edit-sheet SHEET --edit-ref REF --edit-value VALUE | --baseline DIR --proposed DIR --scope SCOPE | --apply DIGEST)\n"
    "       copperline upgrade <project> [--to VERSION] | --adopt DIGEST | --back\n"
    "       copperline lookup <project-dir-or-file> --net <name>\n"
    "       copperline preview <project-dir-or-file> --sheet <file> --reference <ref>\n"
    "           (--value <value> | --place)\n"
    "       copperline mcp --root <directory>\n"
    "       copperline tx <project> [--checkpoint <name>] [--recover <digest>]\n"
    "       copperline review <name.review.json> [--require approved]\n"
    "       copperline review <name.review.json> (--approve | --waive | --reject | --reopen | --sign) ..., see 'copperline review --help'\n";
/* A C11 compiler must accept 4095 bytes in one string, so there are two. */
static const char notes[] =
    "Read-only inspection and lossless copy of a local KiCad 10 project.\n"
    "Offline inspection of a prebuilt Circuit JSON file with --circuit-json.\n"
    "Read-only check of structured requirements with check requirements.\n"
    "Read-only check of a part record against the installed KiCad libraries with check part.\n"
    "Read-only comparison of build quantities with one saved stock response with check stock.\n"
    "Read-only check of reference circuits and their instances with check reference.\n"
    "Read-only check of rail budgets, supply sequences and interfaces with check rails.\n"
    "Read-only calculation of net classes, widths and spacings with check constraints.\n"
    "Read-only check of derating, tolerances and fault effects with check stress.\n"
    "Offline conversion of a saved datasheets.md response to a draft record with import part.\n"
    "Draft KiCad 10 project from Circuit JSON and part records with generate schematic.\n"
    "KiCad 10 net classes and custom rules for a generated project with generate constraints.\n"
    "Review drawings of a schematic with a pin index and findings with generate review.\n"
    "New layout for one existing sheet, in a copy of the project, with relayout.\n"
    "Read-only check of a KiCad project against a reviewed expectation with check schematic.\n"
    "Read-only comparison of a project with its KiCad upgrade with check upgrade.\n"
    "Compare a reviewed Modelica model with the requirements in OpenModelica with simulate system.\n"
    "Test of a reviewed circuit test bench with ngspice with simulate circuit.\n"
    "Sensitivity and random samples of a reviewed variation study with simulate variation.\n"
    "Preview of a design change and apply of exactly this preview with eval.\n"
    "Preview, adoption and way back of a newer KiCad for one project with upgrade.\n"
    "Pins of a net with lookup, and the result of one edit without a change to a file\n"
    "with preview. KiCad does not check these answers.\n"
    "Model Context Protocol server for AI agents with mcp.\n"
    "Recovery of an interrupted change and undo of a finished change with tx.\n"
    "Requirements matrix, open decisions and decision records of a design with review.\n"
    "Parts list and test points of a project with generate bom.\n"
    "Package of one revision with generate handoff, and its examination with check handoff.\n"
    "Round-trip options: --edit-sheet SHEET --edit-ref REF --edit-value VALUE,\n"
    "       --toolchain-only, --convert.\n"
    "Trusted machine settings: KICAD_CLI, KICAD_SHARE, COPPERLINE_KICAD_TIMEOUT_MS,\n"
    "       COPPERLINE_NGSPICE, COPPERLINE_OMC, COPPERLINE_SIM_TIMEOUT_MS.\n"
    "Exits: 0 success, 1 internal error, 2 invalid input, 3 failed gate, 4 unsupported format or scope, 5 external tool failure, 6 timeout, 7 environment.\n";

/* Write the command lines of engine/parts after those of this file. */
static bool write_parts_usage(FILE *out)
{
    const size_t count = sizeof cp_parts_usage / sizeof cp_parts_usage[0];
    for (size_t i = 0U; i < count && cp_parts_usage[i] != NULL; i++) {
        if (fputs(cp_parts_usage[i], out) == EOF) {
            return false;
        }
    }
    return true;
}

static bool write_usage(FILE *out)
{
    if (fputs(usage, out) == EOF || !write_parts_usage(out)
        || fputs(notes, out) == EOF) {
        return false;
    }
    return true;
}

static int usage_error(CpContext *context, const char *reason, const char *message)
{
    static const char recovery[] =
        "Usage: copperline inspect (<project> | --circuit-json <file>) | "
        "check requirements | check part | check stock | check reference | "
        "check rails | check constraints | check stress | check schematic | "
        "check upgrade | check handoff | import part | "
        "generate schematic | generate expectation | generate constraints | "
        "generate bom | generate handoff | "
        "generate review | "
        "relayout | simulate circuit | simulate system | simulate variation | lookup | "
        "preview | eval | upgrade | review | tx | mcp --root <dir>"
        CP_PARTS_RECOVERY ". Options: --help.";
    /* A text that does not fit in the error would be empty in the report. */
    _Static_assert(sizeof recovery <= (size_t)CP_RECOVERY_CAP,
                   "The list of the commands is too long for an error.");
    cp_error_set(&context->error, CP_STATUS_INPUT, "invalid_input", reason,
                 message, recovery);
    if (!cp_report_write(context, stdout) || fflush(stdout) != 0) {
        return 1;
    }
    return (int)CP_STATUS_INPUT;
}

static int roundtrip_usage_error(CpContext *context, const char *message)
{
    cp_error_set(&context->error, CP_STATUS_INPUT, "invalid_input", "usage", message,
        "Usage: copperline roundtrip <project-dir-or-file> --copy <new-directory> [--edit-sheet SHEET --edit-ref REF --edit-value VALUE] [--toolchain-only | --convert]");
    cp_roundtrip_result_init(&g_roundtrip);
    if (!cp_roundtrip_report_write(context, &g_roundtrip, stdout) || fflush(stdout) != 0) {
        return 1;
    }
    return (int)CP_STATUS_INPUT;
}

static bool roundtrip_option(const char *arg)
{
    return (bool)(cp_text_is(arg, "--copy") || cp_text_is(arg, "--edit-sheet")
        || cp_text_is(arg, "--edit-ref") || cp_text_is(arg, "--edit-value")
        || cp_text_is(arg, "--toolchain-only") || cp_text_is(arg, "--convert")
        || cp_text_is(arg, "--help") || cp_text_is(arg, "-h"));
}

static const char *roundtrip_value(int argc, char **argv, int *index)
{
    if (*index + 1 >= argc || roundtrip_option(argv[*index + 1])) {
        return NULL;
    }
    (*index)++;
    return argv[*index];
}

typedef struct {
    const char *path;
    const char *copy;
    const char *sheet;
    const char *reference;
    const char *value;
    bool toolchain_only;
    bool convert;
} RoundtripArgs;

static int roundtrip_set_option(CpContext *context, int argc, char **argv,
                                int *index, RoundtripArgs *args)
{
    if (args == NULL) {
        return (int)CP_STATUS_INTERNAL;
    }
    const char *arg = argv[*index];
    const char **slot = NULL;
    if (cp_text_is(arg, "--copy")) {
        slot = &args->copy;
    } else if (cp_text_is(arg, "--edit-sheet")) {
        slot = &args->sheet;
    } else if (cp_text_is(arg, "--edit-ref")) {
        slot = &args->reference;
    } else if (cp_text_is(arg, "--edit-value")) {
        slot = &args->value;
    }
    if (slot != NULL) {
        const char *value = roundtrip_value(argc, argv, index);
        if (*slot != NULL || value == NULL) {
            return roundtrip_usage_error(context, "Invalid or duplicate round-trip option value.");
        }
        *slot = value;
        return -1;
    }
    if (cp_text_is(arg, "--toolchain-only") || cp_text_is(arg, "--convert")) {
        bool *flag = cp_text_is(arg, "--toolchain-only")
            ? &args->toolchain_only : &args->convert;
        if (*flag) {
            return roundtrip_usage_error(context, "Duplicate round-trip mode option.");
        }
        *flag = true;
        return -1;
    }
    return roundtrip_usage_error(context, "Unknown round-trip option.");
}

static int roundtrip_finish_args(CpContext *context, const RoundtripArgs *state,
                                 CpRoundtripRequest *request)
{
    if (state->path == NULL || state->copy == NULL) {
        return roundtrip_usage_error(context,
            "A project path and --copy destination are required.");
    }
    if (state->toolchain_only && state->convert) {
        return roundtrip_usage_error(context,
            "Select only one of --toolchain-only or --convert.");
    }
    size_t edit_count = (state->sheet != NULL ? 1U : 0U)
        + (state->reference != NULL ? 1U : 0U) + (state->value != NULL ? 1U : 0U);
    if (edit_count != 0U && edit_count != 3U) {
        return roundtrip_usage_error(context,
            "Provide --edit-sheet, --edit-ref and --edit-value together.");
    }
    if (edit_count != 0U && (state->toolchain_only || state->convert)) {
        return roundtrip_usage_error(context,
            "Edit options cannot be combined with a toolchain mode.");
    }
    request->project_path = state->path;
    request->copy_path = state->copy;
    request->edit_sheet = state->sheet;
    request->edit_reference = state->reference;
    request->edit_value = state->value;
    request->edit_requested = (bool)(edit_count == 3U);
    request->mode = state->toolchain_only ? CP_RT_MODE_TOOLCHAIN_ONLY
        : (state->convert ? CP_RT_MODE_CONVERT : CP_RT_MODE_ROUND_TRIP);
    return -1;
}

static int roundtrip_step_arg(CpContext *context, int argc, char **argv,
                              int *index, RoundtripArgs *args)
{
    const char *arg = argv[*index];
    if (arg[0] == '-') {
        return roundtrip_set_option(context, argc, argv, index, args);
    }
    if (args->path != NULL || !cp_platform_path_ok(arg)
        || text_len(arg, CP_PATH_CAP) >= CP_PATH_CAP) {
        return roundtrip_usage_error(context, "Provide exactly one project path.");
    }
    args->path = arg;
    return -1;
}

static int roundtrip_parse(CpContext *context, int argc, char **argv,
                           RoundtripArgs *args, CpRoundtripRequest *request)
{
    *args = (RoundtripArgs){NULL, NULL, NULL, NULL, NULL, false, false};
    for (int i = 2; i < argc; ++i) {
        int status = roundtrip_step_arg(context, argc, argv, &i, args);
        if (status >= 0) {
            return status;
        }
    }
    return roundtrip_finish_args(context, args, request);
}

static int roundtrip_cli(int argc, char **argv)
{
    CpContext *context = &g_context;
    cp_context_init(context);
    RoundtripArgs args;
    CpRoundtripRequest request = {NULL, NULL, NULL, NULL, NULL, false,
                                  CP_RT_MODE_ROUND_TRIP, false, false,
                                  NULL};
    int parsed = roundtrip_parse(context, argc, argv, &args, &request);
    if (parsed >= 0) {
        return parsed;
    }
    cp_roundtrip_result_init(&g_roundtrip);
    int status = cp_roundtrip_run(context, &request, &g_roundtrip) ? 0
        : (int)context->error.status;
    if (status < 0) {
        status = 1;
    }
    if (!cp_roundtrip_report_write(context, &g_roundtrip, stdout)
        || fflush(stdout) != 0) {
        return 1;
    }
    return status;
}

static bool query_valid(const char *value)
{
    size_t len = text_len(value, CP_TEXT_CAP);
    return (bool)(len > 0U && len < CP_TEXT_CAP && cp_text_is_name(value));
}

static bool path_valid(const char *value)
{
    return (bool)(cp_platform_path_ok(value)
                  && text_len(value, CP_PATH_CAP) < CP_PATH_CAP);
}

static bool known_option(const char *arg)
{
    return (bool)(cp_text_is(arg, "--part") || cp_text_is(arg, "--net")
                  || cp_text_is(arg, "--circuit-json")
                  || cp_text_is(arg, "--help") || cp_text_is(arg, "-h"));
}

typedef struct {
    const char *path;
    const char *part;
    const char *net;
    const char *circuit_json;
} ArgState;

static int parse_arg(CpContext *context, int argc, char **argv, int *index, ArgState *state)
{
    const char *arg = argv[*index];
    if (cp_text_is(arg, "--part")) {
        if (state->part != NULL || *index + 1 >= argc
            || argv[*index + 1][0] == '-' || !query_valid(argv[*index + 1])) {
            return usage_error(context, "usage", "Invalid or missing --part value.");
        }
        (*index)++;
        state->part = argv[*index];
        return -1;
    }
    if (cp_text_is(arg, "--net")) {
        if (state->net != NULL || *index + 1 >= argc
            || known_option(argv[*index + 1]) || !query_valid(argv[*index + 1])) {
            return usage_error(context, "usage", "Invalid or missing --net value.");
        }
        (*index)++;
        state->net = argv[*index];
        return -1;
    }
    if (cp_text_is(arg, "--circuit-json")) {
        if (state->circuit_json != NULL || *index + 1 >= argc
            || argv[*index + 1][0] == '-' || !path_valid(argv[*index + 1])) {
            return usage_error(context, "usage",
                "Invalid or missing --circuit-json value.");
        }
        (*index)++;
        state->circuit_json = argv[*index];
        return -1;
    }
    if (arg[0] == '-') {
        return usage_error(context, "usage", "Unknown option.");
    }
    if (state->path == NULL && path_valid(arg)) {
        state->path = arg;
        return -1;
    }
    return usage_error(context, "usage", "Provide exactly one project path.");
}

static int parse_args(CpContext *context, int argc, char **argv,
                      CpInspectRequest *request, const char **circuit_json)
{
    ArgState state = {NULL, NULL, NULL, NULL};
    *circuit_json = NULL;
    for (int i = 2; i < argc; ++i) {
        int status = parse_arg(context, argc, argv, &i, &state);
        if (status >= 0) {
            return status;
        }
    }
    if (state.circuit_json != NULL) {
        if (state.path != NULL || state.part != NULL || state.net != NULL) {
            return usage_error(context, "usage",
                "Use --circuit-json <file> without a project path, --part or --net.");
        }
        *circuit_json = state.circuit_json;
        return -1;
    }
    if (state.path == NULL) {
        return usage_error(context, "usage", "A project path is required.");
    }
    if (state.part != NULL && state.net != NULL) {
        return usage_error(context, "usage", "Select a part or a net, not both.");
    }
    request->project_path = state.path;
    request->part_query = state.part;
    request->net_query = state.net;
    return -1;
}

static int run_circuit_inspect(const char *path)
{
    CpCircuitInspectRequest request;
    request.path = path;
    request.root = NULL;
    bool ok = cp_circuit_inspect_file(&request, &g_circuit_inspect);
    if (!cp_circuit_report_write(&g_circuit_inspect, stdout)
        || fflush(stdout) != 0) {
        return 1;
    }
    return ok ? 0 : (int)g_circuit_inspect.error.status;
}

/* Each check command. The requirements command also reports an unknown name. */
static int check_cli(int argc, char **argv)
{
    if (argc >= 3 && cp_text_is(argv[2], "part")) {
        return cp_part_cli_run(argc, argv, stdout);
    }
    if (argc >= 3 && cp_text_is(argv[2], "stock")) {
        return cp_stock_cli_run(argc, argv, stdout);
    }
    if (argc >= 3 && cp_text_is(argv[2], "reference")) {
        return cp_ref_cli_run(argc, argv, stdout);
    }
    if (argc >= 3 && cp_text_is(argv[2], "rails")) {
        return cp_rail_cli_run(argc, argv, stdout);
    }
    if (argc >= 3 && cp_text_is(argv[2], "constraints")) {
        return cp_pcb_cli_run(argc, argv, stdout);
    }
    if (argc >= 3 && cp_text_is(argv[2], "stress")) {
        return cp_stress_cli_run(argc, argv, stdout);
    }
    if (argc >= 3 && (cp_text_is(argv[2], "schematic")
                      || cp_text_is(argv[2], "upgrade"))) {
        return cp_check_cli_run(argc, argv, &g_context, stdout);
    }
    if (argc >= 3 && cp_text_is(argv[2], "handoff")) {
        return cp_handoff_cli_run(argc, argv, stdout);
    }
    return cp_requirements_cli_run(argc, argv, stdout);
}

/* Commands that change a project, their previews, and fast lookups. Return -1
 * for another command. */
static int change_cli(CpContext *context, int argc, char **argv)
{
    if (cp_text_is(argv[1], "lookup") || cp_text_is(argv[1], "preview")) {
        return cp_native_cli_run(argc, argv, stdout);
    }
    if (cp_text_is(argv[1], "eval")) {
        return cp_eval_cli_run(argc, argv, context, stdout);
    }
    if (cp_text_is(argv[1], "upgrade")) {
        return cp_upgrade_cli_run(argc, argv, context, stdout);
    }
    if (cp_text_is(argv[1], "tx")) {
        return cp_tx_cli_run(argc, argv, context, stdout);
    }
    if (argc >= 2 && cp_text_is(argv[1], "review")) {
        return cp_review_cli_run(argc, argv, stdout);
    }
#ifdef COPPERLINE_TEST_FAULTS
    if (cp_text_is(argv[1], "tx-test-apply")) {
        return cp_tx_cli_test_apply(argc, argv, stdout);
    }
#endif
    return -1;
}

/* Commands that write new files and change no project. Return -1 for another
 * command. */
static int new_file_cli(CpContext *context, int argc, char **argv)
{
    if (cp_text_is(argv[1], "import")) {
        return cp_part_import_cli_run(argc, argv, stdout);
    }
    if (cp_text_is(argv[1], "relayout")) {
        return cp_relayout_cli_run(context, argc, argv, stdout);
    }
    if (argc < 3 || !cp_text_is(argv[1], "generate")) {
        return -1;
    }
    if (cp_text_is(argv[2], "schematic")) {
        return cp_schem_cli_run(argc, argv, stdout);
    }
    if (cp_text_is(argv[2], "expectation")) {
        return cp_check_cli_run(argc, argv, context, stdout);
    }
    if (cp_text_is(argv[2], "constraints")) {
        return cp_pcb_cli_run(argc, argv, stdout);
    }
    if (cp_text_is(argv[2], "bom")) {
        return cp_bom_cli_run(argc, argv, context, stdout);
    }
    if (cp_text_is(argv[2], "handoff")) {
        return cp_handoff_cli_run(argc, argv, stdout);
    }
    if (cp_text_is(argv[2], "review")) {
        return cp_drawings_cli_run(argc, argv, context, stdout);
    }
    return -1;
}

/* Each simulate command. Without a known name, the answer names all of them. */
static int simulate_cli(int argc, char **argv, CpContext *context)
{
    if (argc >= 3 && cp_text_is(argv[2], "circuit")) {
        return cp_simulate_cli_run(argc, argv, context, stdout);
    }
    if (argc >= 3 && cp_text_is(argv[2], "system")) {
        return cp_system_cli_run(argc, argv, stdout);
    }
    if (argc >= 3 && cp_text_is(argv[2], "variation")) {
        return cp_vary_cli_run(argc, argv, context, stdout);
    }
    return usage_error(context, "usage",
        "Use 'copperline simulate circuit', 'copperline simulate system' or 'copperline simulate variation'.");
}

int copperline_main(int argc, char **argv)
{
    CpContext *context = &g_context;
    int status = 0;
    cp_context_init(context);
    if (argc >= 2 && cp_text_is(argv[1], "--version")) {
        if (fputs("copperline " COPPERLINE_VERSION "\n", stdout) == EOF
            || fflush(stdout) != 0) {
            return 1;
        }
        return 0;
    }
    if (argc >= 2 && (cp_text_is(argv[1], "--help") || cp_text_is(argv[1], "-h"))) {
        if (!write_usage(stdout) || fflush(stdout) != 0) {
            return 1;
        }
        return 0;
    }
    int parts_status = 0;
    if (cp_parts_run(argc, argv, stdout, &parts_status)) {
        return parts_status;
    }
    if (argc >= 2 && cp_text_is(argv[1], "roundtrip")) {
        return roundtrip_cli(argc, argv);
    }
    if (argc >= 2 && cp_text_is(argv[1], "check")) {
        return check_cli(argc, argv);
    }
    int written = argc >= 2 ? new_file_cli(context, argc, argv) : -1;
    if (written < 0 && argc >= 2) {
        written = change_cli(context, argc, argv);
    }
    if (written >= 0) {
        return written;
    }
    if (argc >= 2 && cp_text_is(argv[1], "simulate")) {
        return simulate_cli(argc, argv, context);
    }
    if (argc >= 2 && cp_text_is(argv[1], "mcp")) {
        return cp_mcp_cli_run(argc, argv);
    }
    if (argc < 3 || !cp_text_is(argv[1], "inspect")) {
        return usage_error(context, "usage",
            "Use 'copperline inspect <project-dir-or-file>', 'copperline roundtrip <project> --copy <dir>', 'copperline check requirements <file>' or --help.");
    }
    CpInspectRequest request = {NULL, NULL, NULL, NULL};
    const char *circuit_json = NULL;
    int parsed = parse_args(context, argc, argv, &request, &circuit_json);
    if (parsed >= 0) {
        return parsed;
    }
    if (circuit_json != NULL) {
        return run_circuit_inspect(circuit_json);
    }
    status = cp_inspect_run(context, &request);
    if (!cp_report_write(context, stdout) || fflush(stdout) != 0) {
        return 1;
    }
    return status;
}

int main(int argc, char **argv)
{
    if (!cp_platform_output_init()) {
        return (int)CP_STATUS_INTERNAL;
    }
    if (!cp_platform_arguments_ok()) {
        cp_context_init(&g_context);
        return usage_error(&g_context, "usage",
            "On Windows the command line can have ASCII characters only. Use the MCP server for other text.");
    }
    return copperline_main(argc, argv);
}
