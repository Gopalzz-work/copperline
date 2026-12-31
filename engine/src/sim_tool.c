#include "sim_tool.h"
#include "inspect.h"
#include "library_guard.h"
#include "text.h"

/* cp_platform_env_get of Windows refuses a buffer of more than 65535 bytes. */
enum { STAGE_TRIES = 32, PATH_CAP = 65535 };

static const char trouble[] =
    "Check the space and the permissions of the directory, and run the command again.";

static bool io_error(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal", reason, message,
                     trouble);
    }
    return false;
}

static bool input_error(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
            "Give the name of a new directory outside the project, in a directory that exists.");
    }
    return false;
}

/* Stage */

static bool stage_name(CpSimStage *stage, unsigned number)
{
    uint64_t now = 0U;
    CpText text;
    cp_text_init(&text, stage->name, sizeof stage->name);
    cp_text_add(&text, "copperline-simulation-");
    if (cp_platform_clock_ms(&now)) {
        cp_text_uint(&text, (unsigned long long)now);
    }
    cp_text_char(&text, '-');
    cp_text_uint(&text, number);
    return (bool)(!text.failed && cp_path_join(stage->path, stage->parent_path,
                                               stage->name));
}

static bool make_stage(CpSimStage *stage)
{
    for (unsigned i = 0U; i < (unsigned)STAGE_TRIES; ++i) {
        if (!stage_name(stage, i)) {
            return false;
        }
        const CpDirResult made = cp_platform_stage_create(&stage->parent,
            stage->name, stage->path, &stage->root, &stage->owned);
        if (made != CP_DIR_EXISTS) {
            return (bool)(made == CP_DIR_OK);
        }
    }
    return false;
}

static bool open_stage(CpSimStage *stage, CpError *error)
{
    if (!cp_platform_dir_open(&stage->parent, stage->parent_path)) {
        return io_error(error, "write_failed",
                        "The parent of the new directory cannot be opened.");
    }
    if (!make_stage(stage)) {
        (void)cp_platform_dir_close(&stage->root);
        (void)cp_platform_dir_close(&stage->parent);
        return io_error(error, "write_failed",
                        "A private directory cannot be made.");
    }
    stage->open = true;
    return true;
}

static void start_stage(CpSimStage *stage)
{
    cp_zero_bytes(stage, sizeof *stage);
    cp_platform_dir_init(&stage->parent);
    cp_platform_dir_init(&stage->root);
}

bool cp_sim_temporary_ok(const CpToolchain *tools, CpError *error)
{
    char path[CP_PATH_CAP];
    if (!cp_platform_temp_directory(path)
        || !cp_guard_in_known_libraries(tools, path)) {
        return true;
    }
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input",
        "invalid_destination",
        "The directory for temporary files must be outside the installed KiCad libraries.",
        "Set TMPDIR, TMP and TEMP to a directory outside the KiCad libraries.");
    return false;
}

bool cp_sim_stage_private(CpSimStage *stage, const CpToolchain *tools,
                          CpError *error)
{
    if (stage == NULL || error == NULL) {
        return false;
    }
    start_stage(stage);
    if (!cp_platform_temp_directory(stage->parent_path)) {
        return io_error(error, "write_failed",
                        "The directory for temporary files is not available.");
    }
    return (bool)(cp_sim_temporary_ok(tools, error)
                  && open_stage(stage, error));
}

/* A name without a directory is in the working directory. */
static bool split_output(const char *output, char parent[CP_PATH_CAP],
                         char name[CP_NAME_CAP])
{
    char local[CP_PATH_CAP];
    CpText text;
    if (cp_path_split_parent(parent, name, output)) {
        return true;
    }
    cp_text_init(&text, local, sizeof local);
    cp_text_add(&text, "./");
    cp_text_add(&text, output);
    return (bool)(!text.failed && cp_path_split_parent(parent, name, local));
}

