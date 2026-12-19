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

typedef enum {
    CP_FILE_OK = 0,
    CP_FILE_MISSING = 1,
    CP_FILE_UNREADABLE = 2
} CpFileResult;

typedef enum {
    CP_DIR_OK = 0,
    CP_DIR_EXISTS = 1,
    CP_DIR_ERROR = 2
} CpDirResult;

typedef enum {
    CP_SCAN_OK = 0,
    CP_SCAN_TRUNCATED = 1,
    CP_SCAN_ERROR = 2
} CpScanStatus;

typedef struct {
    int fd;
    void *handle;
    bool writable;
    char name[CP_NAME_CAP];
} CpPlatformFile;

typedef enum {
    CP_ENTRY_NONE = 0,
    CP_ENTRY_FILE = 1,
    CP_ENTRY_DIR = 2,
    CP_ENTRY_LINK = 3,
    CP_ENTRY_OTHER = 4,
    CP_ENTRY_ERROR = 5
} CpEntryKind;

typedef struct {
    char path[CP_PATH_CAP];
    char invoke_path[CP_PATH_CAP];
    char source[24];
} CpDiscoveredCli;

typedef struct {
    size_t count;
    size_t seen;
    bool truncated;
    bool failed;
} CpNameScan;

typedef enum {
    CP_ENV_ABSENT = 0,
    CP_ENV_OK = 1,
    CP_ENV_OVER_LIMIT = 2
} CpEnvResult;

CpFileKind cp_platform_path_kind(const char *path);
bool cp_platform_canonical(char out[CP_PATH_CAP], const char *path);
bool cp_platform_is_absolute(const char *path);
bool cp_platform_is_path_separator(char c);
bool cp_platform_is_within(const char *root, const char *path);
bool cp_platform_paths_equal(const char *left, const char *right);
CpEnvResult cp_platform_env_get(const char *key, char *out, size_t cap);
bool cp_platform_clock_ms(uint64_t *now);
void cp_platform_sleep_ms(unsigned ms);
size_t cp_platform_discover_kicad(CpDiscoveredCli *out, size_t max,
                                  bool *limit_exceeded, bool *scan_error);

/* List at most max entries and report complete, truncated or failed scans. */
CpScanStatus cp_platform_list_names(const char *directory,
                                    char names[][CP_NAME_CAP], size_t max,
                                    size_t *count);

void cp_name_scan_init(CpNameScan *scan);
bool cp_name_scan_add(CpNameScan *scan, const char *name,
                      char names[][CP_NAME_CAP], size_t max);
void cp_name_scan_fail(CpNameScan *scan);
CpScanStatus cp_name_scan_status(const CpNameScan *scan);
void cp_name_sort(char names[][CP_NAME_CAP], size_t count);

/* Open a regular file for reading. When root is non-NULL and non-empty, the
 * opened object must resolve inside that canonical root. */
CpFileResult cp_platform_file_open(CpPlatformFile *file, const char *root,
                                   const char *path);
CpFileResult cp_platform_file_read(CpPlatformFile *file, char *buffer,
                                   size_t cap, size_t *got);
bool cp_platform_file_close(CpPlatformFile *file);

/* Write-side operations for transaction-owned staging directories. */
CpDirResult cp_platform_mkdir(const char *path);
CpFileResult cp_platform_file_create(CpPlatformFile *file, const char *root,
                                     const char *path);
CpFileResult cp_platform_file_write(CpPlatformFile *file, const char *data,
                                    size_t len);
CpEntryKind cp_platform_entry_kind(const char *path);
bool cp_platform_remove_link(const char *path);
bool cp_platform_unlink(const char *path);
bool cp_platform_rmdir(const char *path);
bool cp_platform_rename(const char *from, const char *to);
bool cp_platform_file_size(const char *path, unsigned long long *size);

typedef struct {
    uint64_t part1;
    uint64_t part2;
} CpDirIdentity;

/* Capture the device/file identity of an existing real directory without
 * following a final link or reparse point. */
bool cp_platform_dir_identity(const char *path, CpDirIdentity *identity);
/* Remove a directory tree bounded in depth and entry visits using pinned
 * directory handles. The root must still match the captured identity. Never
 * follows links or reparse points and never deletes an unowned replacement. */
bool cp_platform_remove_owned_tree(const char *root, const CpDirIdentity *owned);

#ifdef COPPERLINE_TEST_FAULTS
enum {
    CP_TEST_FS_CREATE_DISPOSE = 1,
    CP_TEST_FS_CLEANUP_CHILD = 2,
    CP_TEST_FS_CLEANUP_ROOT = 3,
    CP_TEST_FS_CLEANUP_FINAL = 4
};
void cp_test_set_fs_hook(void (*hook)(int event));
void cp_test_stage_env_swap(const char *stage_path, const char *swap_var);
bool cp_test_stage_env_identity_fail(const char *stage_path,
                                     const char *fail_var);
#endif

/* Run argv[0] directly without a shell. Capture stdout into out. The caller
 * bounds argv[0] to an existing executable and timeout_ms to 100..60000.
 * The NULL-terminated argv holds at most 8 arguments including argv[0].
 * Capture files never go inside project_root or library_root. */
CpSpawnResult cp_platform_spawn_capture(const char *const *argv, unsigned timeout_ms,
    const char *project_root, const char *library_root,
    char *out, size_t out_cap, size_t *out_len, int *exit_code);

#endif
