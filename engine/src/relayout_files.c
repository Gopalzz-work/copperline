#include "library_guard.h"
#include "relayout.h"
#include "roundtrip.h"
#include "text.h"

/* The copy of the project. All files are written to a private directory next to
 * the destination, read back and compared. Only then the directory gets its
 * final name, in one step and never over an existing one. */

typedef struct {
    CpRelayout *run;
    char parent_path[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    char stage_name[CP_NAME_CAP];
    char stage_path[CP_PATH_CAP];
    CpDirRef parent;
    CpDirRef stage;
    CpDirIdentity owned;
} Stage;

static bool io_error(CpRelayout *run, const char *reason, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *message)
{
    CpSchemError *error = &run->error;
    if (error->error.status == CP_STATUS_OK) {
        CpText text;
        cp_error_set(&error->error, CP_STATUS_INTERNAL, "internal", reason,
            message,
            "Check the free space and the permissions of the parent directory. The source project is unchanged.");
        cp_text_init(&text, error->subject, sizeof error->subject);
        cp_text_add(&text, subject);
    }
    return false;
}

static bool tree_limit(CpRelayout *run, const char *subject)
{
    return cp_move_refuse(&run->error, "limit_exceeded", subject,
        "The project directory exceeds a documented budget for files, directories or bytes.");
}

/* Destination */

static bool names_ok(Stage *s, const char *output)
{
    CpText stage;
    CpText full;
    char parent[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    cp_text_init(&stage, s->stage_name, sizeof s->stage_name);
    cp_text_init(&full, path, sizeof path);
    cp_text_add(&full, cp_platform_is_absolute(output) ? "" : "./");
    cp_text_add(&full, output);
    if (full.failed || !cp_platform_path_ok(output)
        || !cp_path_split_parent(parent, s->base, path)
        || !cp_platform_canonical(s->parent_path, parent)) {
        return cp_move_refuse(&s->run->error, "invalid_destination", output,
            "The output must be a new directory name in an existing directory.");
    }
    cp_text_add(&stage, s->base);
    cp_text_add(&stage, ".copperline-stage");
    if (stage.failed
        || !cp_path_join(s->run->destination, s->parent_path, s->base)
        || !cp_path_join(s->stage_path, s->parent_path, s->stage_name)) {
        return cp_move_refuse(&s->run->error, "limit_exceeded", output,
                              "The output path is too long.");
    }
    return true;
}

static bool destination_ok(const Stage *s)
{
    CpSchemError *error = &s->run->error;
    if (cp_platform_entry_kind(s->run->destination) != CP_ENTRY_NONE) {
        return cp_move_refuse(error, "destination_exists", s->base,
            "The output directory already exists. Copperline never replaces it.");
    }
    if (cp_platform_entry_kind(s->stage_path) != CP_ENTRY_NONE) {
        return cp_move_refuse(error, "staging_exists", s->stage_name,
            "A staging directory of an earlier run exists. Remove it after you check who owns it.");
    }
    if (cp_guard_is_inside(s->run->context->root_dir, s->parent_path)) {
        return cp_move_refuse(error, "invalid_destination", s->base,
            "The output must be outside the source project.");
    }
    return true;
}

bool cp_relayout_destination(const char *output, CpRelayout *run)
{
    if (output == NULL || run == NULL) {
        return false;
    }
    Stage s;
    cp_zero_bytes(&s, sizeof s);
    s.run = run;
    return (bool)(names_ok(&s, output) && destination_ok(&s));
}

/* Files of the source */

static bool add_folder(CpRelayout *run, const char *path, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t parent)
{
    CpRelayoutTree *t = &run->tree;
    const unsigned depth =
        name[0] == '\0' ? 0U : t->folders[parent].depth + 1U;
    if (t->folder_count >= (size_t)CP_MAX_PROJECT_DIRS
        || depth > (unsigned)CP_MAX_TREE_DEPTH) {
        return tree_limit(run, path);
    }
    CpRelayoutFolder *f = &t->folders[t->folder_count];
    f->parent = parent;
    f->depth = depth;
    t->folder_count++;
    return (bool)((cp_copy(f->path, sizeof f->path, path)
                   && cp_copy(f->name, sizeof f->name, name))
                  || tree_limit(run, path));
}

static bool add_file(CpRelayout *run, const char *path, const char *full, // NOLINT(bugprone-easily-swappable-parameters)
                     size_t folder)
{
    /* This is in the longest call paths. The engine has one thread. */
    static CpError limit; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    CpRelayoutTree *t = &run->tree;
    unsigned long long size = 0U;
    if (!cp_platform_file_size(full, &size)) {
        return cp_move_refuse(&run->error, "unreadable_project", path,
                              "A file of the project cannot be read.");
    }
    if (t->file_count >= (size_t)CP_MAX_TREE_FILES) {
        return tree_limit(run, path);
    }
    if (!cp_project_copy_permits(path, size, t->bytes + size, &limit)) {
        return cp_move_refuse(&run->error, "limit_exceeded", path, limit.message);
    }
    CpRelayoutFile *f = &t->files[t->file_count];
    f->folder = folder;
    t->bytes += size;
    t->file_count++;
    return (bool)((cp_copy(f->path, sizeof f->path, path)
                   && cp_path_basename(f->name, path) == CP_PATH_NAME_OK)
                  || tree_limit(run, path));
}

static bool add_entry(CpRelayout *run, size_t folder, const char *name)
{
    const char *above = run->tree.folders[folder].path;
    char path[CP_RELAYOUT_REL_CAP];
    char full[CP_PATH_CAP];
    if (!cp_copy(path, sizeof path, above)
        || !cp_append(path, sizeof path, above[0] == '\0' ? "" : "/")
        || !cp_append(path, sizeof path, name)
        || !cp_path_join(full, run->context->root_dir, path)) {
        return tree_limit(run, name);
    }
    const CpEntryKind kind = cp_platform_entry_kind(full);
    if (kind == CP_ENTRY_DIR) {
        return add_folder(run, path, name, folder);
    }
    if (kind == CP_ENTRY_FILE) {
        return add_file(run, path, full, folder);
    }
    return cp_move_refuse(&run->error, "path_escape", path,
        "An entry of the project is a link or a special file.");
}

/* The list is sorted, so the order of the copy is always the same. */
static bool scan_folder(CpRelayout *run, size_t index)
{
    /* Too large for the stack. This function does not call itself. */
    static char names[CP_MAX_SCAN_ENTRIES][CP_NAME_CAP];
    char path[CP_PATH_CAP];
    size_t count = 0U;
    const char *folder = run->tree.folders[index].path;
    const bool named = folder[0] == '\0'
        ? cp_copy(path, sizeof path, run->context->root_dir)
        : cp_path_join(path, run->context->root_dir, folder);
    if (!named
        || cp_platform_list_names(path, names, (size_t)CP_MAX_SCAN_ENTRIES,
                                  &count) != CP_SCAN_OK) {
        return tree_limit(run, folder);
    }
    cp_name_sort(names, count);
    for (size_t i = 0U; i < count; ++i) {
        if (!add_entry(run, index, names[i])) {
            return false;
        }
    }
    return true;
}

static bool scan_tree(CpRelayout *run)
{
    bool good = add_folder(run, "", "", 0U);
    for (size_t i = 0U; i < run->tree.folder_count && good; ++i) {
        good = scan_folder(run, i);
    }
    return good;
}

/* Stage */

static bool open_stage(Stage *s, const char *output)
{
    cp_platform_dir_init(&s->parent);
    cp_platform_dir_init(&s->stage);
    if (!names_ok(s, output) || !destination_ok(s)) {
        return false;
    }
#ifdef COPPERLINE_TEST_FAULTS
    cp_test_stage_env_swap(s->parent_path, "COPPERLINE_TEST_PARENT_SWAP");
#endif
    if (!cp_platform_dir_open(&s->parent, s->parent_path)) {
        return io_error(s->run, "write_failed", s->base,
                        "The parent directory cannot be opened.");
    }
    if (!cp_guard_opened(&s->parent)) {
        (void)cp_platform_dir_close(&s->parent);
        return io_error(s->run, "write_failed", s->base,
                        "The parent directory changed after the check of the destination.");
    }
    if (cp_platform_stage_create(&s->parent, s->stage_name, s->stage_path,
                                 &s->stage, &s->owned) != CP_DIR_OK) {
        (void)cp_platform_dir_close(&s->stage);
        (void)cp_platform_dir_close(&s->parent);
        return io_error(s->run, "write_failed", s->stage_name,
                        "The staging directory cannot be created.");
    }
    return true;
}

typedef bool (*UseFolder)(Stage *s, const CpDirRef *folder, size_t index);

/* Open the staged directory of this folder from the stage down, one level at a
 * time and without a link, and call use with it. */
static bool in_folder(Stage *s, size_t folder, size_t index, UseFolder use) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRelayoutTree *t = &s->run->tree;
    size_t chain[CP_MAX_TREE_DEPTH + 1];
    size_t depth = 0U;
    for (size_t at = folder; at != 0U && depth <= (size_t)CP_MAX_TREE_DEPTH;
         at = t->folders[at].parent) {
        chain[depth] = at;
        depth++;
    }
    CpDirRef open[2];
    cp_platform_dir_init(&open[0]);
    cp_platform_dir_init(&open[1]);
    const CpDirRef *at = &s->stage;
    bool good = true;
    for (size_t i = depth; i > 0U && good; --i) {
        CpDirRef *next = &open[i % 2U];
        good = (bool)(cp_platform_dir_close(next)
            && cp_platform_dir_open_at(at, t->folders[chain[i - 1U]].name,
                                       next));
        at = next;
    }
    good = (bool)(good && use(s, at, index));
    const bool first = cp_platform_dir_close(&open[0]);
    const bool second = cp_platform_dir_close(&open[1]);
    return (bool)(first && second && good);
}

static bool make_folder(Stage *s, const CpDirRef *folder, size_t index)
{
    return (bool)(cp_platform_dir_make_at(folder,
        s->run->tree.folders[index].name) == CP_DIR_OK);
}

static bool put_file(void *context, const char *data, size_t length)
{
    return (bool)(length == 0U
                  || cp_platform_file_write(context, data, length)
                      == CP_FILE_OK);
}

static bool is_sheet(const CpRelayout *run, size_t index)
{
    return (bool)(run->tree.files[index].folder == 0U
                  && cp_text_is(run->tree.files[index].name, run->sheet));
}

static bool load_source(CpRelayout *run, size_t index, size_t *length)
{
    char path[CP_PATH_CAP];
    return (bool)((cp_path_join(path, run->context->root_dir,
                                run->tree.files[index].path)
                   && cp_project_read_bounded(run->context->root_dir, path,
                          run->project.text, (size_t)CP_MAX_TREE_FILE_BYTES,
                          length) == CP_READ_OK)
                  || cp_move_refuse(&run->error, "unreadable_project",
                         run->tree.files[index].path,
                         "A file of the project cannot be read."));
}

/* The source sheet is in the buffer of the context. The other files go through
 * the text of the reader. */
static bool store_file(Stage *s, const CpDirRef *folder, size_t index)
{
    CpRelayout *run = s->run;
    CpPlatformFile file = {-1, NULL, false, {0}};
    size_t length = 0U;
    const bool sheet = is_sheet(run, index);
    if ((!sheet && !load_source(run, index, &length))
        || cp_platform_file_create_at(&file, folder,
                                      run->tree.files[index].name)
            != CP_FILE_OK) {
        return false;
    }
    const bool wrote = sheet
        ? cp_relayout_splice(&run->map, run->context->sheet_buffer,
                             run->source_length, put_file, &file)
        : put_file(&file, run->project.text, length);
    return (bool)(cp_platform_file_close(&file) && wrote);
}

static bool fill_stage(Stage *s)
{
    CpRelayout *run = s->run;
    CpRelayoutTree *t = &run->tree;
    for (size_t i = 1U; i < t->folder_count; ++i) {
        if (!in_folder(s, t->folders[i].parent, i, make_folder)) {
            return io_error(run, "write_failed", t->folders[i].path,
                            "A directory of the copy cannot be written.");
        }
    }
    for (size_t i = 0U; i < t->file_count; ++i) {
        if (!in_folder(s, t->files[i].folder, i, store_file)) {
            return io_error(run, "write_failed", t->files[i].path,
                            "A file of the copy cannot be written.");
        }
    }
    run->counts.files = t->file_count;
    return true;
}

/* Comparison */

/* Compare the pieces with an open file. */
typedef struct {
    CpPlatformFile file;
    char block[4096];
    bool same;
} Reader;

static bool same_bytes(const char *left, const char *right, size_t length) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (i < length && left[i] == right[i]) {
        i++;
    }
    return (bool)(i == length);
}

