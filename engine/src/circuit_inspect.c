#include "circuit_inspect.h"
#include "platform/platform.h"
#include "status.h"
#include "text.h"

typedef enum {
    READ_OK = 0,
    READ_FAILED = 1,
    READ_LIMIT = 2
} ReadOutcome;

typedef enum {
    PATH_OK = 0,
    PATH_UNREADABLE = 1,
    PATH_ESCAPE = 2
} PathOutcome;

static const char *const RECOVERY_PATH =
    "Pass a printable local Circuit JSON file path inside the allowed root.";
static const char *const RECOVERY_FILE =
    "Provide a readable regular Circuit JSON file of at most 1 MiB.";
static const char *const RECOVERY_ROOT =
    "Pass a readable directory as the allowed root.";
static const char *const RECOVERY_LIMIT =
    "Reduce the Circuit JSON file below the documented 1 MiB budget.";

static bool inspect_fail(CpCircuitInspect *inspect, const char *reason,
                         const char *message, const char *recovery)
{
    cp_error_set(&inspect->error, CP_STATUS_INPUT, "invalid_input", reason,
                 message, recovery);
    cp_circuit_graph_init(&inspect->graph);
    return false;
}

void cp_circuit_inspect_init(CpCircuitInspect *inspect)
{
    if (inspect == NULL) {
        return;
    }
    cp_circuit_workspace_init(&inspect->workspace);
    cp_circuit_graph_init(&inspect->graph);
    cp_error_clear(&inspect->error);
    inspect->input[0] = '\0';
}

static bool root_is_valid(const char *root, char out[CP_PATH_CAP])
{
    if (root == NULL) {
        out[0] = '\0';
        return true;
    }
    if (!cp_platform_path_ok(root) || !cp_platform_canonical(out, root)) {
        return false;
    }
    if (cp_platform_path_kind(out) != CP_FS_DIR) {
        return false;
    }
    char names[1][CP_NAME_CAP];
    size_t count = 0U;
    return cp_platform_list_names(out, names, 1U, &count) != CP_SCAN_ERROR;
}

static PathOutcome path_in_root(const char *root, const char *path) // NOLINT(bugprone-easily-swappable-parameters)
{
    char canonical_path[CP_PATH_CAP] = {0};
    if (!cp_platform_canonical(canonical_path, path)) {
        return PATH_UNREADABLE;
    }
    return cp_platform_is_within(root, canonical_path) ? PATH_OK : PATH_ESCAPE;
}

static ReadOutcome read_circuit_file(CpCircuitInspect *inspect,
                                     CpPlatformFile *file, size_t *length)
{
    size_t total = 0U;
    ReadOutcome status = READ_OK;
    for (size_t step = 0U; step <= (size_t)CP_CIRCUIT_MAX_BYTES; ++step) {
        size_t want = ((size_t)CP_CIRCUIT_MAX_BYTES + 1U) - total;
        size_t got = 0U;
        if (cp_platform_file_read(file, inspect->input + total, want,
                                  &got) != CP_FILE_OK) {
            status = READ_FAILED;
            break;
        }
        if (got == 0U) {
            break;
        }
        total += got;
        if (total > (size_t)CP_CIRCUIT_MAX_BYTES) {
            status = READ_LIMIT;
            break;
        }
    }
    *length = total;
    return status;
}

static bool read_and_import(CpCircuitInspect *inspect, CpPlatformFile *file)
{
    size_t length = 0U;
    ReadOutcome status = read_circuit_file(inspect, file, &length);
    bool closed = cp_platform_file_close(file);
    /* The first failure wins: a later close failure does not hide the limit. */
    if (status == READ_LIMIT) {
        return inspect_fail(inspect, "limit_exceeded",
            "The Circuit JSON input file exceeds the documented 1 MiB budget.",
            RECOVERY_LIMIT);
    }
    if (status != READ_OK || !closed) {
        return inspect_fail(inspect, "unreadable_input",
            "The Circuit JSON input file cannot be read cleanly.", RECOVERY_FILE);
    }
    inspect->input[length] = '\0';
    return cp_circuit_import_json(inspect->input, length, &inspect->workspace,
                                  &inspect->graph, &inspect->error);
}

bool cp_circuit_inspect_text(const char *text, size_t len, // NOLINT(bugprone-easily-swappable-parameters)
                             CpCircuitInspect *inspect)
{
    if (inspect == NULL) {
        return false;
    }
    cp_circuit_inspect_init(inspect);
    return cp_circuit_import_json(text, len, &inspect->workspace,
                                  &inspect->graph, &inspect->error);
}

static bool check_request_path(CpCircuitInspect *inspect,
                               const CpCircuitInspectRequest *request)
{
    if (!cp_platform_path_ok(request->path)) {
        return inspect_fail(inspect, "invalid_path",
            "The Circuit JSON input path is not a printable local path.",
            RECOVERY_PATH);
    }
    CpFileKind kind = cp_platform_path_kind(request->path);
    if (kind == CP_FS_NONE) {
        return inspect_fail(inspect, "missing_input",
            "The Circuit JSON input file is missing.", RECOVERY_FILE);
    }
    if (kind != CP_FS_FILE) {
        return inspect_fail(inspect, "unreadable_input",
            "The Circuit JSON input is not a regular file.", RECOVERY_FILE);
    }
    return true;
}

static bool check_root_escape(CpCircuitInspect *inspect, const char *root,
                              const char *path)
{
    if (root == NULL) {
        return true;
    }
    PathOutcome outcome = path_in_root(root, path);
    if (outcome == PATH_OK) {
        return true;
    }
    if (outcome == PATH_ESCAPE) {
        return inspect_fail(inspect, "path_escape",
            "The Circuit JSON input resolves outside the allowed root directory.",
            RECOVERY_ROOT);
    }
    return inspect_fail(inspect, "unreadable_input",
        "The Circuit JSON input path cannot be resolved.", RECOVERY_FILE);
}

bool cp_circuit_inspect_file(const CpCircuitInspectRequest *request,
                             CpCircuitInspect *inspect)
{
    if (inspect == NULL) {
        return false;
    }
    cp_circuit_inspect_init(inspect);
    if (request == NULL || request->path == NULL) {
        return inspect_fail(inspect, "invalid_argument",
            "Circuit inspection requires a request with an input path.",
            RECOVERY_PATH);
    }
    char canonical_root[CP_PATH_CAP] = {0};
    if (!root_is_valid(request->root, canonical_root)) {
        return inspect_fail(inspect, "invalid_path",
            "The allowed root is not a readable directory.", RECOVERY_ROOT);
    }
    const char *open_root = request->root == NULL ? NULL : canonical_root;
    if (!check_request_path(inspect, request)
        || !check_root_escape(inspect, open_root, request->path)) {
        return false;
    }
    CpPlatformFile file;
    CpFileResult opened = cp_platform_file_open(&file, open_root, request->path);
    if (opened == CP_FILE_MISSING) {
        return inspect_fail(inspect, "missing_input",
            "The Circuit JSON input file is missing.", RECOVERY_FILE);
    }
    if (opened != CP_FILE_OK) {
        return inspect_fail(inspect, "unreadable_input",
            "The Circuit JSON input file cannot be opened.", RECOVERY_FILE);
    }
    return read_and_import(inspect, &file);
}
