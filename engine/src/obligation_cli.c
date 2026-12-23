#include "obligation_cli.h"
#include "board_args.h"
#include "board_workspace.h"
#include "command_storage.h"
#include "obligation_check.h"
#include "text.h"

static const char usage[] =
    "Usage: copperline check obligations <board.kicad_pcb> [--obligation OB-014] [--from N] [--limit N]";

typedef struct {
    const char *board;
    const char *number;
    const char *from;
    const char *limit;
} Args;

bool cp_obligation_cli_accepts(int argc, char **argv)
{
    return (bool)(argc >= 3 && cp_text_is(argv[1], "check")
                  && cp_text_is(argv[2], "obligations"));
}

static bool fail_value(CpBoardResult *result, const char *message, const char *argument, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *value)
{
    cp_error_set(&result->error, CP_STATUS_INPUT, "invalid_input", "usage", message, usage);
    result->refusal.argument = argument;
    result->refusal.measured = value;
    return false;
}

static bool read_args(int argc, char **argv, CpOblQuestion *question, CpBoardResult *result)
{
    Args args = {NULL, NULL, NULL, NULL};
    const CpBoardOption options[] = {
        {"--obligation", &args.number}, {"--from", &args.from}, {"--limit", &args.limit}
    };
    const CpBoardOptions all = {options, sizeof options / sizeof options[0], &args.board};
    bool good = cp_board_args_read(argc, argv, 3, &all, usage, &result->refusal, &result->error);
    result->path = args.board;
    if (!good) {
        return false;
    }
    if (!cp_board_args_number(args.from, 0U, &question->from)) {
        return fail_value(result, "A page needs a number for --from.", "--from", args.from);
    }
    if (!cp_board_args_number(args.limit, 1U, &question->limit)) {
        return fail_value(result, "A page needs a number from 1 for --limit.", "--limit",
                          args.limit);
    }
    question->number = args.number == NULL ? 0U : cp_obligation_number(args.number);
    if (args.number != NULL && question->number == 0U) {
        return fail_value(result, "An obligation has an ID such as OB-014.", "--obligation",
                          args.number);
    }
    result->refusal.query = args.number;
    return true;
}

/* Read the board only for its hash and to refuse a file that is no board. */
static bool read_board(CpBoardResult *result)
{
    CpBoardWorkspace board;
    if (!cp_board_workspace_open(&board, result->path, &result->error)) {
        return false;
    }
    result->opened = true;
    result->bytes = board.len;
    result->hash = board.hash;
    bool good = cp_board_read(board.data, board.len, NULL, &result->info, &result->error);
    cp_board_workspace_release(&board);
    return good;
}

/* No checker measures an obligation yet, so nothing reads the settings of the
 * project, and their hash is 0. The first checker (#58) gives its function and
 * the hash of all that it reads. */
static void check(CpOblWork *work, const CpOblQuestion *question, uint64_t board_hash,
                  CpBoardResult *result)
{
    if (!cp_obligation_judge(work, question, board_hash)) {
        cp_error_set(&result->error, CP_STATUS_TIMEOUT, "timeout", "stopped",
            "The check was stopped before it was complete.", "Run the command again.");
        return;
    }
    size_t index = question->number == 0U ? 0U : cp_obl_find(&work->set, question->number);
    if (question->number > 0U && (index >= work->set.count
        || !cp_obl_active(&work->set, &work->set.items[index]))) {
        cp_error_set(&result->error, CP_STATUS_INPUT, "invalid_input", "unknown_obligation",
            "The board has no obligation with this ID, or an engineer removed it.",
            "Run the command without --obligation. The findings have the IDs.");
        return;
    }
    result->rejected = (bool)!cp_obligation_passed(work);
}

int cp_obligation_cli_write(int argc, char **argv, CpSink *out)
{
    static const CpBoardResult empty = {0};
    /* Too large for the stack. */
    static CpBoardResult result; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpOblWork *work = &cp_command_storage.mcp.operation.obligation.work;
    CpOblQuestion question = {0U, 0U, 0U, NULL, NULL};
    uint64_t hash = 0U;
    result = empty;
    result.table = &cp_obligation_refusals;
    cp_board_info_init(&result.info);
    if (read_args(argc, argv, &question, &result) && read_board(&result)
        && cp_obligation_load(work, result.path, &result.refusal, &result.error)) {
        hash = cp_obl_board_hash(result.hash, 0U);
        check(work, &question, hash, &result);
    }
    if (!cp_obligation_report(work, &question, &result, hash, out)) {
        return (int)CP_STATUS_INTERNAL;
    }
    return result.rejected ? (int)CP_STATUS_GATE : (int)result.error.status;
}

int cp_obligation_cli_run(int argc, char **argv, FILE *out)
{
    CpSink sink;
    cp_sink_file(&sink, out);
    return cp_obligation_cli_write(argc, argv, &sink);
}

static const CpToolParameter parameters[] = {
    {"board", NULL, CP_TOOL_PATH, true, NULL, 0U, 0U,
     "Relative path of the .kicad_pcb file."},
    {"obligation", "--obligation", CP_TOOL_TEXT, false, NULL, 0U, 0U,
     "Get one obligation with all its facts, for example OB-014."},
    {"from", "--from", CP_TOOL_NUMBER, false, NULL, 0U, 999999999U,
     "First finding of the page. Use the value next of the page before."},
    {"limit", "--limit", CP_TOOL_NUMBER, false, NULL, 1U, 999999999U,
     "Most findings of the page. With it, the reply can be up to six times longer."}
};

static const CpToolMember members[] = {
    {"board", "object", "The file, its hash and its format."},
    CP_BOARD_ITEM_MEMBERS,
    {"complete", "boolean", "true if each obligation has a result."},
    {"obligations_file", "string", "The file with the obligations of the board."},
    {"profile", "object", "The layout profile with the default limits, if the board has one. unconfirmed_limits is the number of its chosen limits that nobody compared with their source. Above 0, an adoption is not enough."},
    {"counts", "object", "Number of failed, not_checked, not_applicable, waived, passed and removed."},
    {"unmeasured", "object", "The number of obligations without a result that this version cannot measure, if there are some."},
    {"findings", "object",
     "A page with total, from, items and next. Failures are first, then what is not checked. Passes are only counted."}
};

const CpTool cp_tool_check_obligations = {
    "check_obligations", "Check the layout obligations",
    "Get the state of each layout obligation of a KiCad 10 board: what must be true, the limit, its source and the measured value. ok is true only if each one passes. A result is not an approval. In a finding, mandatory: the board cannot be approved before it passes, is waived or is removed. advisory: the engineer did not approve its limit yet. A limit of the profile needs adopt, another limit or an input needs accept. object_unknown: the design does not identify its part, pin or net, so nobody can accept it. match: why the circuit needs it.",
    CP_TOOL_COMMAND, "check obligations", cp_obligation_cli_write, NULL,
    parameters, sizeof parameters / sizeof parameters[0],
    members, sizeof members / sizeof members[0], false, false
};
