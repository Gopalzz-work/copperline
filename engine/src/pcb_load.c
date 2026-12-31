#include "inspect.h"
#include "pcb.h"
#include "platform/platform.h"
#include "text.h"

/* Read the model, the process profile and the rail model. Each path of the
 * model stays inside its directory. */

bool cp_pcb_refuse(CpPcbRun *run, const char *reason, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *message)
{
    if (run->error.status == CP_STATUS_OK) {
        CpText text;
        cp_error_set(&run->error, CP_STATUS_INPUT, "invalid_input", reason,
                     message, "Correct the input and do the operation again.");
        cp_text_init(&text, run->path, sizeof run->path);
        cp_text_add(&text, path);
    }
    return false;
}

static bool hash_text(const char *text, size_t length, char out[32])
{
    uint64_t hash = 14695981039346656037ULL;
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, length);
    return cp_hash_format(out, hash);
}

typedef struct {
    char base[CP_PATH_CAP]; /* The canonical directory of the model. */
    char full[CP_PATH_CAP];
    size_t length;
} Files;

static bool load_model(const char *path, CpPcbRun *run, Files *files)
{
    CpPlanError error;
    if (!cp_platform_canonical(files->full, path)
        || !cp_path_dirname(files->base, files->full)
        || cp_project_read_bounded(files->base, files->full, run->text,
               (size_t)CP_JSON_TREE_MAX_BYTES, &files->length) != CP_READ_OK) {
        return cp_pcb_refuse(run, "unreadable_input", "",
            "The constraint model cannot be read, or it is too large.");
    }
    if (!cp_pcb_model_load(run->text, files->length, &run->rail.work.tree,
                           &run->model, &error)) {
        return cp_pcb_refuse(run, error.reason, error.path,
            "The model does not agree with the schema copperline.constraint-model.v1.");
    }
    return hash_text(run->text, files->length, run->model_hash);
}

static bool load_profile(CpPcbRun *run, Files *files)
{
    CpPlanError error;
    (void)cp_copy(run->file, sizeof run->file, run->model.profile);
    if (!cp_path_join(files->full, files->base, run->model.profile)
        || cp_project_read_bounded(files->base, files->full, run->text,
               (size_t)CP_JSON_TREE_MAX_BYTES, &files->length) != CP_READ_OK) {
        return cp_pcb_refuse(run, "unreadable_input", "",
            "The process profile cannot be read inside the directory of the model, or it is too large.");
    }
    if (!cp_pcb_profile_load(run->text, files->length, &run->rail.work.tree,
                             &run->model, &error)) {
        return cp_pcb_refuse(run, error.reason, error.path,
            "The profile does not agree with the schema copperline.process-profile.v1.");
    }
    return hash_text(run->text, files->length, run->profile_hash);
}

/* A failed or incomplete rail check is not an error here. Each constraint
 * examines the results that it uses. */
static bool load_rails(CpPcbRun *run, Files *files)
{
    (void)cp_copy(run->file, sizeof run->file, run->model.rails);
    if (!cp_path_join(files->full, files->base, run->model.rails)) {
        return cp_pcb_refuse(run, "limit_exceeded", "", "The path is too long.");
    }
    CpStatus status =
        cp_rail_check_run(files->full, files->base, &run->rail);
    const CpRailError *error = &run->rail.error;
    if (status == CP_STATUS_OK || status == CP_STATUS_GATE) {
        return true;
    }
    if (error->file[0] != '\0') {
        (void)cp_copy(run->file, sizeof run->file, error->file);
    }
    return cp_pcb_refuse(run, error->error.reason, error->path,
                         error->error.message);
}

bool cp_pcb_load(const char *path, CpPcbRun *run)
{
    Files files;
    if (path == NULL || run == NULL) {
        return false;
    }
    cp_zero_bytes(&files, sizeof files);
    if (!load_model(path, run, &files) || !load_profile(run, &files)
        || !load_rails(run, &files)) {
        return false;
    }
    run->file[0] = '\0';
    return cp_pcb_bind(run);
}

static void start(const CpPcbRequest *request, CpPcbRun *run)
{
    cp_zero_bytes(&run->rail.error, sizeof run->rail.error);
    cp_zero_bytes(&run->check, sizeof run->check);
    cp_zero_bytes(&run->error, sizeof run->error);
    cp_zero_bytes(&run->project_error, sizeof run->project_error);
    cp_zero_bytes(run->files, sizeof run->files);
    run->file[0] = '\0';
    run->path[0] = '\0';
    run->model_hash[0] = '\0';
    run->profile_hash[0] = '\0';
    run->manifest_hash[0] = '\0';
    run->file_count = 0U;
    run->generate = (bool)(request->project != NULL);
}

static CpStatus generate(const CpPcbRequest *request, CpPcbRun *run)
{
    char root[CP_PATH_CAP] = {0};
    if (request->output == NULL
        || !cp_platform_canonical(root, request->project)) {
        (void)cp_pcb_refuse(run, "unreadable_input", "",
                            "The schematic project cannot be read.");
    } else if (cp_pcb_nets_find(root, run)) {
        (void)cp_pcb_publish(request, root, run);
    }
    return run->error.status;
}

CpStatus cp_pcb_run(const CpPcbRequest *request, CpPcbRun *run)
{
    if (request == NULL || run == NULL) {
        return CP_STATUS_INTERNAL;
    }
    start(request, run);
    if (!cp_pcb_load(request->model, run)) {
        return run->error.status == CP_STATUS_OK ? CP_STATUS_INTERNAL
                                                 : run->error.status;
    }
    cp_pcb_evaluate(run);
    if (run->check.overflow) {
        (void)cp_pcb_refuse(run, "limit_exceeded", "",
            "The model has more results than the documented limit.");
        return CP_STATUS_INPUT;
    }
    if (!run->check.ok) {
        return CP_STATUS_GATE;
    }
    return run->generate ? generate(request, run) : CP_STATUS_OK;
}
