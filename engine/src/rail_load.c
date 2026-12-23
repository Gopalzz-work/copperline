#include "platform/platform.h"
#include "rail.h"
#include "inspect.h"
#include "text.h"

/* Read the files that the rail model names. Each path stays inside the
 * directory of the model. */

typedef struct {
    const char *root;
    CpRailWork *work;
    CpRailFacts *facts;
    CpRailError *error;
} Loader;

static bool set_file(const Loader *l, const char *path)
{
    return cp_copy(l->error->file, sizeof l->error->file, path)
        ? true : cp_rail_refuse(l->error, "limit_exceeded", path,
                                "The path is too long.");
}

static bool add_file(const Loader *l, const char *role, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *text, size_t length)
{
    CpRailFacts *f = l->facts;
    uint64_t hash = 14695981039346656037ULL;
    if (f->file_count >= (size_t)CP_RAIL_MAX_FILES) {
        return cp_rail_refuse(l->error, "limit_exceeded", path,
                              "The check has too many files.");
    }
    CpRailFile *file = &f->files[f->file_count];
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, length);
    f->file_count++;
    return (bool)(cp_copy(file->role, sizeof file->role, role)
                  && cp_copy(file->path, sizeof file->path, path)
                  && cp_hash_format(file->hash, hash));
}

/* Read a file with a path that is relative to base. */
static bool read_file(const Loader *l, const char *role, const char *base, // NOLINT(bugprone-easily-swappable-parameters)
                      const char *path, size_t *length)
{
    char full[CP_PATH_CAP] = {0};
    size_t limit = cp_text_is(role, "circuit") ? (size_t)CP_CIRCUIT_MAX_BYTES
        : cp_text_is(role, "requirements") ? (size_t)CP_REQ_JSON_MAX_BYTES
                                           : (size_t)CP_JSON_TREE_MAX_BYTES;
    if (!set_file(l, path)) {
        return false;
    }
    if (!cp_path_join(full, base, path)
        || cp_project_read_bounded(l->root, full, l->work->text, limit, length)
            != CP_READ_OK) {
        return cp_rail_refuse(l->error, "unreadable_input", path,
            "The file cannot be read inside the directory of the rail model, or it is too large.");
    }
    return add_file(l, role, path, l->work->text, *length);
}

static bool load_model(const Loader *l, const char *text, size_t length)
{
    CpPlanError error;
    if (!cp_rail_model_load(text, length, &l->work->tree, &l->facts->model,
                            &error)) {
        return cp_rail_refuse(l->error, error.reason, error.path,
            "The model does not agree with the schema copperline.rail-model.v1.");
    }
    return add_file(l, "model", "", text, length);
}

/* The plan gives its paths relative to its own directory. */
static bool plan_directory(const Loader *l, char base[CP_PATH_CAP])
{
    char full[CP_PATH_CAP] = {0};
    return cp_path_join(full, l->root, l->facts->model.plan)
            && cp_path_dirname(base, full)
        ? true : cp_rail_refuse(l->error, "limit_exceeded",
                                l->facts->model.plan, "The path is too long.");
}

static bool load_plan(const Loader *l)
{
    CpPlanError error;
    size_t length = 0U;
    if (!read_file(l, "plan", l->root, l->facts->model.plan, &length)) {
        return false;
    }
    return cp_schem_plan_load(l->work->text, length, &l->work->tree,
                              &l->facts->plan, &error)
        ? true : cp_rail_refuse(l->error, error.reason, error.path,
            "The plan does not agree with the schema copperline.schematic-plan.v1.");
}

static bool load_circuit(const Loader *l, const char *base)
{
    size_t length = 0U;
    if (!read_file(l, "circuit", base, l->facts->plan.circuit, &length)) {
        return false;
    }
    cp_circuit_workspace_init(&l->work->circuit);
    cp_circuit_graph_init(&l->facts->graph);
    return cp_circuit_import_json(l->work->text, length, &l->work->circuit,
                                  &l->facts->graph, &l->error->error);
}

