#include <stdio.h>
#include <string.h>
#include "../src/cp_limits.h"
#include "../src/text.h"

enum { GUARD_BYTES = 16 };

typedef struct {
    unsigned char before[GUARD_BYTES];
    char out[CP_PATH_CAP];
    unsigned char after[GUARD_BYTES];
} GuardedPath;

static int guard_intact(const GuardedPath *guarded)
{
    for (size_t i = 0U; i < GUARD_BYTES; ++i) {
        if (guarded->before[i] != 0xA5U || guarded->after[i] != 0x5AU) {
            return 0;
        }
    }
    return 1;
}

static void guard_prepare(GuardedPath *guarded)
{
    memset(guarded->before, 0xA5, sizeof guarded->before);
    memset(guarded->out, 0xCC, sizeof guarded->out);
    memset(guarded->after, 0x5A, sizeof guarded->after);
}

static void fill_base(char *base, size_t length, char value, int trailing_slash)
{
    for (size_t i = 0U; i < length; ++i) {
        base[i] = value;
    }
    if (trailing_slash != 0 && length > 0U) {
        base[length - 1U] = '/';
    }
    base[length] = '\0';
}

static int expect_false(const char *base, const char *name, const char *label)
{
    GuardedPath guarded;
    guard_prepare(&guarded);
    if (cp_path_join(guarded.out, base, name)) {
        fprintf(stderr, "FAIL %s: expected false\n", label);
        return 1;
    }
    if (!guard_intact(&guarded)) {
        fprintf(stderr, "FAIL %s: guard bytes changed\n", label);
        return 1;
    }
    return 0;
}

static int expect_true(const char *base, const char *name, const char *expected,
                       const char *label)
{
    GuardedPath guarded;
    guard_prepare(&guarded);
    if (!cp_path_join(guarded.out, base, name)) {
        fprintf(stderr, "FAIL %s: expected true\n", label);
        return 1;
    }
    if (!guard_intact(&guarded)) {
        fprintf(stderr, "FAIL %s: guard bytes changed\n", label);
        return 1;
    }
    if (strcmp(guarded.out, expected) != 0) {
        fprintf(stderr, "FAIL %s: unexpected result '%s'\n", label, guarded.out);
        return 1;
    }
    return 0;
}

int main(void)
{
    char base[CP_PATH_CAP + 1];
    int failures = 0;

    fill_base(base, 1023U, 'a', 0);
    failures += expect_false(base, "kicad-cli", "base1023 no slash kicad-cli");
    failures += expect_false(base, "x", "base1023 no slash x");
    failures += expect_false(base, "template/sym-lib-table",
                             "base1023 no slash table");

    fill_base(base, 1023U, 'a', 1);
    failures += expect_false(base, "x", "base1023 trailing slash");

    fill_base(base, 1022U, 'a', 0);
    failures += expect_false(base, "x", "base1022 no slash");
    failures += expect_false(base, "kicad-cli", "base1022 no slash kicad-cli");

    fill_base(base, 1022U, 'a', 1);
    {
        char expected[CP_PATH_CAP];
        memcpy(expected, base, 1022U);
        expected[1022] = 'x';
        expected[1023] = '\0';
        failures += expect_true(base, "x", expected, "base1022 trailing slash x");
    }
    failures += expect_false(base, "xy", "base1022 trailing slash two chars");

    fill_base(base, 1021U, 'a', 0);
    {
        char expected[CP_PATH_CAP];
        memcpy(expected, base, 1021U);
        expected[1021] = '/';
        expected[1022] = 'x';
        expected[1023] = '\0';
        failures += expect_true(base, "x", expected, "base1021 no slash x");
    }

    fill_base(base, 1024U, 'a', 0);
    failures += expect_false(base, "x", "base1024 no terminator");

    if (failures != 0) {
        return 1;
    }
    puts("PASS unit_path_join");
    return 0;
}