static bool match_piece(void *context, const char *data, size_t length)
{
    Reader *r = context;
    size_t at = 0U;
    while (at < length && r->same) {
        const size_t left = length - at;
        const size_t want = left < sizeof r->block ? left : sizeof r->block;
        size_t got = 0U;
        r->same = (bool)(cp_platform_file_read(&r->file, r->block, want, &got)
                             == CP_FILE_OK
                         && got > 0U && same_bytes(r->block, &data[at], got));
        at += got;
    }
    return r->same;
}

/* Read the source again, so a change during the copy is also a difference. */
static bool match_file(Stage *s, const CpDirRef *folder, size_t index)
{
    CpRelayout *run = s->run;
    Reader r;
    cp_zero_bytes(&r, sizeof r);
    r.file.fd = -1;
    r.same = true;
    size_t length = 0U;
    size_t rest = 0U;
    if (!load_source(run, index, &length)
        || cp_platform_file_open_at(&r.file, folder,
                                    run->tree.files[index].name)
            != CP_FILE_OK) {
        return false;
    }
    bool good = true;
    if (is_sheet(run, index)) {
        good = (bool)(length == run->source_length
            && same_bytes(run->project.text, run->context->sheet_buffer,
                          length)
            && cp_relayout_splice(&run->map, run->project.text, length,
                                  match_piece, &r));
    } else {
        good = match_piece(&r, run->project.text, length);
    }
    good = (bool)(good && cp_platform_file_read(&r.file, r.block,
                              sizeof r.block, &rest) == CP_FILE_OK
                  && rest == 0U);
    return (bool)(cp_platform_file_close(&r.file) && good);
}

