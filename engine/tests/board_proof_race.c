/* The command "check board" while another program saves the schematic. The
 * change occurs after Copperline found the sheets and before it copies them.
 *   <program> <board> <new root sheet> <root sheet> */
#include <stdio.h>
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

static bool use_after_change(CpKicadRun *run, const CpContext *context,
                             CpError *error)
{
    char block[4096];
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

int main(int argc, char **argv)
{
    if (argc != 4) {
        return 1;
    }
    const CpProofRequest request = {argv[1], NULL, NULL};
    new_sheet = argv[2];
    old_sheet = argv[3];
    const CpStatus status = cp_proof_run(&request, &proof);
    return printf("%d %s", (int)status, proof.error.reason) < 0 ? 1 : 0;
}
