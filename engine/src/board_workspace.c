#include "board_workspace.h"
#include <stdlib.h>
#include "board.h"
#include "platform/platform.h"
#include "text.h"

static bool fail_input(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Provide a readable KiCad board file within the documented size limit.");
    return false;
}

static bool reserve(CpBoardWorkspace *workspace, unsigned long long size,
                    CpError *error)
{
    workspace->capacity = (size_t)size + (size_t)CP_BOARD_EDIT_SLACK;
#ifdef COPPERLINE_TEST_FAULTS
    char value[CP_NAME_CAP];
    if (cp_platform_env_get("COPPERLINE_TEST_BOARD_ALLOC_FAIL", value,
                            sizeof value) == CP_ENV_OK) {
        workspace->data = NULL;
    } else
#endif
    {
        /* Reviewed exception to the no-heap rule: see docs/manual-review-c11.md. */
        // NOLINTNEXTLINE(cppcoreguidelines-no-malloc)
        workspace->data = malloc(workspace->capacity);
    }
    if (workspace->data == NULL) {
        cp_error_set(error, CP_STATUS_ENV, "environment", "out_of_memory",
            "There is not enough memory to open the board.",
            "Close other programs or use a machine with more memory, then retry.");
        return false;
    }
    return true;
}

/* Read up to the reserved capacity. One byte more than the size that the file
 * reported shows that the file changed. */
static bool read_all(CpBoardWorkspace *workspace, CpPlatformFile *file,
                     size_t size)
{
    size_t total = 0U;
    for (size_t step = 0U; step <= size + 1U; ++step) {
        size_t got = 0U;
        if (cp_platform_file_read(file, workspace->data + total, size + 1U - total,
                                  &got) != CP_FILE_OK) {
            return false;
        }
        total += got;
        if (got == 0U || total > size) {
            break;
        }
    }
    workspace->len = total;
    return (bool)(total == size);
}

static bool load(CpBoardWorkspace *workspace, CpPlatformFile *file, CpError *error)
{
    unsigned long long size = 0U;
    if (!cp_platform_file_size_handle(file, &size)) {
        return fail_input(error, "unreadable_board", "The size of the board file is not available.");
    }
    if (size > (unsigned long long)CP_BOARD_MAX_BYTES) {
        return fail_input(error, "limit_exceeded",
            "The board file is larger than the documented limit of 256 MiB.");
    }
    if (!reserve(workspace, size, error)) {
        return false;
    }
    if (!read_all(workspace, file, (size_t)size)) {
        return fail_input(error, "unreadable_board",
            "The board file cannot be read completely, or it changed during the read.");
    }
    return true;
}

bool cp_board_workspace_open(CpBoardWorkspace *workspace, const char *path,
                             CpError *error)
{
    CpPlatformFile file;
    workspace->data = NULL;
    workspace->capacity = 0U;
    workspace->len = 0U;
    workspace->hash = 0U;
    CpFileResult opened = cp_platform_file_open(&file, NULL, path);
    if (opened != CP_FILE_OK) {
        return opened == CP_FILE_MISSING
            ? fail_input(error, "missing_board", "The board file does not exist.")
            : fail_input(error, "unreadable_board", "The board is not a readable regular file.");
    }
    bool loaded = load(workspace, &file, error);
    bool closed = cp_platform_file_close(&file);
    if (loaded && !closed) {
        cp_error_set(error, CP_STATUS_INTERNAL, "io_error", "read_close_failed",
            "The board file did not close correctly after the read.",
            "Check the storage device, then retry.");
    }
    if (!loaded || !closed) {
        cp_board_workspace_release(workspace);
        return false;
    }
    workspace->hash = cp_board_hash_start();
    cp_hash_fnv1a_update(&workspace->hash, (const unsigned char *)workspace->data,
                         workspace->len);
    return true;
}

uint64_t cp_board_hash_start(void)
{
    return 14695981039346656037ULL;
}

void cp_board_workspace_release(CpBoardWorkspace *workspace)
{
    if (workspace != NULL) {
        // NOLINTNEXTLINE(cppcoreguidelines-no-malloc)
        free(workspace->data);
        workspace->data = NULL;
        workspace->capacity = 0U;
        workspace->len = 0U;
    }
}