bool cp_sim_stage_output(CpSimStage *stage, const char *output, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *protected_root, const CpToolchain *tools,
                         CpError *error)
{
    char parent[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    if (stage == NULL || output == NULL || error == NULL) {
        return false;
    }
    start_stage(stage);
    if (!split_output(output, parent, stage->final_name)
        || !cp_is_relative_name(stage->final_name)
        || !cp_platform_canonical(stage->parent_path, parent)
        || !cp_path_join(path, stage->parent_path, stage->final_name)) {
        return input_error(error, "invalid_destination",
            "The parent of the output directory does not exist, or the path is not valid.");
    }
    if (cp_platform_entry_kind(path) != CP_ENTRY_NONE) {
        return input_error(error, "destination_exists",
            "The output directory already exists. Copperline never replaces it.");
    }
    if (protected_root != NULL
        && cp_platform_is_within(protected_root, stage->parent_path)) {
        return input_error(error, "invalid_destination",
                           "The output directory must be outside the project.");
    }
    if (cp_guard_in_known_libraries(tools, stage->parent_path)) {
        return input_error(error, "invalid_destination",
            "The output directory must be outside the installed KiCad libraries.");
    }
    return open_stage(stage, error);
}

bool cp_sim_stage_path(const CpSimStage *stage, const char *name,
                       char out[CP_PATH_CAP], CpError *error)
{
    return (bool)((stage->open && cp_is_relative_name(name)
                   && cp_path_join(out, stage->path, name))
                  || io_error(error, "write_failed",
                              "The path of a file is not valid."));
}

bool cp_sim_stage_store(CpSimStage *stage, const char *name, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t length, CpError *error)
{
    static const char message[] = "A file cannot be written.";
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (!stage->open || !cp_is_relative_name(name)
        || cp_platform_file_create_at(&file, &stage->root, name)
            != CP_FILE_OK) {
        return io_error(error, "write_failed", message);
    }
    const CpFileResult wrote = cp_platform_file_write(&file, text, length);
    return (bool)((cp_platform_file_close(&file) && wrote == CP_FILE_OK)
                  || io_error(error, "write_failed", message));
}

CpSimRead cp_sim_stage_read(const CpSimStage *stage, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                            char *text, size_t cap, size_t *length)
{
    char path[CP_PATH_CAP];
    text[0] = '\0';
    *length = 0U;
    if (!stage->open || cap < 2U || !cp_path_join(path, stage->path, name)) {
        return CP_SIM_READ_FAILED;
    }
    const CpEntryKind kind = cp_platform_entry_kind_at(&stage->root, name);
    if (kind != CP_ENTRY_FILE) {
        return kind == CP_ENTRY_NONE ? CP_SIM_READ_MISSING : CP_SIM_READ_FAILED;
    }
    const CpReadStatus status = cp_project_read_bounded(stage->path, path, text,
                                                        cap - 1U, length);
    if (status == CP_READ_OK) {
        text[*length] = '\0';
        return CP_SIM_READ_OK;
    }
    return status == CP_READ_LIMIT ? CP_SIM_READ_LIMIT : CP_SIM_READ_FAILED;
}

bool cp_sim_file_make(CpSimFile *file, const char *role, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *text, size_t length)
{
    uint64_t hash = 14695981039346656037ULL;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, length);
    return (bool)(cp_copy(file->role, sizeof file->role, role)
                  && cp_copy(file->name, sizeof file->name, name)
                  && cp_hash_format(file->hash, hash));
}

static bool close_refs(CpSimStage *stage)
{
    bool good = cp_platform_dir_close(&stage->root);
    good = (bool)(cp_platform_dir_close(&stage->parent) && good);
    stage->open = false;
    return good;
}

bool cp_sim_stage_publish(CpSimStage *stage, CpError *error)
{
    if (stage == NULL || error == NULL || !stage->open
        || stage->final_name[0] == '\0') {
        return false;
    }
    if (!cp_platform_publish(&stage->parent, stage->name, &stage->root,
                             &stage->owned, stage->final_name)) {
        return io_error(error, "publish_failed",
                        "The output directory cannot get its final name.");
    }
    /* The evidence is complete and has its name. An error here would tell the
     * caller that it does not exist. */
    (void)close_refs(stage);
    return true;
}

