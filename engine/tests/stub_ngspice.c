#include <stdio.h>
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
    return fputs("******\n** ", stdout) == EOF || fputs(line, stdout) == EOF
        || fputs(" : Circuit level simulation program\n", stdout) == EOF
        || fflush(stdout) != 0 ? 1 : 0;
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
    if (!copy_answer(directory, "answers/log.txt", argv[6])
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
