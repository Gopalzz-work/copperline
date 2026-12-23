#include "inspect.h"
#include "system_operation.h"
#include "text.h"

/* Each input is one regular file inside the directory of the scenario. It is
 * read one time, so that its digest is that of the bytes that are used. */

typedef struct {
    const char *role;
    const char *name;
    char *text;
    size_t max;
    char *digest;
} InputFile;

static bool refuse_file(CpError *error, const InputFile *file,
                        CpReadStatus status)
{
    CpSystemRefusal refusal = {
        CP_STATUS_INPUT, "invalid_input", "unreadable_input",
        "Give a regular file inside the directory of the scenario, and run the command again.",
        {"The ", file->role, " file ", file->name,
         " cannot be read, or it is outside the directory of the scenario."}};
    if (status == CP_READ_MISSING) {
        refusal.reason = "missing_input";
        refusal.parts[4] = " does not exist.";
    } else if (status == CP_READ_LIMIT) {
        refusal.reason = "limit_exceeded";
        refusal.parts[4] = " is larger than the documented limit.";
    } else if (status == CP_READ_CLOSE) {
        refusal.status = CP_STATUS_INTERNAL;
        refusal.category = "internal";
        refusal.reason = "close_failed";
        refusal.parts[4] = " cannot be closed.";
    }
    return cp_system_refuse(error, &refusal);
}

static bool read_input(const char *root, const InputFile *file, size_t *length,
                       CpError *error)
{
    char path[CP_PATH_CAP];
    CpSimFile digest;
    if (!cp_path_join(path, root, file->name)) {
        return refuse_file(error, file, CP_READ_UNREADABLE);
    }
    const CpReadStatus status = cp_project_read_bounded(root, path, file->text,
                                                        file->max, length);
    if (status != CP_READ_OK) {
        return refuse_file(error, file, status);
    }
    cp_zero_bytes(&digest, sizeof digest);
    return (bool)((cp_sim_file_make(&digest, "input", "input", file->text,
                                    *length)
                   && cp_copy(file->digest, (size_t)CP_SYSTEM_DIGEST_CAP,
                              digest.hash))
                  || refuse_file(error, file, CP_READ_UNREADABLE));
}

/* A name without a directory is in the working directory. */
static bool locate(const char *scenario, CpSystemWork *work, CpError *error)
{
    char local[CP_PATH_CAP];
    char parent[CP_PATH_CAP];
    CpText text;
    bool good = cp_path_split_parent(parent, work->file, scenario);
    if (!good) {
        cp_text_init(&text, local, sizeof local);
        cp_text_add(&text, "./");
        cp_text_add(&text, scenario);
        good = (bool)(!text.failed
                      && cp_path_split_parent(parent, work->file, local));
    }
    if (good && cp_is_relative_name(work->file)
        && cp_platform_canonical(work->root, parent)) {
        return true;
    }
    const CpSystemRefusal refusal = {
        CP_STATUS_INPUT, "invalid_input", "missing_input",
        "Give the path of a scenario file, and run the command again.",
        {"The directory of the scenario does not exist, or the path is not valid."}};
    return cp_system_refuse(error, &refusal);
}

static bool load_scenario(CpSystemWork *work, CpError *error)
{
    size_t length = 0U;
    const InputFile file = {"scenario", work->file, work->text,
                            (size_t)CP_SYSTEM_MAX_BYTES, work->digest};
    return (bool)(read_input(work->root, &file, &length, error)
        && cp_system_scenario_load(work->text, length, &work->tree,
                                   &work->scenario, error));
}

static bool load_circuit(CpSystemWork *work, CpError *error)
{
    size_t length = 0U;
    const InputFile file = {"circuit", work->scenario.circuit, work->text,
                            (size_t)CP_CIRCUIT_MAX_BYTES,
                            work->current.circuit};
    if (!read_input(work->root, &file, &length, error)) {
        return false;
    }
    if (!cp_circuit_inspect_text(work->text, length, &work->circuit)) {
        *error = work->circuit.error;
        return false;
    }
    return true;
}

static bool load_requirements(CpSystemWork *work, CpError *error)
{
    size_t length = 0U;
    const InputFile file = {"requirements", work->scenario.requirements,
                            work->text, (size_t)CP_REQ_JSON_MAX_BYTES,
                            work->current.requirements};
    if (!read_input(work->root, &file, &length, error)) {
        return false;
    }
    const CpRequirementsLoadStatus status =
        cp_requirements_load(work->text, length, &work->requirements);
    if (status == CP_REQ_LOAD_OK) {
        return true;
    }
    const CpSystemRefusal refusal = {
        CP_STATUS_INPUT, status == CP_REQ_LOAD_MISSING_INFORMATION
            ? "missing_information" : "invalid_input",
        cp_requirements_load_status_name(status),
        "Run copperline check requirements for the details, and correct the file.",
        {"The requirements file ", file.name, " is not valid: ",
         cp_requirements_load_status_name(status), "."}};
    return cp_system_refuse(error, &refusal);
}

static bool load_model(CpSystemWork *work, CpError *error)
{
    const InputFile file = {"model", work->scenario.model_file, work->model,
                            (size_t)CP_SYSTEM_MODEL_MAX_BYTES,
                            work->current.model};
    return read_input(work->root, &file, &work->model_length, error);
}

/* The model is checked after the binding, so an old review is told first. */
bool cp_system_inputs(const char *scenario, CpSystemWork *work, CpError *error)
{
    if (scenario == NULL || work == NULL || error == NULL) {
        return false;
    }
    if (!locate(scenario, work, error) || !load_scenario(work, error)
        || !load_circuit(work, error) || !load_requirements(work, error)
        || !load_model(work, error)) {
        return false;
    }
    const CpSystemBindInput input = {&work->scenario, &work->circuit.graph,
                                     &work->requirements, &work->current};
    return (bool)(cp_system_bind(&input, &work->binding, error)
        && cp_system_source_check(work->model, work->model_length, error));
}