bool cp_sim_stage_close(CpSimStage *stage, CpError *error)
{
    if (stage == NULL || error == NULL || !stage->open) {
        return true;
    }
    const bool removed = cp_platform_remove_owned_at(&stage->parent, stage->name,
        stage->path, &stage->root, &stage->owned);
    const bool good = (bool)(close_refs(stage) && removed);
    if (!good && error->status == CP_STATUS_OK) {
        cp_error_cleanup(error, "internal",
            "A private directory cannot be removed.", stage->path, "");
    } else if (!removed) {
        cp_error_add_directory(error, stage->path);
    }
    return good;
}

/* Environment */

void cp_sim_env_init(CpSimEnv *env)
{
    env->count = 0U;
}

bool cp_sim_env_set(CpSimEnv *env, const char *name, const char *value, // NOLINT(bugprone-easily-swappable-parameters)
                    CpError *error)
{
    static const char message[] =
        "The environment of the simulator cannot be set.";
    const size_t i = env->count;
    if (i >= (size_t)CP_SIM_MAX_ENV
        || !cp_copy(env->names[i], sizeof env->names[i], name)) {
        return io_error(error, "environment_failed", message);
    }
    const CpEnvResult old = cp_platform_env_get(name, env->values[i],
                                                sizeof env->values[i]);
    if (old == CP_ENV_OVER_LIMIT) {
        return io_error(error, "environment_failed", message);
    }
    env->present[i] = (bool)(old == CP_ENV_OK);
    env->count++;
    return (bool)(cp_platform_env_set(name, value)
                  || io_error(error, "environment_failed", message));
}

/* The last change first, so that a variable that was set two times gets its
 * first value. */
bool cp_sim_env_restore(CpSimEnv *env, CpError *error)
{
    bool good = true;
    for (size_t i = env->count; i > 0U; --i) {
        good = (bool)(cp_platform_env_set(env->names[i - 1U],
                          env->present[i - 1U] ? env->values[i - 1U] : NULL)
                      && good);
    }
    env->count = 0U;
    return (bool)(good || io_error(error, "environment_failed",
                                   "The environment cannot be restored."));
}

/* Program */

static bool tool_error(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    if (error->status == CP_STATUS_OK) {
        cp_error_set(error, CP_STATUS_ENV, "environment", reason, message,
            "Install the simulator, or set the variable that names its program to an absolute path.");
    }
    return false;
}

static bool read_timeout(CpSimTool *tool, CpError *error)
{
    char text[CP_NAME_CAP];
    unsigned value = 0U;
    size_t i = 0U;
    const CpEnvResult found = cp_platform_env_get("COPPERLINE_SIM_TIMEOUT_MS",
                                                  text, sizeof text);
    tool->timeout_ms = (unsigned)CP_SIM_DEFAULT_TIMEOUT_MS;
    if (found == CP_ENV_ABSENT) {
        return true;
    }
    while (found == CP_ENV_OK && i < 6U && text[i] >= '0' && text[i] <= '9') {
        value = value * 10U + (unsigned)(text[i] - '0');
        i++;
    }
    if (found != CP_ENV_OK || i == 0U || text[i] != '\0'
        || value < (unsigned)CP_MIN_TIMEOUT_MS
        || value > (unsigned)CP_MAX_TIMEOUT_MS) {
        return tool_error(error, "invalid_timeout",
            "COPPERLINE_SIM_TIMEOUT_MS must be a whole number from 100 to 60000.");
    }
    tool->timeout_ms = value;
    return true;
}

static bool take_program(CpSimTool *tool, const char *path)
{
    return (bool)(cp_platform_is_absolute(path)
                  && cp_platform_path_kind(path) == CP_FS_FILE
                  && cp_platform_canonical(tool->path, path)
                  && cp_platform_path_ok(tool->path));
}

/* Windows has drive letters, and a program has a suffix there. */
static bool is_windows(void)
{
    return cp_platform_is_absolute("C:\\");
}

