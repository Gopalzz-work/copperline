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
    CP_DIR_ERROR = 2,
    CP_DIR_UNCERTAIN = 3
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

/* Work storage of the search for KiCad. It is too large for the stack. */
typedef struct {
    /* PATH, and on Windows then ProgramFiles. */
    char text[CP_PATH_LIST_CAP];
    /* The names in the standard directory of Windows. */
    char names[CP_MAX_SCAN_ENTRIES][CP_NAME_CAP];
} CpDiscoveryWork;

typedef struct {
    /* NULL for each name. Names with another ending do not count in seen. */
    const char *suffix;
    size_t visited;
    size_t count;
    size_t seen;
    bool truncated;
    bool failed;
} CpNameScan;

typedef enum {
    CP_ENV_ABSENT = 0,
    CP_ENV_OK = 1,
    /* Also a value that is there but cannot be read. */
    CP_ENV_OVER_LIMIT = 2
} CpEnvResult;

/* Make a write to a pipe without a reader return an error instead of ending
 * the process. Call it once at process entry, before any output. Child
 * processes keep the disposition that the caller of this process selected. */
bool cp_platform_output_init(void);
/* True for path text that this platform passes to the file system unchanged:
 * UTF-8 without control characters and double quotes on POSIX, and printable
 * ASCII on Windows, where the adapter uses the ANSI calls. */
bool cp_platform_path_ok(const char *path);
/* False when a command-line argument can have other bytes than the user typed.
 * The Windows C runtime replaces characters outside the ANSI code page. */
bool cp_platform_arguments_ok(void);
CpFileKind cp_platform_path_kind(const char *path);
bool cp_platform_canonical(char out[CP_PATH_CAP], const char *path);
bool cp_platform_is_absolute(const char *path);
bool cp_platform_is_path_separator(char c);
bool cp_platform_is_within(const char *root, const char *path);
bool cp_platform_paths_equal(const char *left, const char *right);
CpEnvResult cp_platform_env_get(const char *key, char *out, size_t cap);
/* True also for a variable with an empty value. */
bool cp_platform_env_exists(const char *key);
/* Set a variable for the child processes of this process. NULL removes it. */
bool cp_platform_env_set(const char *key, const char *value);
/* The value of LC_ALL for a program that must read UTF-8 texts. The caller must
 * prove that the program did so, because a system can have no such locale. */
const char *cp_platform_utf8_locale(void);
/* The canonical directory for temporary files. */
bool cp_platform_temp_directory(char out[CP_PATH_CAP]);
bool cp_platform_clock_ms(uint64_t *now);
void cp_platform_sleep_ms(unsigned ms);
/* On Windows, another program can stop the open, the removal or the rename of a
 * file or directory for a short time. The calls of one operation then wait,
 * together at most about one second for opens, two for removals and three for
 * renames. A process starts with one operation, and a server calls this for each
 * later one. */
void cp_platform_operation_begin(void);
/* limit_exceeded is true if the search did not read all of PATH or all names of
 * the standard directory. */
size_t cp_platform_discover_kicad(CpDiscoveryWork *work, CpDiscoveredCli *out,
                                  size_t max, bool *limit_exceeded,
                                  bool *scan_error);

/* List at most max entries and report complete, truncated or failed scans. */
CpScanStatus cp_platform_list_names(const char *directory,
                                    char names[][CP_NAME_CAP], size_t max,
                                    size_t *count);

/* The same for the names with a start and this ending. Other names have no limit for their
 * length, and the directory can have CP_MAX_MATCH_ENTRIES names. */