static bool read_staged(void *context, const char *name, char *text, size_t cap,
                        size_t *length)
{
    const Stage *s = context;
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, s->stage_path, name)
                  && cp_project_read_bounded(s->stage_path, path, text,
                                             cap - 1U, length) == CP_READ_OK);
}

/* The electrical reader comes first. The comparison of the bytes uses its text
 * buffer. */
static bool compare(Stage *s)
{
    CpRelayout *run = s->run;
    const CpReadSource source = {read_staged, s};
    if (!cp_relayout_read(run, &source, &run->after)
        || !cp_relayout_compare(run)) {
        return false;
    }
    for (size_t i = 0U; i < run->tree.file_count; ++i) {
        if (!in_folder(s, run->tree.files[i].folder, i, match_file)) {
            return io_error(run, "readback_mismatch", run->tree.files[i].path,
                "A file of the copy differs from the source, or the source changed.");
        }
    }
    return true;
}

/* Publication */

static bool drop_stage(Stage *s)
{
    const bool removed = cp_platform_remove_owned_at(&s->parent, s->stage_name,
        s->stage_path, &s->stage, &s->owned);
    bool closed = cp_platform_dir_close(&s->stage);
    closed = (bool)(cp_platform_dir_close(&s->parent) && closed);
    if (!removed || !closed) {
        cp_error_set(&s->run->error.error, CP_STATUS_INTERNAL, "internal",
            "cleanup_failed",
            "The staging directory cannot be removed after a failure.",
            "Remove the staging directory after you check who owns it. The source project is unchanged.");
    }
    return false;
}

bool cp_relayout_publish(const char *output, CpRelayout *run)
{
    if (output == NULL || run == NULL || !scan_tree(run)) {
        return false;
    }
    Stage s;
    cp_zero_bytes(&s, sizeof s);
    s.run = run;
    if (!open_stage(&s, output)) {
        return false;
    }
    if (!fill_stage(&s) || !compare(&s)) {
        return drop_stage(&s);
    }
    if (!cp_platform_publish(&s.parent, s.stage_name, &s.stage, &s.owned,
                             s.base)) {
        (void)io_error(run, "publish_failed", s.base,
                       "The complete project cannot get its final name.");
        return drop_stage(&s);
    }
    run->published = true;
    bool closed = cp_platform_dir_close(&s.stage);
    closed = (bool)(cp_platform_dir_close(&s.parent) && closed);
    return (bool)(closed || io_error(run, "write_failed", s.base,
        "A directory cannot be closed after publication."));
}
