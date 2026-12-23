#include "library_guard.h"
#include "review_html.h"
#include "text.h"

/* The files of the package. All files go to a private directory next to the
 * destination. Only a complete package gets the final name, in one step and
 * never over an existing directory. */

enum { BLOCK = 65536 };

typedef struct {
    CpReview *review;
    char parent_path[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    char stage_name[CP_NAME_CAP];
    char stage_path[CP_PATH_CAP];
    CpDirRef parent;
    CpDirRef stage;
    CpDirRef drawings;
    CpDirRef sheets;
    CpDirIdentity owned;
} Package;

/* The content of one file. instance is the sheet for a page or a drawing. */
typedef bool (*WriteContent)(Package *p, size_t instance, CpSink *sink);

static bool io_error(CpReview *r, const char *reason, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *message)
{
    if (r->error.status == CP_STATUS_OK) {
        CpText text;
        cp_error_set(&r->error, CP_STATUS_INTERNAL, "internal", reason,
            message,
            "Check the free space and the permissions of the parent directory. The project is unchanged.");
        cp_text_init(&text, r->subject, sizeof r->subject);
        cp_text_add(&text, subject);
    }
    return false;
}

/* Destination */

static bool names_ok(Package *p)
{
    CpReview *r = p->review;
    CpText stage;
    CpText full;
    char parent[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    cp_text_init(&stage, p->stage_name, sizeof p->stage_name);
    cp_text_init(&full, path, sizeof path);
    cp_text_add(&full, cp_platform_is_absolute(r->output) ? "" : "./");
    cp_text_add(&full, r->output);
    if (full.failed || !cp_platform_path_ok(r->output)
        || !cp_path_split_parent(parent, p->base, path)
        || !cp_platform_canonical(p->parent_path, parent)) {
        return cp_review_refuse(r, "invalid_destination", r->output,
            "The output must be a new directory name in an existing directory.");
    }
    cp_text_add(&stage, p->base);
    cp_text_add(&stage, ".copperline-stage");
    if (stage.failed
        || !cp_path_join(r->destination, p->parent_path, p->base)
        || !cp_path_join(p->stage_path, p->parent_path, p->stage_name)) {
        return cp_review_refuse(r, "limit_exceeded", r->output,
                                "The output path is too long.");
    }
    return true;
}

static bool destination_ok(const Package *p)
{
    CpReview *r = p->review;
    if (cp_platform_entry_kind(r->destination) != CP_ENTRY_NONE) {
        return cp_review_refuse(r, "destination_exists", p->base,
            "The output directory already exists. Copperline never replaces it.");
    }
    if (cp_platform_entry_kind(p->stage_path) != CP_ENTRY_NONE) {
        return cp_review_refuse(r, "staging_exists", p->stage_name,
            "A staging directory of an earlier run exists. Remove it after you check who owns it.");
    }
    if (cp_guard_is_inside(r->root_dir, p->parent_path)) {
        return cp_review_refuse(r, "invalid_destination", p->base,
            "The output must be outside the project.");
    }
    return true;
}

bool cp_review_destination(CpReview *review)
{
    Package p;
    cp_zero_bytes(&p, sizeof p);
    p.review = review;
    return (bool)(names_ok(&p) && destination_ok(&p));
}

/* Files */

static bool put_block(void *context, const char *data, size_t length)
{
    return (bool)(cp_platform_file_write(context, data, length)
                  == CP_FILE_OK);
}

static bool write_file(Package *p, const CpDirRef *folder, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t instance, WriteContent content)
{
    /* Too large for the stack. This function does not call itself. */
    static char block[BLOCK];
    CpPlatformFile file = {-1, NULL, false, {0}};
    CpSink sink;
    if (cp_platform_file_create_at(&file, folder, name) != CP_FILE_OK) {
        return io_error(p->review, "write_failed", name,
                        "A file of the package cannot be made.");
    }
    cp_sink_blocks(&sink, block, sizeof block, put_block, &file);
    bool good = content(p, instance, &sink);
    good = (bool)(cp_sink_flush(&sink) && good);
    good = (bool)(cp_platform_file_close(&file) && good);
    return (bool)(good || io_error(p->review, "write_failed", name,
                                   "A file of the package cannot be written."));
}

static bool write_index(Package *p, size_t instance, CpSink *sink)
{
    (void)instance;
    cp_review_index_page(p->review, sink);
    return true;
}

static bool write_page(Package *p, size_t instance, CpSink *sink)
{
    cp_review_sheet_page(p->review, instance, sink);
    return true;
}

static bool write_report(Package *p, size_t instance, CpSink *sink)
{
    (void)instance;
    return cp_review_report_write(p->review, sink, true);
}

/* The drawing must be the one that the review checked. */
static bool write_drawing(Package *p, size_t instance, CpSink *sink)
{
    CpReview *r = p->review;
    size_t length = 0U;
    if (!cp_review_read_drawing(r, instance, &length)) {
        return false;
    }
    cp_review_drawing(r, instance, r->check.text, length, sink);
    return true;
}

static bool write_sheet(Package *p, size_t instance)
{
    char name[CP_HTML_NAME_CAP];
    char file[CP_HTML_NAME_CAP + 8];
    cp_html_sheet_name(instance, name);
    if (!cp_copy(file, sizeof file, name)
        || !cp_append(file, sizeof file, ".html")
        || !write_file(p, &p->sheets, file, instance, write_page)) {
        return false;
    }
    if (!p->review->instances[instance].drawn) {
        return true;
    }
    return (bool)(cp_copy(file, sizeof file, name)
                  && cp_append(file, sizeof file, ".svg")
                  && write_file(p, &p->drawings, file, instance,
                                write_drawing));
}

static bool make_folder(Package *p, const char *name, CpDirRef *folder)
{
    return (bool)((cp_platform_dir_make_at(&p->stage, name) == CP_DIR_OK
                   && cp_platform_dir_open_at(&p->stage, name, folder))
                  || io_error(p->review, "write_failed", name,
                         "A directory of the package cannot be made."));
}

static bool fill_stage(Package *p)
{
    if (!make_folder(p, "drawings", &p->drawings)
        || !make_folder(p, "sheets", &p->sheets)) {
        return false;
    }
    for (size_t i = 0U; i < p->review->instance_count; ++i) {
        if (!write_sheet(p, i)) {
            return false;
        }
    }
    return (bool)(write_file(p, &p->stage, "index.html", 0U, write_index)
                  && write_file(p, &p->stage, "review.json", 0U,
                                write_report));
}

/* Publication */

static bool open_stage(Package *p)
{
    CpReview *r = p->review;
    if (!names_ok(p) || !destination_ok(p)) {
        return false;
    }
#ifdef COPPERLINE_TEST_FAULTS
    cp_test_stage_env_swap(p->parent_path, "COPPERLINE_TEST_PARENT_SWAP");
#endif
    if (!cp_platform_dir_open(&p->parent, p->parent_path)
        || !cp_guard_opened(&p->parent)) {
        return io_error(r, "write_failed", p->base,
            "The parent directory cannot be opened, or it changed after the check of the destination.");
    }
    return (bool)(cp_platform_stage_create(&p->parent, p->stage_name,
                      p->stage_path, &p->stage, &p->owned) == CP_DIR_OK
                  || io_error(r, "write_failed", p->stage_name,
                         "The staging directory cannot be created."));
}

static bool close_folders(Package *p)
{
    const bool drawings = cp_platform_dir_close(&p->drawings);
    const bool sheets = cp_platform_dir_close(&p->sheets);
    return (bool)(drawings && sheets);
}

static bool close_stage(Package *p)
{
    const bool stage = cp_platform_dir_close(&p->stage);
    const bool parent = cp_platform_dir_close(&p->parent);
    return (bool)(stage && parent);
}

static void drop_stage(Package *p)
{
    if (!cp_platform_remove_owned_at(&p->parent, p->stage_name,
                                     p->stage_path, &p->stage, &p->owned)) {
        cp_error_set(&p->review->error, CP_STATUS_INTERNAL, "internal",
            "cleanup_failed",
            "The staging directory cannot be removed after a failure.",
            "Remove the staging directory after you check who owns it. The project is unchanged.");
    }
}

bool cp_review_publish(CpReview *review)
{
    Package p;
    cp_zero_bytes(&p, sizeof p);
    p.review = review;
    cp_platform_dir_init(&p.parent);
    cp_platform_dir_init(&p.stage);
    cp_platform_dir_init(&p.drawings);
    cp_platform_dir_init(&p.sheets);
    if (!open_stage(&p)) {
        (void)close_stage(&p);
        return false;
    }
    bool good = fill_stage(&p);
    good = (bool)(close_folders(&p) && good);
    if (good && !cp_platform_publish(&p.parent, p.stage_name, &p.stage,
                                     &p.owned, p.base)) {
        good = io_error(review, "publish_failed", p.base,
                        "The complete package cannot get its final name.");
    }
    if (!good) {
        drop_stage(&p);
    }
    review->published = good;
    return (bool)((close_stage(&p) && good)
                  || io_error(review, "write_failed", p.base,
                         "A directory cannot be closed."));
}

/* A copy of one sheet for KiCad */

/* Make each directory of a sheet file below the copy. */
static bool make_folders(const char *root, const char *name) // NOLINT(bugprone-easily-swappable-parameters)
{
    char folder[CP_PATH_CAP];
    for (size_t i = 0U; name[i] != '\0'; ++i) {
        char part[CP_SHEET_FILE_CAP];
        if (name[i] != '/') {
            continue;
        }
        for (size_t k = 0U; k < i; ++k) {
            part[k] = name[k];
        }
        part[i] = '\0';
        if (!cp_path_join(folder, root, part)
            || cp_platform_mkdir(folder) == CP_DIR_ERROR) {
            return false;
        }
    }
    return true;
}

bool cp_review_copy_sheet(CpReview *review, size_t file)
{
    const char *root = review->check.sides[0].directory;
    const char *name = review->files[file].name;
    char path[CP_PATH_CAP];
    CpPlatformFile out = {-1, NULL, false, {0}};
    if (!cp_review_load(review, file) || !make_folders(root, name)
        || !cp_path_join(path, root, name)
        || cp_platform_file_create(&out, root, path) != CP_FILE_OK) {
        return false;
    }
    const CpFileResult wrote = cp_platform_file_write(&out,
        review->context->sheet_buffer, review->files[file].length);
    return (bool)(cp_platform_file_close(&out) && wrote == CP_FILE_OK);
}
