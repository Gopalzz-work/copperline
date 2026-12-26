/* Change each saved input of the router many times, and give each one to its fuzz
 * function. The changes are the same in each run.
 * Usage: copperline-ses-changes <corpus directory> <changes> <router|board>
 * "router" has the session and the result file, and "board" has the board and the project.
 * Two tests run at the same time, because a board needs more time. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parts_fuzz.h"

enum {
    INPUT_CAP = 65536
};

CpPartsFuzz cp_fuzz_router_session;
CpPartsFuzz cp_fuzz_router_result;
CpPartsFuzz cp_fuzz_router_board;
CpPartsFuzz cp_fuzz_router_project;

static char seed[INPUT_CAP + 1];
static char input[INPUT_CAP + 1];
static uint32_t state = 1U;

static uint32_t random_below(uint32_t limit)
{
    state = state * 1664525U + 1013904223U;
    return (state >> 8) % limit;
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

static size_t load(const char *dir, const char *name)
{
    char path[4096];
    int written = snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *file = written > 0 && (size_t)written < sizeof path ? fopen(path, "rb") : NULL;
    size_t len = file == NULL ? 0U : fread(seed, 1U, INPUT_CAP, file);
    if (file == NULL || fclose(file) != 0) {
        return 0U;
    }
    seed[len] = '\0';
    return len;
}

/* Is the input accepted? */
static bool run(CpPartsFuzz *parser, size_t len)
{
    CpFuzzInput now = {input, len, INPUT_CAP, NULL};
    unsigned sink = 0U;
    return (bool)(parser(&now, &sink) == 0 && sink != 0U);
}

static bool run_changes(CpPartsFuzz *parser, size_t len, unsigned long count)
{
    unsigned long accepted = 0UL;
    memcpy(input, seed, len + 1U);
    if (len == 0U || !run(parser, len)) {
        printf("FAIL the input without a change is refused\n");
        return false;
    }
    for (unsigned long i = 0UL; i < count; ++i) {
        memcpy(input, seed, len + 1U);
        size_t changed = mutate(len);
        if (random_below(2U) == 1U && changed > 0U) {
            changed = mutate(changed);
        }
        accepted += run(parser, changed) ? 1UL : 0UL;
    }
    printf("%lu changed inputs, %lu accepted\n", count, accepted);
    return (bool)(accepted > 0UL && accepted < count);
}

int main(int argc, char **argv)
{
    static const struct {
        const char *part;
        CpPartsFuzz *parser;
        const char *file;
    } inputs[] = {
        {"router", cp_fuzz_router_session, "router-session/freerouting.ses"},
        {"router", cp_fuzz_router_result, "router-result/complete.json"},
        {"board", cp_fuzz_router_board, "router-board/objects.kicad_pcb"},
        {"board", cp_fuzz_router_project, "router-project/classes.kicad_pro"}
    };
    unsigned long count = argc == 4 ? strtoul(argv[2], NULL, 10) : 0UL;
    unsigned used = 0U;
    bool good = true;
    for (size_t i = 0U; count > 0UL && i < sizeof inputs / sizeof inputs[0]; ++i) {
        if (strcmp(inputs[i].part, argv[3]) == 0) {
            good = (bool)(run_changes(inputs[i].parser, load(argv[1], inputs[i].file), count)
                          && good);
            used++;
        }
    }
    if (used != 2U) {
        return 2;
    }
    printf("%s\n", good ? "PASS" : "FAIL");
    return good ? 0 : 1;
}