CpScanStatus cp_platform_list_matching(const char *directory, const char *suffix,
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

/* A pinned real-directory reference. All relative operations start at this
 * handle and reject links or reparse points instead of rechecking a path. */
typedef struct {
    int fd;
    void *handle;
} CpDirRef;

void cp_platform_dir_init(CpDirRef *dir);
bool cp_platform_dir_close(CpDirRef *dir);
bool cp_platform_dir_open(CpDirRef *dir, const char *path);
bool cp_platform_dir_open_at(const CpDirRef *parent, const char *name,
                             CpDirRef *child);
CpDirResult cp_platform_dir_make_at(const CpDirRef *parent, const char *name);
CpEntryKind cp_platform_entry_kind_at(const CpDirRef *parent, const char *name);
CpScanStatus cp_platform_list_names_at(const CpDirRef *parent,
                                       char names[][CP_NAME_CAP], size_t max,
                                       size_t *count);
CpFileResult cp_platform_file_open_at(CpPlatformFile *file,
                                      const CpDirRef *parent, const char *name);
CpFileResult cp_platform_file_create_at(CpPlatformFile *file,
                                        const CpDirRef *parent, const char *name);
bool cp_platform_file_size_handle(const CpPlatformFile *file,
                                  unsigned long long *size);
bool cp_platform_unlink_at(const CpDirRef *parent, const char *name);
bool cp_platform_dir_identity_ref(const CpDirRef *dir, CpDirIdentity *identity);
bool cp_platform_dir_matches_at(const CpDirRef *parent, const char *name,
                                const CpDirIdentity *owned);

/* Operations of a transaction on the files of a project. A flush sends the
 * bytes of a file or the names of a directory to the storage device. Windows
 * has no flush for a directory: its file system writes the names in order. */
bool cp_platform_file_flush(CpPlatformFile *file);
bool cp_platform_dir_flush(const CpDirRef *dir);
/* Move one regular file between two pinned directories of one volume. An
 * existing destination, a link and a directory are refused. */
bool cp_platform_file_move_at(const CpDirRef *from, const char *from_name,
                              const CpDirRef *to, const char *to_name);
/* Give the new file the permission bits of the other file. Windows files get
 * their rights from the directory, so this changes nothing there. */
bool cp_platform_file_mode_copy(const CpPlatformFile *from, CpPlatformFile *to);
/* The same for a new directory. */
bool cp_platform_dir_mode_copy(const CpDirRef *from, const CpDirRef *to);
/* True when the user can write the regular file: it is not read-only, and on
 * Windows no other program keeps it open for itself. */
bool cp_platform_file_writable_at(const CpDirRef *parent, const char *name);
/* Keep a file for this process until cp_platform_file_close. The system releases
 * it when the process ends. The file is made if it is missing, and it stays.
 * CP_DIR_EXISTS: another process has it. */
CpDirResult cp_platform_lock_at(const CpDirRef *dir, const char *name,
                                CpPlatformFile *lock);
/* Remove an empty real directory. A missing directory is not a success. */
bool cp_platform_rmdir_at(const CpDirRef *parent, const char *name);

/* Create the private staging root under a pinned parent and capture its
 * identity from the opened handle. An identity capture failure returns
 * CP_DIR_UNCERTAIN and leaves the path untouched for the caller to report. */
CpDirResult cp_platform_stage_create(const CpDirRef *parent, const char *name,
                                     const char *path, CpDirRef *root,
                                     CpDirIdentity *owned);
/* Rename the verified staging tree to dest_name under the pinned parent
 * without replacing an existing destination. POSIX rechecks the parent-relative
 * staging identity immediately before the atomic no-replace rename; Windows
 * renames the opened staging handle itself. */
bool cp_platform_publish(const CpDirRef *parent, const char *stage_name,
                         const CpDirRef *root, const CpDirIdentity *owned,
                         const char *dest_name);
/* Remove the owned staging tree through pinned handles and the parent-relative
 * identity. Missing, renamed or replaced roots return false untouched. */
bool cp_platform_remove_owned_at(const CpDirRef *parent, const char *name,
                                 const char *path, CpDirRef *root,
                                 const CpDirIdentity *owned);

/* Capture the device/file identity of an existing real directory without
 * following a final link or reparse point. */
bool cp_platform_dir_identity(const char *path, CpDirIdentity *identity);
/* The identity of the file or directory behind the path. This follows links and
 * needs no right to list the directory. */
bool cp_platform_path_identity(const char *path, CpDirIdentity *identity);
/* Remove a directory tree bounded in depth and entry visits using pinned
 * directory handles. The root must still match the captured identity. Never
 * follows links or reparse points and never deletes an unowned replacement. */
bool cp_platform_remove_owned_tree(const char *root, const CpDirIdentity *owned);

#ifdef COPPERLINE_TEST_FAULTS
enum {
    CP_TEST_FS_CREATE_DISPOSE = 1,
    CP_TEST_FS_CLEANUP_CHILD = 2,
    CP_TEST_FS_CLEANUP_ROOT = 3,
    CP_TEST_FS_CLEANUP_FINAL = 4,
    /* The input of a child is written, but not sealed yet (Linux). */
    CP_TEST_FS_INPUT_SEAL = 5,
    /* The first try of a removal or a rename failed, and a wait starts (Windows). */
    CP_TEST_FS_WAIT = 6
};
void cp_test_set_fs_hook(void (*hook)(int event));
/* The next flush of a file or a directory fails. */
void cp_test_fail_next_flush(void);
void cp_test_stage_env_swap(const char *stage_path, const char *swap_var);
bool cp_test_stage_env_identity_fail(const char *stage_path,
                                     const char *fail_var);
#endif

/* The caller can stop a running operation. While a check is set, each file
 * open, each file read and each wait step of a child process calls it. When it
 * returns true, the open or read fails, the child process is stopped as after a
 * timeout, and each later step also fails until the caller sets a new check.
 * The caller must discard the result of a stopped operation. NULL removes the
 * check. */
typedef bool (*CpInterruptCheck)(void *context);
void cp_platform_set_interrupt(CpInterruptCheck check, void *context);
bool cp_platform_interrupted(void);
/* POSIX: if a signal ends this process while a child runs, the adapter stops
 * the child and calls cleanup one time before the process ends. It is a normal
 * call and not a part of a signal handler. NULL removes it. */
typedef void (*CpEndCleanup)(void *context);
void cp_platform_set_cleanup(CpEndCleanup cleanup, void *context);
void cp_platform_run_cleanup(void);

typedef enum {
    CP_STREAM_DATA = 0,
    CP_STREAM_EMPTY = 1,
    CP_STREAM_END = 2,
    CP_STREAM_ERROR = 3
} CpStreamStatus;

enum {
    CP_STREAM_WAIT_MS = 1000,
    CP_STREAM_STALL_MS = 60000
};

/* Raw binary access to standard input and standard output for a message
 * protocol. Do not mix these calls with stdio on the same stream. The state
 * calls report if the stream was open at process start: call them before the
 * process opens another file. */
bool cp_platform_stdin_open(void);
bool cp_platform_stdout_open(void);
/* Read the bytes that are available. With wait, block until there is input.
 * CP_STREAM_EMPTY can also occur with wait: call again. Without wait, a
 * terminal on Windows always gives CP_STREAM_EMPTY. */
CpStreamStatus cp_platform_stdin_read(char *buffer, size_t cap, bool wait,
                                      size_t *got);
/* Write all bytes, also after partial writes. Return false when the reader is
 * gone. On POSIX, also return false when a pipe takes no byte for
 * CP_STREAM_STALL_MS. */
bool cp_platform_stdout_write(const char *data, size_t len);

/* The limits of a child process where the platform has them: Linux limits the
 * address space and the size of each file, and Windows the memory of the job.
 * The size of the captured output and the time have a limit on each platform. */
enum { CP_CHILD_MAX_MEMORY_MIB = 4095, CP_CHILD_MAX_FILE = 268435456 };
/* The most arguments of a child with its own name, and the longest time for
 * one that captures its output. A check of a large board needs some minutes. */
enum { CP_CHILD_MAX_ARGS = 16, CP_CHILD_MAX_TIMEOUT_MS = 1800000 };

/* Run argv[0] directly without a shell. Capture stdout into out. The caller
 * bounds argv[0] to an existing executable and timeout_ms to
 * CP_MIN_TIMEOUT_MS..CP_CHILD_MAX_TIMEOUT_MS. The NULL-terminated argv holds at
 * most CP_CHILD_MAX_ARGS arguments including argv[0].
 * The child and all programs that it started end at the time limit, at a stop
 * request of the caller and when a signal ends this process. The first two give
 * CP_SPAWN_TIMEOUT: cp_platform_interrupted() is true after a stop request.
 * Capture files never go inside project_root or library_root. */
CpSpawnResult cp_platform_spawn_capture(const char *const *argv, unsigned timeout_ms,
    const char *project_root, const char *library_root,
    char *out, size_t out_cap, size_t *out_len, int *exit_code);
/* The number of child processes that this process asked for until now. */
unsigned long long cp_platform_process_count(void);
/* For the platform sources only: count one more. */
void cp_platform_process_add(void);

/* The same, and the child gets the bytes as its standard input. It reads exactly
 * these bytes, also if another program of the same user runs:
 *   Linux          a file in memory with seals against each change. If the
 *                  system cannot make it, the child does not start.
 *   other POSIX    a pipe, which has no name. This process writes the bytes
 *                  while it waits.
 *   Windows        a temporary file that no other program can open.
 * A debugger can still change a process of its user. */
CpSpawnResult cp_platform_spawn_input(const char *const *argv, unsigned timeout_ms,
    const char *input, size_t input_len,
    char *out, size_t out_cap, size_t *out_len, int *exit_code);

/* The time that a person has to answer a child at the terminal. */
enum { CP_TERMINAL_TIMEOUT_MS = 300000 };

/* True if a person can answer: this process has a terminal and is in its
 * foreground. */
bool cp_platform_has_terminal(void);
/* Write all bytes to this terminal itself, not to a standard stream that can go
 * to another place. Return false without such a terminal, and when it takes no
 * byte for CP_TERMINAL_TIMEOUT_MS. */
bool cp_platform_terminal_write(const char *data, size_t len);
/* The same as cp_platform_spawn_input, for a child that asks a person at the
 * terminal. Its messages also go there. timeout_ms is at most
 * CP_TERMINAL_TIMEOUT_MS. The child must not start other programs, because
 * only the child itself is stopped after a timeout on POSIX. */
CpSpawnResult cp_platform_spawn_terminal(const char *const *argv, unsigned timeout_ms,
    const char *input, size_t input_len,
    char *out, size_t out_cap, size_t *out_len, int *exit_code);

/* Paths that no option and no environment variable can change: ssh-keygen of
 * the system, and the list of the persons who can approve. They do not have to
 * exist. */
bool cp_platform_ssh_keygen(char out[CP_PATH_CAP]);
bool cp_platform_approvers(char out[CP_PATH_CAP]);
/* True for a regular file that the current user cannot change, replace or
 * remove. No part of the path is a link. The result is false for root and for
 * an administrator with full rights, because they can change each file. */
bool cp_platform_protected(const char *path);

#endif
