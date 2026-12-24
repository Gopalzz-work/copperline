/* The command "check board" while another program saves the schematic. The
 * change occurs after Copperline found the sheets and before it copies them.
 *   <program> <board> <new root sheet> <root sheet>
 * Or the same command, and at one moment something else occurs:
 *   <program> tool check board <board>     a request to stop comes at this time
 *   <program> files check board <board>    it comes before the first copy of a file
 *   <program> board check board <board>    it comes while Copperline reads the board
 *   <program> saved check board <board>    the board of KiCad gets no memory
 *   <program> limit check board <board>    KiCad has 1.5 seconds for a check
 * Or more than one command in this process. Each one ends with --then:
 *   <program> calls check board <board> --then check board ... --then */
#include <signal.h>
#include <stdio.h>
#include "../src/board.h"
#include "../src/board_proof_cli.h"
#include "../src/board_workspace.h"
#include "../src/kicad_run.h"

static bool use_after_change(CpKicadRun *run, const CpContext *context,
                             CpError *error);
static bool read_late(const char *text, size_t len, const CpBoardQuery *query,
                      CpBoardInfo *info, CpError *error);
static bool open_late(CpBoardWorkspace *workspace, const char *path, CpError *error);

/* This is the first step after the search for the sheets. */
#define cp_kicad_use use_after_change
#define cp_board_read read_late
#define cp_board_workspace_open open_late
#include "../src/board_proof_run.c" // NOLINT(bugprone-suspicious-include)
#undef cp_kicad_use
#undef cp_board_read
#undef cp_board_workspace_open

static CpProofRun proof;
static const char *new_sheet;
static const char *old_sheet;
static bool no_change;
/* The second word of the command line, or "" for a change of the sheet. */
static const char *moment = "";
static unsigned opened;

#ifdef _WIN32
static bool always(void *context)
{
    (void)context;
    return true;
}
#endif

/* On Windows, Ctrl+C goes to each program of the console, also to the test. So the
 * request is there from now on, as after Ctrl+C. */
static bool ask_to_stop_now(void)
{
#ifdef _WIN32
    cp_platform_set_interrupt(always, NULL);
    return true;
#else
    return raise(SIGTERM) == 0;
#endif
}

static bool read_late(const char *text, size_t len, const CpBoardQuery *query,
                      CpBoardInfo *info, CpError *error)
{
    const bool asked = !cp_text_is(moment, "board") || ask_to_stop_now();
    return asked && cp_board_read(text, len, query, info, error);
}

/* The board of the user is the first one, and the board of KiCad is the second. */
static bool open_late(CpBoardWorkspace *workspace, const char *path, CpError *error)
{
    opened++;
    if (cp_text_is(moment, "saved") && opened == 2U) {
        cp_error_set(error, CP_STATUS_ENV, "environment", "out_of_memory",
            "There is not enough memory to open the board.",
            "Close other programs or use a machine with more memory, then retry.");
        return false;
    }
    return cp_board_workspace_open(workspace, path, error);
}

static bool use_after_change(CpKicadRun *run, const CpContext *context,
                             CpError *error)
{
    char block[4096];
    if (no_change) {
        return cp_kicad_use(run, context, error);
    }
    if (moment[0] != '\0') {
        const bool good = (!cp_text_is(moment, "tool") || ask_to_stop_now())
            && cp_kicad_use(run, context, error)
            && (!cp_text_is(moment, "files") || ask_to_stop_now());
        /* The setting of the user would also shorten the time for the version. */
        run->timeout_ms = cp_text_is(moment, "limit") ? 50U : run->timeout_ms;
        return good;
    }
    FILE *in = fopen(new_sheet, "rb");
    FILE *out = fopen(old_sheet, "wb");
    if (in == NULL || out == NULL) {
        return false;
    }
    size_t got = fread(block, 1U, sizeof block, in);
    while (got > 0U && fwrite(block, 1U, got, out) == got) {
        got = fread(block, 1U, sizeof block, in);
    }
    const bool good = ferror(in) == 0 && ferror(out) == 0;
    (void)fclose(in);
    return fclose(out) == 0 && good && cp_kicad_use(run, context, error);
}

static int calls(int argc, char **argv)
{
    CpSink sink;
    int first = 1;
    no_change = true;
    cp_sink_file(&sink, stdout);
    for (int i = 2; i < argc; ++i) {
        if (cp_text_is(argv[i], "--then")) {
            /* The word before the command is the name of the program. */
            (void)cp_proof_cli_write(i - first, &argv[first], &sink);
            first = i;
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1 && cp_text_is(argv[1], "calls")) {
        return calls(argc, argv);
    }
    if (argc > 2 && cp_proof_cli_accepts(argc - 1, &argv[1])) {
        moment = argv[1];
        return cp_proof_cli_run(argc - 1, &argv[1], stdout);
    }
    if (argc != 4) {
        return 1;
    }
    const CpProofRequest request = {argv[1], NULL, NULL};
    new_sheet = argv[2];
    old_sheet = argv[3];
    const CpStatus status = cp_proof_run(&request, &proof);
    return printf("%d %s", (int)status, proof.error.reason) < 0 ? 1 : 0;
}