static bool take_directory(CpSimTool *tool, const char *directory, // NOLINT(bugprone-easily-swappable-parameters)
                           const char *program)
{
    char name[CP_NAME_CAP];
    char path[CP_PATH_CAP];
    return (bool)(cp_platform_is_absolute(directory)
                  && cp_copy(name, sizeof name, program)
                  && (!is_windows() || cp_append(name, sizeof name, ".exe"))
                  && cp_path_join(path, directory, name)
                  && take_program(tool, path));
}

static bool search_path(CpSimTool *tool, const char *program)
{
    static char list[PATH_CAP]; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    char directory[CP_PATH_CAP];
    const char end = is_windows() ? ';' : ':';
    size_t used = 0U;
    if (cp_platform_env_get("PATH", list, sizeof list) != CP_ENV_OK) {
        return false;
    }
    for (size_t i = 0U; i < sizeof list; ++i) {
        const char c = list[i];
        if (c != end && c != '\0') {
            directory[used] = c;
            used += used + 1U < sizeof directory ? 1U : 0U;
            continue;
        }
        directory[used] = '\0';
        if (used > 0U && take_directory(tool, directory, program)) {
            return true;
        }
        if (c == '\0') {
            return false;
        }
        used = 0U;
    }
    return false;
}

bool cp_sim_tool_find(CpSimTool *tool, const char *variable, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *program, CpError *error)
{
    char path[CP_PATH_CAP];
    if (tool == NULL || error == NULL) {
        return false;
    }
    cp_zero_bytes(tool, sizeof *tool);
    if (!read_timeout(tool, error)) {
        return false;
    }
    const CpEnvResult stated = cp_platform_env_get(variable, path, sizeof path);
    if (stated != CP_ENV_ABSENT) {
        return (bool)((stated == CP_ENV_OK && take_program(tool, path))
                      || tool_error(error, "invalid_simulator",
                          "The variable for the simulator does not name a program with an absolute path."));
    }
    return (bool)(search_path(tool, program)
                  || tool_error(error, "missing_simulator",
                                "The simulator is not installed."));
}

/* A test of the program can make the total time shorter, never longer. */
static uint64_t total_time(void)
{
    uint64_t total = (uint64_t)CP_SIM_TOTAL_MS;
#ifdef COPPERLINE_TEST_FAULTS
    char text[CP_NAME_CAP] = {0};
    uint64_t value = 0U;
    size_t i = 0U;
    if (cp_platform_env_get("COPPERLINE_TEST_SIM_TOTAL_MS", text, sizeof text)
        != CP_ENV_OK) {
        return total;
    }
    while (i < 6U && text[i] >= '0' && text[i] <= '9') {
        value = value * 10U + (uint64_t)(text[i] - '0');
        i++;
    }
    if (i > 0U && text[i] == '\0' && value < total) {
        total = value;
    }
#endif
    return total;
}

/* The time limit of the next run in milliseconds, or 0 if the time of all runs
 * is used. A clock that fails must not remove the limit. */
static unsigned next_timeout(CpSimTool *tool)
{
    const uint64_t total = total_time();
    uint64_t now = 0U;
    if (!cp_platform_clock_ms(&now)) {
        return 0U;
    }
    if (tool->started == 0U) {
        tool->started = now;
    }
    if (now < tool->started || now - tool->started >= total) {
        return 0U;
    }
    const unsigned left = (unsigned)(total - (now - tool->started));
    if (left < (unsigned)CP_MIN_TIMEOUT_MS) {
        return 0U;
    }
    return left < tool->timeout_ms ? left : tool->timeout_ms;
}

bool cp_sim_tool_expired(CpSimTool *tool)
{
    return next_timeout(tool) == 0U;
}

CpSpawnResult cp_sim_tool_run(CpSimTool *tool, const char *const *argv,
                              const char *protected_root)
{
    tool->print[0] = '\0';
    tool->print_length = 0U;
    tool->exit_code = 0;
    const unsigned timeout_ms = next_timeout(tool);
    if (timeout_ms == 0U) {
        return CP_SPAWN_TIMEOUT;
    }
    return cp_platform_spawn_capture(argv, timeout_ms, protected_root,
        NULL, tool->print, sizeof tool->print, &tool->print_length,
        &tool->exit_code);
}
