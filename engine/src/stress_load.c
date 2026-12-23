#include "inspect.h"
#include "platform/platform.h"
#include "stress.h"
#include "text.h"

/* Read the stress model, do the rail check that it names, and read the ratings
 * of the part records. Each path stays inside the directory of the model. */

static bool refuse_file(CpStressRun *run, const char *reason, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *message)
{
    (void)cp_copy(run->error.file, sizeof run->error.file, path);
    return cp_rail_refuse(&run->error, reason, path, message);
}

static bool load_rails(const char *root, CpStressRun *run)
{
    char path[CP_PATH_CAP] = {0};
    if (!cp_path_join(path, root, run->facts.model.rails)) {
        return refuse_file(run, "limit_exceeded", run->facts.model.rails,
                           "The path is too long.");
    }
    (void)cp_rail_check_run(path, root, &run->rails);
    if (run->rails.error.error.status != CP_STATUS_OK) {
        run->error = run->rails.error;
        if (run->error.file[0] == '\0') {
            (void)cp_copy(run->error.file, sizeof run->error.file,
                          run->facts.model.rails);
        }
        return false;
    }
    return true;
}

/* The hash of a part record that the rail check read. */
static const char *known_hash(const CpRailFacts *f, const char *path)
{
    for (size_t i = 0U; i < f->file_count; ++i) {
        if (cp_text_is(f->files[i].role, "part_record")
            && cp_text_is(f->files[i].path, path)) {
            return f->files[i].hash;
        }
    }
    return "";
}

/* The paths of the plan are relative to the plan. */
static bool plan_directory(const char *root, CpStressRun *run, // NOLINT(bugprone-easily-swappable-parameters)
                           char out[CP_PATH_CAP])
{
    char rails[CP_PATH_CAP] = {0};
    char base[CP_PATH_CAP] = {0};
    char plan[CP_PATH_CAP] = {0};
    return cp_path_join(rails, root, run->facts.model.rails)
            && cp_path_dirname(base, rails)
            && cp_path_join(plan, base, run->rails.facts.model.plan)
            && cp_path_dirname(out, plan)
        ? true : refuse_file(run, "limit_exceeded",
                             run->rails.facts.model.plan,
                             "The path is too long.");
}

static bool load_record(const char *root, const char *base, CpStressRun *run, // NOLINT(bugprone-easily-swappable-parameters)
                        size_t part)
{
    CpRailWork *w = &run->rails.work;
    const char *record = run->rails.facts.plan.parts[part].record;
    char path[CP_PATH_CAP] = {0};
    char hash[32] = {0};
    uint64_t value = 14695981039346656037ULL;
    size_t length = 0U;
    CpPartLoadError error;
    if (!cp_path_join(path, base, record)
        || cp_project_read_bounded(root, path, w->text,
               (size_t)CP_JSON_TREE_MAX_BYTES, &length) != CP_READ_OK) {
        return refuse_file(run, "unreadable_input", record,
                           "The part record cannot be read.");
    }
    cp_hash_fnv1a_update(&value, (const unsigned char *)w->text, length);
    if (!cp_hash_format(hash, value)
        || !cp_text_is(hash, known_hash(&run->rails.facts, record))) {
        return refuse_file(run, "input_changed", record,
                           "The part record changed during the check.");
    }
    if (cp_part_record_load(w->text, length, &w->tree, &w->record, &w->issues,
                            &error) != CP_PART_LOAD_OK) {
        return refuse_file(run, error.reason, record,
            "The part record does not agree with the schema copperline.part.v1.");
    }
    cp_stress_apply_record(&run->rails.facts, &run->facts, &w->record, part);
    return true;
}

bool cp_stress_load(const char *root, const char *text, size_t len,
                    CpStressRun *run)
{
    CpPlanError error;
    char base[CP_PATH_CAP] = {0};
    uint64_t hash = 14695981039346656037ULL;
    if (root == NULL || text == NULL || run == NULL) {
        return false;
    }
    cp_zero_bytes(&run->error, sizeof run->error);
    cp_hash_fnv1a_update(&hash, (const unsigned char *)text, len);
    if (!cp_hash_format(run->facts.hash, hash)) {
        return false;
    }
    if (!cp_stress_model_load(text, len, &run->rails.work.tree,
                              &run->facts.model, &error)) {
        return cp_rail_refuse(&run->error, error.reason, error.path,
            "The model does not agree with the schema copperline.stress-model.v1.");
    }
    if (!load_rails(root, run)
        || !cp_stress_bind(&run->rails.facts, &run->facts, &run->error)
        || !plan_directory(root, run, base)) {
        return false;
    }
    for (size_t i = 0U; i < run->rails.facts.plan.part_count; ++i) {
        if (!load_record(root, base, run, i)) {
            return false;
        }
    }
    cp_stress_bind_finish(&run->rails.facts, &run->facts);
    return true;
}

CpStatus cp_stress_check_run(const char *path, const char *root,
                             CpStressRun *run)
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
               run->rails.work.text, (size_t)CP_JSON_TREE_MAX_BYTES, &length)
            != CP_READ_OK) {
        /* The report does not repeat the path of the caller, like the rail
         * check. */
        (void)cp_rail_refuse(&run->error, "unreadable_input", "",
            "The stress model cannot be read, or it is too large.");
        return CP_STATUS_INPUT;
    }
    if (!cp_stress_load(base, run->rails.work.text, length, run)) {
        return run->error.error.status == CP_STATUS_OK
            ? CP_STATUS_INTERNAL : run->error.error.status;
    }
    cp_stress_evaluate(run);
    if (run->check.overflow) {
        (void)cp_rail_refuse(&run->error, "limit_exceeded", "",
            "The check has more results than the documented limit.");
        return CP_STATUS_INPUT;
    }
    if (run->check.repeated[0] != '\0') {
        (void)cp_rail_refuse(&run->error, "duplicate_result",
            run->check.repeated,
            "Two results have this identifier, so a reader cannot separate them. Give the declarations other identifiers.");
        return CP_STATUS_INPUT;
    }
    return run->check.ok ? CP_STATUS_OK : CP_STATUS_GATE;
}
