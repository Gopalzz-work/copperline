/* The command "check board" while another program saves the schematic. The
 * change occurs after Copperline found the sheets and before it copies them.
 *   <program> <board> <new root sheet> <root sheet>
 * Or the same command, and a request to stop comes at this time:
 *   <program> check board <board>
 * Or more than one command in this process. Each one ends with --then:
 *   <program> calls check board <board> --then check board ... --then */
#include <signal.h>
#include <stdio.h>
#include "../src/board_proof_cli.h"
#include "../src/kicad_run.h"

static bool use_after_change(CpKicadRun *run, const CpContext *context,
                             CpError *error);

/* This is the first step after the search for the sheets. */
#define cp_kicad_use use_after_change
#include "../src/board_proof_run.c" // NOLINT(bugprone-suspicious-include)
#undef cp_kicad_use

static CpProofRun proof;
static const char *new_sheet;
static const char *old_sheet;
static bool no_change;

static bool use_after_change(CpKicadRun *run, const CpContext *context,
                             CpError *error)
{
    char block[4096];
    if (no_change) {
        return cp_kicad_use(run, context, error);
    }
    if (new_sheet == NULL) {
        return raise(SIGTERM) == 0 && cp_kicad_use(run, context, error);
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
    if (argc != 4) {
        return 1;
    }
    if (cp_proof_cli_accepts(argc, argv)) {
        return cp_proof_cli_run(argc, argv, stdout);
    }
    const CpProofRequest request = {argv[1], NULL, NULL};
    new_sheet = argv[2];
    old_sheet = argv[3];
    const CpStatus status = cp_proof_run(&request, &proof);
    return printf("%d %s", (int)status, proof.error.reason) < 0 ? 1 : 0;
}
