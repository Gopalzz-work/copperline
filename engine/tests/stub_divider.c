#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/cp_limits.h"
#include "../src/platform/platform.h"
#include "../src/status.h"
#include "../src/text.h"

/* A program with the arguments of ngspice for the bench of fixtures/variation.
 * It reads the supply and the two resistors of the divider A from its input,
 * and calculates the output. So each sample has its own value. A file next to
 * it changes its behaviour:
 *   stub-version      the text of the version
 *   stub-fail LOW HIGH    no result if R201 is between these two values in ohm
 *   stub-sleep LOW HIGH   no end if R201 is between these two values. The file
 *                         stub-asleep then exists.
 *   stub-slow LOW HIGH    the same, but the program continues when the file
 *                         stub-asleep-continue exists. Without it, the program
 *                         fails after 20 s.
 *   stub-offset VOLT      the output is this much higher
 * The two values are not in the range, so a run at a bound does not have it. */
enum { DECK_CAP = 262144, LINE_CAP = 256 };

typedef struct {
    double supply;
    double upper;
    double lower;
    char saved[64];
} Deck;

static char deck_text[DECK_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

static bool read_text(const char *path, char *out, size_t cap)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    const size_t count = fread(out, 1U, cap - 1U, file);
    out[count] = '\0';
    const bool good = ferror(file) == 0 && count + 1U < cap;
    return fclose(file) == 0 && good;
}

static bool read_marker(const char *directory, const char *name, char *out,
                        size_t cap)
{
    char path[CP_PATH_CAP];
    out[0] = '\0';
    return cp_path_join(path, directory, name)
        && cp_platform_path_kind(path) == CP_FS_FILE
        && read_text(path, out, cap);
}

/* The two numbers of a marker, or 0. */
static bool in_range(const char *directory, const char *name, double value)
{
    char text[LINE_CAP];
    char *end = NULL;
    if (!read_marker(directory, name, text, sizeof text)) {
        return false;
    }
    const double low = strtod(text, &end);
    const double high = strtod(end, NULL);
    return value > low && value < high;
}

static int version(const char *directory)
{
    char line[LINE_CAP];
    if (!read_marker(directory, "stub-version", line, sizeof line)) {
        (void)cp_copy(line, sizeof line, "ngspice-42");
    }
    return fputs("******\n** ", stdout) == EOF || fputs(line, stdout) == EOF
        || fputs(" : Circuit level simulation program\n", stdout) == EOF
        || fflush(stdout) != 0 ? 1 : 0;
}

/* ngspice must get no setting of the user, and it must write text. */
static bool environment_ok(void)
{
    char value[CP_ENV_CAP];
    return cp_platform_env_get("SPICE_LIB_DIR", value, sizeof value)
            == CP_ENV_ABSENT
        && cp_platform_env_get("SPICE_ASCIIRAWFILE", value, sizeof value)
            == CP_ENV_OK && cp_text_is(value, "1")
        && cp_platform_env_get("LC_ALL", value, sizeof value) == CP_ENV_OK
        && cp_text_is(value, "C")
        && cp_platform_env_get("SPICE_SCRIPTS", value, sizeof value)
            == CP_ENV_OK && cp_platform_path_kind(value) != CP_FS_DIR;
}

/* The last word of the line that starts with this name. */
static bool last_value(const char *name, double *out)
{
    const char *line = strstr(deck_text, name);
    const char *end = line == NULL ? NULL : strchr(line + 1, '\n');
    if (end == NULL) {
        return false;
    }
    const char *word = end;
    while (word > line && word[-1] != ' ') {
        word--;
    }
    char *stop = NULL;
    *out = strtod(word, &stop);
    return stop == end;
}

/* R201 is the part 0 of the bench, and R202 is the part 1. A source has its
 * ends exchanged and a negative value. */
