/* Test aid for Linux, never a part of the engine: hide an installed KiCad.
 *
 * On POSIX, discovery always reads the fixed paths below, and no setting of the
 * program changes them. Each command of a synthetic test then also starts the
 * installed kicad-cli two times. This library replaces stat() for these paths
 * only, so that the same program behaves as on a host without KiCad.
 * test_helpers.cmake loads it. case_s6_missing_cli.cmake compares the list with
 * the list of the engine. */
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <string.h>
#include <sys/stat.h>

static const char *const hidden_paths[] = {
    "/usr/bin/kicad-cli",
    "/usr/local/bin/kicad-cli",
    "/opt/kicad/bin/kicad-cli",
    "/snap/bin/kicad-cli",
    "/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli"
};

int stat(const char *restrict path, struct stat *restrict info)
{
    for (size_t i = 0U; i < sizeof hidden_paths / sizeof hidden_paths[0]; ++i) {
        if (strcmp(path, hidden_paths[i]) == 0) {
            errno = ENOENT;
            return -1;
        }
    }
    return fstatat(AT_FDCWD, path, info, 0);
}
