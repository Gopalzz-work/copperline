#include "output_stage.h"
#include "library_guard.h"
#include "preview_files.h"
#include "project_files.h"
#include "sha256.h"
#include "text.h"

#define STAGE_SUFFIX ".copperline-stage"

static bool refuse(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Name a new directory in an existing directory with --output, and run the command again.");
    return false;
}

static bool io_error(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_set(error, CP_STATUS_INTERNAL, "internal", reason, message,
        "Check the free space and the permissions of the parent directory. No input was changed.");
    return false;
}

static bool find_names(CpOutputStage *s, const char *output)
{
    char parent[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    CpText full;
    CpText name;
    cp_text_init(&full, path, sizeof path);
    cp_text_add(&full, cp_platform_is_absolute(output) ? "" : "./");
    cp_text_add(&full, output);
    if (full.failed || !cp_platform_path_ok(output)
        || !cp_path_split_parent(parent, s->base, path)
        || !cp_is_relative_name(s->base)
        || !cp_platform_canonical(s->parent_path, parent)) {
        return false;
    }
    cp_text_init(&name, s->name, sizeof s->name);
    cp_text_add(&name, s->base);
    cp_text_add(&name, STAGE_SUFFIX);
    return (bool)(!name.failed
                  && cp_path_join(s->path, s->parent_path, s->name));
}

static bool place_ok(const CpOutputStage *s, const char *protected_root,
                     CpError *error)
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, s->parent_path, s->base)) {
        return refuse(error, "invalid_destination",
                      "The output path is too long.");
    }
    if (cp_platform_entry_kind(path) != CP_ENTRY_NONE) {
        return refuse(error, "destination_exists",
            "The output directory already exists. Copperline never replaces it.");
    }
    if (cp_platform_entry_kind(s->path) != CP_ENTRY_NONE) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "staging_exists",
            "An earlier run was interrupted before the output was complete. Its directory '<output>" STAGE_SUFFIX "' is not a result.",
            "Remove this directory after you check that no other run uses it, and run the command again.");
        return false;
    }
    return (bool)(!cp_guard_is_inside(protected_root, s->parent_path)
        || refuse(error, "invalid_destination",
                  "The output directory must be outside the directory that the command reads."));
}

bool cp_output_open(CpOutputStage *stage, const char *output, // NOLINT(bugprone-easily-swappable-parameters)
                    const char *protected_root, CpError *error)
{
    if (stage == NULL || output == NULL || protected_root == NULL
        || error == NULL) {
        return false;
    }
    cp_zero_bytes(stage, sizeof *stage);
    cp_platform_dir_init(&stage->parent);
    cp_platform_dir_init(&stage->root);
    if (!find_names(stage, output)) {
        return refuse(error, "invalid_destination",
            "The output must name a new directory in an existing directory.");
    }
    if (!place_ok(stage, protected_root, error)) {
        return false;
    }
    if (!cp_platform_dir_open(&stage->parent, stage->parent_path)) {
        return io_error(error, "write_failed",
                        "The parent of the output directory cannot be opened.");
    }
    if (cp_platform_stage_create(&stage->parent, stage->name, stage->path,
                                 &stage->root, &stage->owned) != CP_DIR_OK) {
        (void)cp_platform_dir_close(&stage->root);
        (void)cp_platform_dir_close(&stage->parent);
        return io_error(error, "write_failed",
                        "The staging directory cannot be made.");
    }
    stage->open = true;
    return true;
}

bool cp_output_put(const CpOutputStage *stage, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *text, size_t length, CpError *error)
{
    char path[CP_PATH_CAP];
    char wanted[CP_SHA256_CAP];
    char found[CP_SHA256_CAP];
    CpSha256 hash;
    if (stage == NULL || !stage->open || name == NULL || text == NULL
        || error == NULL) {
        return false;
    }
    if (!cp_path_join(path, stage->path, name)
        || cp_platform_entry_kind(path) != CP_ENTRY_NONE
        || !cp_preview_put(stage->path, name, text, length, error)) {
        return io_error(error, "write_failed",
                        "A file of the output cannot be written.");
    }
    cp_sha256_init(&hash);
    cp_sha256_update(&hash, text, length);
    cp_sha256_final(&hash, wanted);
    return (bool)((cp_project_file_hash(stage->path, path, found)
                   && cp_text_is(found, wanted))
                  || io_error(error, "readback_mismatch",
                              "A file differs after it was written."));
}

static bool close_refs(CpOutputStage *stage)
{
    bool good = cp_platform_dir_close(&stage->root);
    good = (bool)(cp_platform_dir_close(&stage->parent) && good);
    stage->open = false;
    return good;
}

bool cp_output_publish(CpOutputStage *stage, CpError *error)
{
    if (stage == NULL || !stage->open || error == NULL) {
        return false;
    }
    if (!cp_platform_publish(&stage->parent, stage->name, &stage->root,
                             &stage->owned, stage->base)) {
        return io_error(error, "publish_failed",
                        "The complete output cannot get its final name.");
    }
    /* The output is complete and has its name. An error here would tell the
     * caller that it does not exist. */
    (void)close_refs(stage);
    return true;
}

bool cp_output_close(CpOutputStage *stage, CpError *error)
{
    if (stage == NULL || !stage->open || error == NULL) {
        return true;
    }
    bool good = cp_platform_remove_owned_at(&stage->parent, stage->name,
        stage->path, &stage->root, &stage->owned);
    good = (bool)(close_refs(stage) && good);
    if (!good) {
        cp_error_set(error, CP_STATUS_INTERNAL, "internal", "cleanup_failed",
            "The staging directory cannot be removed after a failure.",
            "Remove the directory '<output>" STAGE_SUFFIX "' after you check who owns it.");
    }
    return good;
}