static bool read_deck(const char *path, Deck *d)
{
    static const char save[] = "\n.save ";
    if (!read_text(path, deck_text, sizeof deck_text)
        || !last_value("\nr_p0 ", &d->upper)
        || !last_value("\nr_p1 ", &d->lower)
        || !last_value("\nv_s0 ", &d->supply)
        || strstr(deck_text, "\n.op\n") == NULL) {
        return false;
    }
    d->supply = -d->supply;
    const char *from = strstr(deck_text, save);
    size_t used = 0U;
    if (from == NULL) {
        return false;
    }
    from += sizeof save - 1U;
    while (used + 1U < sizeof d->saved && from[used] > ' ') {
        d->saved[used] = from[used];
        used++;
    }
    d->saved[used] = '\0';
    return used > 0U && from[used] == '\n';
}

static bool write_log(const char *path, bool failed)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    const bool good = fputs(failed
        ? "Circuit: copperline circuit simulation\nWarning: singular matrix:  check node n4\n"
        : "Circuit: copperline circuit simulation\n", file) != EOF;
    return fclose(file) == 0 && good;
}

static bool write_raw(const char *path, const Deck *d, double value)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    const bool good = fprintf(file,
        "Title: copperline circuit simulation\n"
        "Date: Thu Jan  1 00:00:00  2026\n"
        "Plotname: Operating Point\nFlags: real\n"
        "No. Variables: 1\nNo. Points: 1       \nVariables:\n"
        "\t0\t%s\tvoltage\nValues:\n0\t\t%.15e\n\n", d->saved, value) > 0;
    return fclose(file) == 0 && good;
}

static bool tell_asleep(const char *directory)
{
    char path[CP_PATH_CAP];
    FILE *file = cp_path_join(path, directory, "stub-asleep")
        ? fopen(path, "wb") : NULL;
    if (file == NULL) {
        return false;
    }
    const bool good = fputs("asleep\n", file) != EOF;
    return fclose(file) == 0 && good;
}

/* The sender of the signals makes the file after the last signal, so each one
 * comes while this program runs, also on a slow computer. */
static bool wait_for_sender(const char *directory)
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, directory, "stub-asleep-continue")
        || !tell_asleep(directory)) {
        return false;
    }
    for (unsigned i = 0U; i < 2000U; ++i) {
        if (cp_platform_path_kind(path) == CP_FS_FILE) {
            return true;
        }
        cp_platform_sleep_ms(10U);
    }
    return false;
}

static int run(const char *directory, char **argv)
{
    Deck d = {0.0, 0.0, 0.0, {0}};
    char text[LINE_CAP];
    if (!cp_text_is(argv[1], "-n") || !cp_text_is(argv[2], "-b")
        || !cp_text_is(argv[3], "-r") || !cp_text_is(argv[5], "-o")
        || !environment_ok() || !read_deck(argv[7], &d)) {
        return 9;
    }
    if (in_range(directory, "stub-sleep", d.upper)) {
        if (!tell_asleep(directory)) {
            return 9;
        }
        cp_platform_sleep_ms(30000U);
        return 1;
    }
    if (in_range(directory, "stub-slow", d.upper)
        && !wait_for_sender(directory)) {
        return 9;
    }
    const bool failed = in_range(directory, "stub-fail", d.upper);
    double value = d.supply * d.lower / (d.upper + d.lower);
    if (read_marker(directory, "stub-offset", text, sizeof text)) {
        value += strtod(text, NULL);
    }
    return write_log(argv[6], failed)
        && (failed || write_raw(argv[4], &d, value)) ? 0 : 9;
}

int main(int argc, char **argv)
{
    char program[CP_PATH_CAP];
    char directory[CP_PATH_CAP];
    if (!cp_platform_output_init() || !cp_platform_canonical(program, argv[0])
        || !cp_path_dirname(directory, program)) {
        return 9;
    }
    if (argc == 2 && cp_text_is(argv[1], "--version")) {
        return version(directory);
    }
    return argc == 8 ? run(directory, argv) : 9;
}
