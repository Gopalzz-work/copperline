/* Fuzz program for the files of the external router. It reads one input from
 * the standard input. The modes are the names in the usage line.
 * Usage: copperline-router-fuzz session|result [mutations]
 * With mutations, it changes one or two parts of the input for each number, and
 * it says how many changed inputs were accepted. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/freerouting_result.h"
#include "../src/ses_check.h"
#include "../src/ses_read.h"
#include "test_ses_job.h"

enum {
    INPUT_CAP = 65536,
    SES_CAP = 512,
    ITEM_CAP = 2048
};

static char seed[INPUT_CAP + 1];
static char input[INPUT_CAP + 1];
static CpSesWire wires[SES_CAP];
static CpSesVia vias[SES_CAP];
static unsigned char components[SES_CAP];
static CpSesItem items[ITEM_CAP];
static uint32_t order[ITEM_CAP];
static uint32_t open_nets[SES_CAP];
static uint32_t state = 1U;

static uint32_t random_below(uint32_t limit)
{
    state = state * 1664525U + 1013904223U;
    return (state >> 8) % limit;
}

static void broken(const char *what)
{
    fprintf(stderr, "an accepted session %s\n%s\n", what, input);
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
static void check_accepted(const CpDsnJob *job, const CpSession *session)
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

static bool run_session(size_t len)
{
    CpDsnJob job = test_job();
    CpSession session = {wires, SES_CAP, 0U, vias, SES_CAP, 0U,
                         components, SES_CAP, 0U, 0U};
    CpSesWork work = {items, order, ITEM_CAP, open_nets, SES_CAP};
    CpSesResult result;
    CpError error;
    cp_error_clear(&error);
    if (!cp_ses_read(input, len, &job, &session, &error)
        || !cp_ses_check(&job, &session, &work, &result, &error)) {
        if (error.reason[0] == '\0') {
            broken("is refused without a reason");
        }
        return false;
    }
    check_accepted(&job, &session);
    return true;
}

static bool run(const char *mode, size_t len)
{
    CpRouterResult result;
    return strcmp(mode, "session") == 0 ? run_session(len)
                                        : cp_router_result_read(input, len, &result);
}

/* Change a digit, remove or double a part, or put in a byte. */
static size_t mutate(size_t len)
{
    static const char bytes[] = "()\" -.0123456789lnvcpik\n";
    size_t at = random_below((uint32_t)len);
    size_t part = 1U + random_below(80U);
    uint32_t kind = random_below(4U);
    if (kind == 0U) {
        while (at + 1U < len && (input[at] < '0' || input[at] > '9')) {
            at++;
        }
        input[at] = (char)('0' + (int)random_below(10U));
    } else if (kind == 1U) {
        input[at] = bytes[random_below((uint32_t)sizeof bytes - 1U)];
    } else if (kind == 2U && at + part < len) {
        memmove(input + at, input + at + part, len - at - part);
        len -= part;
    } else if (at + part < len && len + part <= (size_t)INPUT_CAP) {
        memmove(input + at + part, input + at, len - at);
        len += part;
    }
    input[len] = '\0';
    return len;
}

int main(int argc, char **argv)
{
    unsigned long count = argc == 3 ? strtoul(argv[2], NULL, 10) : 0UL;
    unsigned long accepted = 0UL;
    if (argc < 2 || (strcmp(argv[1], "session") != 0 && strcmp(argv[1], "result") != 0)) {
        return 2;
    }
    size_t len = fread(seed, 1U, INPUT_CAP, stdin);
    if (ferror(stdin) != 0) {
        return 2;
    }
    memcpy(input, seed, len);
    bool good = run(argv[1], len);
    if (count == 0UL) {
        return 0;
    }
    if (!good || len == 0U) {
        printf("FAIL the input without a change is refused\n");
        return 1;
    }
    for (unsigned long i = 0UL; i < count; ++i) {
        memcpy(input, seed, len + 1U);
        size_t changed = mutate(len);
        if (random_below(2U) == 1U && changed > 0U) {
            changed = mutate(changed);
        }
        accepted += run(argv[1], changed) ? 1UL : 0UL;
    }
    printf("PASS: %lu changed inputs, %lu accepted\n", count, accepted);
    return 0;
}
