/* Fuzz modes "router-board" and "router-project" of copperline-fuzz-parser. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/board.h"
#include "../src/board_workspace.h"
#include "../src/dsn_board.h"
#include "../src/dsn_build.h"
#include "../src/dsn_write.h"
#include "../src/text.h"
#include "parts_fuzz.h"

CpPartsFuzz cp_fuzz_router_board;
CpPartsFuzz cp_fuzz_router_project;

enum {
    INDEX_BYTES = 4194304,
    JOB_BYTES = 1048576,
    DESIGN_BYTES = 4194304,
    LINKS = 65536,
    /* Bytes after the memory of the job, which must not change. */
    GUARD_BYTES = 64,
    GUARD = 0xA5
};

static union {
    double align;
    unsigned char bytes[INDEX_BYTES];
} index_memory;
static union {
    double align;
    unsigned char bytes[JOB_BYTES + GUARD_BYTES];
} job_memory;
static char design[DESIGN_BYTES];
static CpBoardIndex board_index;
static CpDsnRules rules;
static CpDsnBoard board;

static void broken(const char *what)
{
    (void)fprintf(stderr, "%s\n", what);
    abort();
}

/* The job must be correct for the check of the adapter, also for a strange
 * board. If not, the program must refuse the board for a reason of its own. */
static bool make_job(bool keep_tracks, CpError *error)
{
    const CpDsnBoardRequest request = {NULL, {{0U, 0U}}, keep_tracks};
    const CpDsnMemory memory = {job_memory.bytes, JOB_BYTES};
    memset(&job_memory.bytes[JOB_BYTES], GUARD, GUARD_BYTES);
    cp_error_clear(error);
    bool ok = cp_dsn_board_job(&board_index, &rules, &request, &memory, &board, error);
    for (size_t i = 0U; i < (size_t)GUARD_BYTES; ++i) {
        if (job_memory.bytes[(size_t)JOB_BYTES + i] != (unsigned char)GUARD) {
            broken("the job is larger than its memory");
        }
    }
    if (!ok && (error->reason[0] == '\0' || cp_text_is(error->reason, "invalid_route_job")
                || cp_text_is(error->reason, "internal_error"))) {
        broken("a board gives a job that is not correct");
    }
    return ok;
}

int cp_fuzz_router_board(const CpFuzzInput *input, unsigned *sink)
{
    static CpBoardInfo info;
    static uint32_t links[LINKS];
    const CpDsnWork work = {links, LINKS};
    CpText out;
    CpError error;
    CpBoardWorkspace workspace = {input->data, input->capacity, input->len, 0U,
                                  index_memory.bytes, sizeof index_memory.bytes};
    cp_error_clear(&error);
    if (!cp_dsn_rules_read(&rules, "", 0U, &error)
        || !cp_board_read(input->data, input->len, NULL, &info, &error)
        || !cp_board_index_build(&board_index, &workspace, &error)
        || !make_job(true, &error) || !make_job(false, &error)) {
        return 0;
    }
    if (board.memory_used > (size_t)JOB_BYTES
        || board.job.net_count != board_index.net_count + 1U) {
        broken("the job does not agree with the board");
    }
    cp_text_init(&out, design, sizeof design);
    *sink ^= cp_dsn_write(&board.job, &work, &out, &error) ? 1U : 2U;
    return 0;
}

int cp_fuzz_router_project(const CpFuzzInput *input, unsigned *sink)
{
    static const char *const nets[] = {"", "A", "GND", "VCC_3V3", "/usb/DP_1", "C{slash}D"};
    CpError error;
    uint64_t steps = CP_DSN_STEPS;
    cp_error_clear(&error);
    if (!cp_dsn_rules_read(&rules, input->data, input->len, &error)) {
        if (error.reason[0] == '\0') {
            broken("a project is refused, but without a reason");
        }
        return 0;
    }
    for (size_t i = 0U; i < sizeof nets / sizeof nets[0]; ++i) {
        CpDsnNetRule rule = {-1, -1, -1, -1, false};
        if (cp_dsn_rules_net(&rules, nets[i], &rule, &steps, &error)
            && (rule.clearance < 0 || rule.track_width < 0 || rule.via_size < 0
                || rule.via_drill < 0 || rule.via_size < rule.via_drill)) {
            broken("a net has a wrong rule");
        }
    }
    *sink ^= 1U;
    return 0;
}
