#include <stdio.h>
#include "../src/cp_limits.h"
#include "../src/platform/platform.h"
#include "../src/text.h"

static bool marker_present(const char *directory, const char *name)
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, directory, name)) {
        return false;
    }
    return cp_platform_path_kind(path) == CP_FS_FILE;
}

static bool read_line(const char *path, char out[CP_NAME_CAP])
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    char *got = fgets(out, (int)CP_NAME_CAP, file);
    bool ok = got != NULL;
    if (fclose(file) != 0) {
        ok = false;
    }
    out[CP_NAME_CAP - 1U] = '\0';
    return ok;
}

static bool sidecar_line(const char *directory, const char *name,
                         char out[CP_NAME_CAP])
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, directory, name)) {
        return false;
    }
    return read_line(path, out);
}

static int print_line(const char *text)
{
    if (fputs(text, stdout) == EOF) {
        return 1;
    }
    if (fputc('\n', stdout) == EOF) {
        return 1;
    }
    return 0;
}

static int print_oversize(void)
{
    for (unsigned i = 0U; i < 400U; ++i) {
        if (fputc('A', stdout) == EOF) {
            return 1;
        }
    }
    return fputc('\n', stdout) == EOF ? 1 : 0;
}

static int record_flood(const char *path)
{
    FILE *log = fopen(path, "ab");
    if (log == NULL) {
        return 1;
    }
    bool ok = (bool)(fputc('x', log) != EOF && fputc('\n', log) != EOF);
    if (fclose(log) != 0) {
        ok = false;
    }
    return ok ? 0 : 1;
}

static int print_flood(void)
{
    static const char chunk[] =
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n";
    char log_path[CP_PATH_CAP] = {0};
    bool log_enabled = (bool)(cp_platform_env_get("COPPERLINE_TEST_FLOOD_LOG",
        log_path, sizeof log_path) == CP_ENV_OK);
    for (unsigned i = 0U; i < 2000U; ++i) {
        if (fputs(chunk, stdout) == EOF || fflush(stdout) != 0) {
            return 1;
        }
        if (log_enabled && record_flood(log_path) != 0) {
            return 1;
        }
        cp_platform_sleep_ms(5U);
    }
    return 0;
}

static int warn_stderr(void)
{
    for (unsigned i = 0U; i < 400U; ++i) {
        if (fputc('W', stderr) == EOF) {
            return 1;
        }
    }
    if (fputs("\nwarning: stub diagnostic line\n", stderr) == EOF) {
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 1 || argv == NULL || argv[0] == NULL) {
        return 2;
    }
    char directory[CP_PATH_CAP];
    if (!cp_path_dirname(directory, argv[0])) {
        if (fputs("Stub cannot resolve its directory.\n", stderr) == EOF) {
            return 1;
        }
        return 2;
    }
    if (marker_present(directory, "stub-hang")) {
        cp_platform_sleep_ms(10000U);
        return 2;
    }
    if (marker_present(directory, "stub-fail")) {
        if (fputs("Stub failure requested.\n", stderr) == EOF) {
            return 1;
        }
        return 3;
    }
    if (marker_present(directory, "stub-garbage")) {
        return print_line("not-a-version");
    }
    if (marker_present(directory, "stub-oversize")) {
        return print_oversize();
    }
    if (marker_present(directory, "stub-flood")) {
        return print_flood();
    }
    if (marker_present(directory, "stub-warn")) {
        if (warn_stderr() != 0) {
            return 1;
        }
    }
    if (argc != 4 || !cp_text_is(argv[1], "version")
        || !cp_text_is(argv[2], "--format")) {
        return 2;
    }
    char value[CP_NAME_CAP] = {0};
    if (cp_text_is(argv[3], "plain")) {
        if (!sidecar_line(directory, "stub-version.txt", value)) {
            return 2;
        }
        return print_line(value);
    }
    if (cp_text_is(argv[3], "commit")) {
        if (!sidecar_line(directory, "stub-commit.txt", value)) {
            return 2;
        }
        return print_line(value);
    }
    return 2;
}
