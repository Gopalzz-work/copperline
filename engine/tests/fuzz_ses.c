/* Fuzz mode "router-session" of copperline-fuzz-parser. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "../src/ses_check.h"
#include "../src/ses_read.h"
#include "parts_fuzz.h"
#include "test_ses_job.h"

CpPartsFuzz cp_fuzz_router_session;

enum {
    SES_CAP = 512,
    ITEM_CAP = 2048
};

static CpSesWire wires[SES_CAP];
static CpSesVia vias[SES_CAP];
static unsigned char components[SES_CAP];
static CpSesItem items[ITEM_CAP];
static uint32_t order[ITEM_CAP];
static uint32_t open_nets[SES_CAP];

static void broken(const char *what)
{
    (void)fprintf(stderr, "an accepted session %s\n", what);
    abort();
}

static double distance(CpBoardPoint left, CpBoardPoint right)
{
    double dx = (double)left.x - (double)right.x;
    double dy = (double)left.y - (double)right.y;
    return dx * dx + dy * dy;
}

/* A second, simple look at the sensitive net: each locked track must be in the
 * session, whole or in parts, and nothing else of that net. */
static void check_accepted(const CpDsnJob *job, const CpRouterSession *session)
{
    double limit = 4.0 * (double)CP_DSN_TOLERANCE_NM * (double)CP_DSN_TOLERANCE_NM;
    for (uint32_t i = 0U; i < session->wire_count; ++i) {
        const CpSesWire *wire = &session->wires[i];
        if (wire->net >= job->net_count || wire->layer >= job->layer_count) {
            broken("has an unknown net or layer");
        }
        if (wire->added && (wire->net == 3U
                            || !cp_dsn_layer_has(&job->routed_layers, wire->layer))) {
            broken("adds a track on a wrong net or layer");
        }
    }
    for (uint32_t i = 0U; i < job->wire_count; ++i) {
        for (uint32_t end = 0U; job->wires[i].locked && end < 2U; ++end) {
            bool found = false;
            for (uint32_t k = 0U; k < 2U * session->wire_count; ++k) {
                const CpSesWire *wire = &session->wires[k / 2U];
                found = (bool)(found || (wire->fixed && wire->net == job->wires[i].net
                    && distance(wire->ends[k % 2U], job->wires[i].ends[end]) <= limit));
            }
            /* The end between two tracks in line can be missing. */
            if (!found && i != 0U && i != 1U) {
                broken("moves a locked track");
            }
        }
    }
}

/* Read and check a session for the test board. An accepted session changes
 * sink. A crash tells the fuzzer that an accepted session is not safe. */
int cp_fuzz_router_session(const CpFuzzInput *input, unsigned *sink)
{
    CpDsnJob job = test_job();
    CpRouterSession session = {wires, SES_CAP, 0U, vias, SES_CAP, 0U,
                         components, SES_CAP, 0U, 0U};
    CpSesWork work = {items, order, ITEM_CAP, open_nets, SES_CAP, 0U};
    CpSesResult result;
    CpError error;
    cp_error_clear(&error);
    if (!cp_ses_read(input->data, input->len, &job, &session, &error)
        || !cp_ses_check(&job, &session, &work, &result, &error)) {
        if (error.reason[0] == '\0') {
            broken("is refused, but without a reason");
        }
        return 0;
    }
    check_accepted(&job, &session);
    *sink ^= 1U;
    return 0;
}
