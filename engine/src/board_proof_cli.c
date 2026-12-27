#include "board_proof_cli.h"
#include "board_args.h"
#include "board_proof_answer.h"
#include "board_proof_run.h"
#include "command_storage.h"
#include "platform/platform.h"
#include "platform/stop.h"
#include "text.h"

static const char usage[] =
    "Usage: copperline check board <board.kicad_pcb> [--baseline <earlier.kicad_pcb>] [--from N] [--limit N] [--report short|full]";

static const char help[] =
    "\nProve a board with the design rules check of KiCad. KiCad works on private\n"
    "copies, and the project is not changed. The result says pass only if each\n"
    "mandatory check ran with a complete list and found nothing. With --baseline,\n"
    "the result also compares the findings with an earlier state of the board. It\n"
    "never makes a violation acceptable.\n\n"
    "The short report has the verdict and one page of findings, what blocks a\n"
    "release first. --from and --limit select another page. --report full gives\n"
    "the complete record with the hash of each file.\n";

typedef struct {
    CpProofRequest request;
    CpProofPage page;
    bool full;
} Question;

bool cp_proof_cli_accepts(int argc, char **argv)
{
    return (bool)(argc > 2 && cp_text_is(argv[1], "check")
                  && cp_text_is(argv[2], "board"));
}

static bool fail_value(CpBoardResult *heading, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *argument, const char *value)
{
    cp_error_set(&heading->error, CP_STATUS_INPUT, "invalid_input", "usage", message,
                 usage);
    heading->refusal.argument = argument;
    heading->refusal.measured = value;
    return false;
}

static bool read_arguments(int argc, char **argv, Question *question,
                           CpBoardResult *heading)
{
    const char *from = NULL;
    const char *limit = NULL;
    const char *report = NULL;
    const CpBoardOption options[] = {
        {"--baseline", &question->request.baseline}, {"--from", &from},
        {"--limit", &limit}, {"--report", &report}
    };
    const CpBoardOptions all = {options, sizeof options / sizeof options[0],
                                &question->request.board};
    const bool good = cp_board_args_read(argc, argv, 3, &all, usage, &heading->refusal,
                                         &heading->error);
    heading->path = question->request.board;
    if (!good) {
        return false;
    }
    if (question->request.baseline != NULL
        && !cp_board_args_is_board(question->request.baseline)) {
        return fail_value(heading, "The option --baseline needs the path of a .kicad_pcb file.",
                          "--baseline", question->request.baseline);
    }
    if (!cp_board_args_number(from, 0U, &question->page.from)) {
        return fail_value(heading, "The option --from needs a number.", "--from", from);
    }
    if (!cp_board_args_number(limit, 1U, &question->page.limit)) {
        return fail_value(heading, "The option --limit needs a number from 1.", "--limit",
                          limit);
    }
    question->full = (bool)(report != NULL && cp_text_is(report, "full"));
    if (report != NULL && !question->full && !cp_text_is(report, "short")) {
        return fail_value(heading, "The option --report needs short or full.", "--report",
                          report);
    }
    return true;
}

int cp_proof_cli_write(int argc, char **argv, CpSink *out)
{
    static const CpBoardResult empty = {0};
    CpProofRun *run = &cp_command_storage.mcp.operation.proof;
    Question question = {{NULL, NULL, NULL}, {0U, 0U}, false};
    run->heading = empty;
    cp_board_info_init(&run->heading.info);
    const CpStatus status = read_arguments(argc, argv, &question, &run->heading)
        ? cp_proof_run(&question.request, run) : CP_STATUS_INPUT;
    run->heading.table = &cp_proof_refusals;
    if (question.full && run->heading.error.status == CP_STATUS_OK) {
        const bool written = cp_proof_write(&run->input, &run->result, out);
        cp_sink_char(out, '\n');
        return written && cp_sink_flush(out) && !cp_sink_overflowed(out)
            ? (int)status : (int)CP_STATUS_INTERNAL;
    }
    return cp_proof_answer(&run->heading, &run->input, &run->result, &question.page, out)
        ? (int)status : (int)CP_STATUS_INTERNAL;
}

static bool wants_help(int argc, char **argv)
{
    for (int i = 3; i < argc; ++i) {
        if (cp_text_is(argv[i], "--help") || cp_text_is(argv[i], "-h")) {
            return true;
        }
        /* The next word is the value of this option. */
        i += argv[i][0] == '-' ? 1 : 0;
    }
    return false;
}

static bool must_stop(void *context)
{
    (void)context;
    return cp_platform_stop_asked();
}

/* A request to stop ends the proof like an error, so that it always removes the
 * private directory. */
int cp_proof_cli_run(int argc, char **argv, FILE *out)
{
    CpSink sink;
    if (wants_help(argc, argv)) {
        return fputs(usage, out) != EOF && fputs(help, out) != EOF
            && fflush(out) == 0 ? (int)CP_STATUS_OK : (int)CP_STATUS_INTERNAL;
    }
    cp_sink_file(&sink, out);
    cp_platform_stop_watch();
    cp_platform_set_interrupt(must_stop, NULL);
    const int status = cp_proof_cli_write(argc, argv, &sink);
    cp_platform_set_interrupt(NULL, NULL);
    cp_platform_stop_end();
    return status;
}

static const CpToolParameter parameters[] = {
    {"board", NULL, CP_TOOL_PATH, true, NULL, 0U, 0U,
     "Relative path of the .kicad_pcb file, with its project in the same directory."},
    {"baseline", "--baseline", CP_TOOL_PATH, false, NULL, 0U, 0U,
     "Relative path of an earlier state of the board. The report then compares the findings."},
    {"from", "--from", CP_TOOL_NUMBER, false, NULL, 0U, 999999999U,
     "First finding of the page. Use the value next of the page before."},
    {"limit", "--limit", CP_TOOL_NUMBER, false, NULL, 1U, 999999999U,
     "Most findings of the page. With it, the reply can be up to six times longer."}
};

static const CpToolMember members[] = {
    {"board", "object", "The file, its hash and its format."},
    CP_BOARD_ITEM_MEMBERS,
    {"proof", "string", "Always kicad: the program that did the checks."},
    {"verdict", "string",
     "pass, fail or not_checked. not_checked means that a part of the proof is missing. It is not a pass."},
    {"kicad_version", "string", "The version of KiCad that did the checks."},
    {"rules", "string", "The file with the custom rules, if the board has one."},
    {"checks", "object", "Number of checks of KiCad with each result."},
    {"comparison", "object or null",
     "Number of findings that are same, changed, new, resolved or unknown. An earlier state never makes a violation acceptable."},
    {"findings", "object",
     "A page with total, from, items and next. What blocks a release is first."}
};

const CpTool cp_tool_prove_board = {
    "prove_board", "Prove a board with KiCad",
    "Run the design rules check of KiCad on private copies of a board and get the verdict. It also finds a check that did not run, a cut list and a rule that hides a stricter limit. ok is true only for the verdict pass. A pass is not an approval. The call needs KiCad, and for a large board some minutes. Each page runs the checks again.",
    CP_TOOL_COMMAND, "check board", cp_proof_cli_write, NULL,
    parameters, sizeof parameters / sizeof parameters[0],
    members, sizeof members / sizeof members[0], false, false
};
