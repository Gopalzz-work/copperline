#ifndef COPPERLINE_PLATFORM_H
#define COPPERLINE_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../cp_limits.h"

typedef enum {
    CP_FS_NONE = 0,
    CP_FS_FILE = 1,
    CP_FS_DIR = 2,
    CP_FS_ERROR = 3
} CpFileKind;

typedef enum {
    CP_SPAWN_OK = 0,
    CP_SPAWN_FAILED = 1,
    CP_SPAWN_EXIT = 2,
    CP_SPAWN_TIMEOUT = 3,
    CP_SPAWN_TOO_LARGE = 4
} CpSpawnResult;

typedef struct {
    char path[CP_PATH_CAP];
    char source[24];
} CpDiscoveredCli;

typedef enum {
    CP_ENV_ABSENT = 0,
    CP_ENV_OK = 1,
    CP_ENV_OVER_LIMIT = 2
} CpEnvResult;

CpFileKind cp_platform_path_kind(const char *path);
bool cp_platform_canonical(char out[CP_PATH_CAP], const char *path);
bool cp_platform_is_absolute(const char *path);
bool cp_platform_is_within(const char *root, const char *path);
bool cp_platform_paths_equal(const char *left, const char *right);
CpEnvResult cp_platform_env_get(const char *key, char *out, size_t cap);
bool cp_platform_clock_ms(uint64_t *now);
void cp_platform_sleep_ms(unsigned ms);
size_t cp_platform_discover_kicad(CpDiscoveredCli *out, size_t max,
                                  bool *limit_exceeded);
/* List at most max entries. Set *truncated when more than max entries exist or
 * an entry name does not fit in CP_NAME_CAP, and stop scanning. */
size_t cp_platform_list_names(const char *directory,
                              char names[][CP_NAME_CAP], size_t max,
                              bool *truncated);

/* Run argv[0] directly without a shell. Capture stdout into out. The caller
 * bounds argv[0] to an existing executable and timeout_ms to 100..60000.
 * Capture files never go inside project_root or library_root. */
CpSpawnResult cp_platform_spawn_capture(const char *const *argv, unsigned timeout_ms,
    const char *project_root, const char *library_root,
    char *out, size_t out_cap, size_t *out_len, int *exit_code);

#endif
