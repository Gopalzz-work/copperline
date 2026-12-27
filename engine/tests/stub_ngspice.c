#include <stdio.h>
#include <stdlib.h>
#include "../src/cp_limits.h"
#include "../src/platform/platform.h"
#include "../src/status.h"
#include "../src/text.h"

/* A program with the arguments of ngspice. It gives the recorded results of
 * the directory answers next to it. A file stub-<mode> next to it selects an
 * end that ngspice can have. */

static bool side_path(char out[CP_PATH_CAP], const char *directory,
                      const char *name)
{
    return cp_path_join(out, directory, name);
}

static bool marker(const char *directory, const char *name)
{
    char path[CP_PATH_CAP];
    return (bool)(side_path(path, directory, name)
                  && cp_platform_path_kind(path) == CP_FS_FILE);
}

/* False if a file cannot be written. An answer that does not exist gives no
 * file, as ngspice does after some errors. */
static bool copy_answer(const char *directory, const char *name,
                        const char *target)
{
    char path[CP_PATH_CAP];
    char block[4096];
    if (!side_path(path, directory, name)) {
        return false;
    }
    FILE *in = fopen(path, "rb");
    if (in == NULL) {
        return true;
    }
    FILE *out = fopen(target, "wb");
    if (out == NULL) {
        (void)fclose(in);
        return false;
    }
    bool good = true;
    size_t count = fread(block, 1U, sizeof block, in);
    while (count > 0U && good) {
        good = fwrite(block, 1U, count, out) == count;
        count = fread(block, 1U, sizeof block, in);
    }
    good = ferror(in) == 0 && good;
    good = fclose(in) == 0 && good;
    return fclose(out) == 0 && good;
}

static int flood(void)
{
    for (unsigned i = 0U; i < 4000000U; ++i) {
        if (fputc(i % 64U == 63U ? '\n' : 'A', stdout) == EOF) {
            return 1;
        }
    }
    return fflush(stdout) == 0 ? 0 : 1;
}

/* Wait for the milliseconds that are in the file stub-late, after the text of the
 * version. So a test can use the time before the first run of a slow computer. */
static void end_late(const char *directory)
{
    char path[CP_PATH_CAP];
    char line[16] = "";
    if (!marker(directory, "stub-late")
        || !side_path(path, directory, "stub-late")) {
        return;
    }
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return;
    }
    const bool good = fgets(line, (int)sizeof line, file) != NULL;
    if (fclose(file) == 0 && good) {
        cp_platform_sleep_ms((unsigned)strtoul(line, NULL, 10));
    }
}

static int version(const char *directory)
{
    char path[CP_PATH_CAP];
    char line[64] = "ngspice-42";
    if (marker(directory, "stub-version")
        && side_path(path, directory, "stub-version")) {
        FILE *file = fopen(path, "rb");
        if (file == NULL || fgets(line, (int)sizeof line, file) == NULL
            || fclose(file) != 0) {
            return 1;
        }
    }
    if (fputs("******\n** ", stdout) == EOF || fputs(line, stdout) == EOF
        || fputs(" : Circuit level simulation program\n", stdout) == EOF
        || fflush(stdout) != 0) {
        return 1;
    }
    end_late(directory);
    return 0;
}

/* ngspice must get no setting of the user, and it must write text. */
static bool environment_ok(void)
{
    char value[CP_ENV_CAP];
    if (cp_platform_env_get("SPICE_LIB_DIR", value, sizeof value)
            != CP_ENV_ABSENT
        || cp_platform_env_get("SPICE_ASCIIRAWFILE", value, sizeof value)
            != CP_ENV_OK || !cp_text_is(value, "1")
        || cp_platform_env_get("LC_ALL", value, sizeof value) != CP_ENV_OK
        || !cp_text_is(value, "C")
        || cp_platform_env_get("SPICE_SCRIPTS", value, sizeof value)
            != CP_ENV_OK) {
        return false;
    }
    return cp_platform_path_kind(value) != CP_FS_DIR;
}

/* The name of the answer of a run: run-001.cir gives run-001.raw. */
static bool answer_name(char out[CP_NAME_CAP], const char *deck)
{
    char base[CP_NAME_CAP];
    CpText text;
    size_t dot = 0U;
    if (cp_path_basename(base, deck) != CP_PATH_NAME_OK) {
        return false;
    }
    while (base[dot] != '\0' && base[dot] != '.') {
        dot++;
    }
    base[dot] = '\0';
    cp_text_init(&text, out, CP_NAME_CAP);
    cp_text_add(&text, "answers/");
    cp_text_add(&text, base);
    cp_text_add(&text, ".raw");
    return !text.failed;
}

/* The lines of a normal run of ngspice 42. The path has a text that ngspice
 * uses for an error. */
static const char normal_log[] =
    "Note: can't find the initialization file spinit.\n\n"
    "Note: No compatibility mode selected!\n\n\n"
    "Circuit: copperline circuit simulation\n\n"
    "ASCII raw file \"/home/value is set to 1, ignored/run-001.raw\"\n"
    "Doing analysis at TEMP = 25.000000 and TNOM = 27.000000\n\n"
    "Using SPARSE 1.3 as Direct Linear Solver\n"
    "Note: v_s0: dc value used for op instead of transient time=0 value.\n"
    "No. of Data Columns : 2  \n\n"
    "Initial Transient Solution\n--------------------------\n\n"
    "Node                                   Voltage\n"
    "n1                                           0\n\n\n"
    "No. of Data Rows : 348\n\n"
    "Total analysis time (seconds) = 0.003\n\n"
    "Shared ngspice pages =   10.793 MB.\nStack = 0 bytes.\n";

/* The log of a run without a recorded one. With stub-long-log, more than the
 * permitted text is before the line that refuses the result. */
static bool write_log(const char *directory, const char *target)
{
    static const char line[] = "Warning: singular matrix:  check node n1\n";
    if (marker(directory, "stub-no-log")) {
        return true;
    }
    if (marker(directory, "answers/log.txt")) {
        return copy_answer(directory, "answers/log.txt", target);
    }
    FILE *out = fopen(target, "wb");
    if (out == NULL) {
        return false;
    }
    bool good = fputs(normal_log, out) != EOF;
    if (marker(directory, "stub-long-log")) {
        for (unsigned i = 0U; i < 8000U && good; ++i) {
            good = fputs(line, out) != EOF;
        }
        good = good && fputs("Warning: source stepping failed\n", out) != EOF;
    }
    return fclose(out) == 0 && good;
}

static int run(const char *directory, char **argv)
{
    char answer[CP_NAME_CAP];
    if (!cp_text_is(argv[1], "-n") || !cp_text_is(argv[2], "-b")
        || !cp_text_is(argv[3], "-r") || !cp_text_is(argv[5], "-o")
        || cp_platform_path_kind(argv[7]) != CP_FS_FILE || !environment_ok()
        || !answer_name(answer, argv[7])) {
        return 9;
    }
    /* Only one run, because the test waits for its time limit. */
    if (marker(directory, "stub-sleep")
        && cp_text_is(answer, "answers/run-001.raw")) {
        cp_platform_sleep_ms(30000U);
        return 1;
    }
    if (marker(directory, "stub-flood")) {
        return flood();
    }
    if (!write_log(directory, argv[6])
        || !copy_answer(directory, answer, argv[4])) {
        return 9;
    }
    return marker(directory, "stub-fail") ? 1 : 0;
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