static bool load_requirements(const Loader *l)
{
    size_t length = 0U;
    if (!read_file(l, "requirements", l->root, l->facts->model.requirements,
                   &length)) {
        return false;
    }
    CpRequirementsLoadStatus status = cp_requirements_load_report(
        l->work->text, length, &l->facts->requirements, &l->work->report);
    return status == CP_REQ_LOAD_OK
        ? true : cp_rail_refuse(l->error,
            cp_requirements_load_status_name(status),
            l->work->report.count > 0U ? l->work->report.items[0].detail : "",
            "The requirements are not valid. Use the command copperline check requirements.");
}

static bool load_records(const Loader *l, const char *base)
{
    CpRailFacts *f = l->facts;
    for (size_t i = 0U; i < f->plan.part_count; ++i) {
        size_t length = 0U;
        CpPartLoadError error;
        if (!read_file(l, "part_record", base, f->plan.parts[i].record,
                       &length)) {
            return false;
        }
        if (cp_part_record_load(l->work->text, length, &l->work->tree,
                                &l->work->record, &l->work->issues, &error)
            != CP_PART_LOAD_OK) {
            return cp_rail_refuse(l->error, error.reason, error.path,
                "The part record does not agree with the schema copperline.part.v1.");
        }
        bool incomplete = (bool)(l->work->issues.count > 0U);
        if (!incomplete
            && !cp_rail_apply_pins(f, &l->work->record, i, l->error)) {
            return false;
        }
        cp_rail_apply_record(f, &l->work->record, incomplete, i);
    }
    return true;
}

bool cp_rail_load(const char *root, const char *text, size_t len,
                  CpRailWork *work, CpRailFacts *facts, CpRailError *error)
{
    if (root == NULL || text == NULL || work == NULL || facts == NULL
        || error == NULL) {
        return false;
    }
    char base[CP_PATH_CAP] = {0};
    const Loader loader = {root, work, facts, error};
    /* Each loader clears its own part of the facts. */
    cp_zero_bytes(facts->pins, sizeof facts->pins);
    cp_zero_bytes(facts->components, sizeof facts->components);
    facts->file_count = 0U;
    cp_zero_bytes(error, sizeof *error);
    if (!load_model(&loader, text, len) || !load_plan(&loader)
        || !plan_directory(&loader, base) || !load_circuit(&loader, base)
        || !load_requirements(&loader) || !set_file(&loader, "")
        || !cp_rail_bind(facts, error) || !load_records(&loader, base)) {
        return false;
    }
    cp_rail_bind_finish(facts);
    return true;
}

CpStatus cp_rail_check_run(const char *path, const char *root, CpRailRun *run)
{
    char full[CP_PATH_CAP] = {0};
    char base[CP_PATH_CAP] = {0};
    size_t length = 0U;
    if (path == NULL || run == NULL) {
        return CP_STATUS_INTERNAL;
    }
    cp_zero_bytes(&run->error, sizeof run->error);
    if (!cp_platform_canonical(full, path) || !cp_path_dirname(base, full)
        || cp_project_read_bounded(root != NULL ? root : base, full,
               run->work.text, (size_t)CP_JSON_TREE_MAX_BYTES, &length)
            != CP_READ_OK) {
        /* The path of the caller is not a part of the report: the command and
         * the server can have two spellings of one file. */
        (void)cp_rail_refuse(&run->error, "unreadable_input", "",
            "The rail model cannot be read, or it is too large.");
        return CP_STATUS_INPUT;
    }
    if (!cp_rail_load(base, run->work.text, length, &run->work, &run->facts,
                      &run->error)) {
        return run->error.error.status == CP_STATUS_OK
            ? CP_STATUS_INTERNAL : run->error.error.status;
    }
    cp_rail_evaluate(&run->facts, NULL, &run->check);
    if (run->check.overflow) {
        (void)cp_rail_refuse(&run->error, "limit_exceeded", "",
            "The check has more results than the documented limit.");
        return CP_STATUS_INPUT;
    }
    if (run->check.repeated[0] != '\0') {
        (void)cp_rail_refuse(&run->error, "duplicate_result",
            run->check.repeated,
            "Two results have the same identifier. Give each source and each load of a component its own id.");
        return CP_STATUS_INPUT;
    }
    return run->check.ok ? CP_STATUS_OK : CP_STATUS_GATE;
}
