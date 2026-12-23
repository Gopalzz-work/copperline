#include <string.h>
#include "library_guard.h"
#include "platform/platform.h"
#include "schem_run.h"
#include "schem_symbol.h"
#include "schem_write.h"
#include "text.h"

/* The files of the project. All files are written to a private directory next
 * to the destination, read back and compared. Only then the directory gets its
 * final name, in one step and never over an existing one. */

typedef struct {
    CpSchemRun *run;
    char parent_path[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    char stage_name[CP_NAME_CAP];
    char stage_path[CP_PATH_CAP];
    CpDirRef parent;
    CpDirRef stage;
    CpDirIdentity owned;
} Stage;

static const char *const drawing_directory = "copperline-review";

static bool io_error(CpSchemRun *run, const char *reason, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *message)
{
    CpSchemError *error = &run->error;
    if (error->error.status == CP_STATUS_OK) {
        cp_error_set(&error->error, CP_STATUS_INTERNAL, "internal", reason,
            message,
            "Check the free space and the permissions of the parent directory. The earlier revision is unchanged.");
        CpText text;
        cp_text_init(&text, error->subject, sizeof error->subject);
        cp_text_add(&text, subject);
    }
    return false;
}

/* Destination */

static bool names_ok(Stage *s, const char *output)
{
    CpText stage;
    cp_text_init(&stage, s->stage_name, sizeof s->stage_name);
    char parent[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    CpText full;
    cp_text_init(&full, path, sizeof path);
    cp_text_add(&full, cp_platform_is_absolute(output) ? "" : "./");
    cp_text_add(&full, output);
    if (full.failed || !cp_platform_path_ok(output)
        || !cp_path_split_parent(parent, s->base, path)
        || !cp_platform_canonical(s->parent_path, parent)) {
        return cp_schem_refuse(&s->run->error, "invalid_destination", output,
            "The output must name a new directory in an existing directory.");
    }
    cp_text_add(&stage, s->base);
    cp_text_add(&stage, ".copperline-stage");
    if (stage.failed
        || !cp_path_join(s->run->destination, s->parent_path, s->base)
        || !cp_path_join(s->stage_path, s->parent_path, s->stage_name)) {
        return cp_schem_limit(&s->run->error, output);
    }
    return true;
}

static bool destination_ok(const Stage *s)
{
    CpSchemRun *run = s->run;
    const char *out = run->destination;
    if (cp_platform_entry_kind(out) != CP_ENTRY_NONE) {
        return cp_schem_refuse(&run->error, "destination_exists", s->base,
            "The output directory already exists. Copperline never replaces it.");
    }
    if (cp_platform_entry_kind(s->stage_path) != CP_ENTRY_NONE) {
        return cp_schem_refuse(&run->error, "staging_exists", s->stage_name,
            "A staging directory of an earlier run exists. Remove it after you check who owns it.");
    }
    if (cp_guard_is_inside(run->previous, s->parent_path)
        || cp_guard_in_libraries(&run->check.toolchain, s->parent_path)) {
        return cp_schem_refuse(&run->error, "invalid_destination", s->base,
            "The output must be outside the previous revision and outside the KiCad libraries. A library directory or table that cannot be read gives the same result.");
    }
    return true;
}

bool cp_schem_destination_check(const CpSchemRequest *request, CpSchemRun *run)
{
    if (request == NULL || run == NULL) {
        return false;
    }
    Stage s;
    cp_zero_bytes(&s, sizeof s);
    s.run = run;
    return (bool)(names_ok(&s, request->output) && destination_ok(&s));
}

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

/* Files */

static bool store_file(const CpDirRef *folder, const char *name, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *text, size_t length)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (cp_platform_file_create_at(&file, folder, name) != CP_FILE_OK) {
        return false;
    }
    CpFileResult wrote = cp_platform_file_write(&file, text, length);
    return (bool)(cp_platform_file_close(&file) && wrote == CP_FILE_OK);
}

static bool write_file(Stage *s, const char *name, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t length)
{
    CpSchemRun *run = s->run;
    if (run->file_count >= (size_t)CP_SCHEM_MAX_FILES) {
        return cp_schem_limit(&run->error, name);
    }
    if (!store_file(&s->stage, name, text, length)) {
        return io_error(run, "write_failed", name,
                        "A file of the project cannot be written.");
    }
    CpSchemFile *item = &run->files[run->file_count];
    (void)cp_copy(item->name, sizeof item->name, name);
    cp_symbol_hash(text, length, item->hash);
    run->file_count++;
    return true;
}

static bool load_file(const CpDirRef *folder, const char *name, char *text, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t cap, size_t *length)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (cp_platform_file_open_at(&file, folder, name) != CP_FILE_OK) {
        return false;
    }
    size_t total = 0U;
    bool good = true;
    for (size_t step = 0U; step <= cap && good; ++step) {
        size_t got = 0U;
        good = (bool)(total < cap && cp_platform_file_read(&file, &text[total],
                                         cap - total, &got) == CP_FILE_OK);
        total += got;
        if (got == 0U) {
            break;
        }
    }
    text[total < cap ? total : cap - 1U] = '\0';
    *length = total;
    return (bool)(cp_platform_file_close(&file) && good);
}

static bool read_staged(void *context, const char *name, char *text, size_t cap,
                        size_t *length)
{
    const Stage *s = context;
    return load_file(&s->stage, name, text, cap, length);
}

static bool write_sheets(Stage *s)
{
    CpSchemRun *run = s->run;
    for (size_t i = 0U; i < run->design.sheet_count; ++i) {
        CpText out;
        cp_text_init(&out, run->work.text, (size_t)CP_READ_FILE_BYTES);
        if (!cp_layout_sheet(&run->design, i, &run->layout, &run->error)
            || !cp_write_sheet(&run->design, i, &run->layout, &out,
                               &run->error)
            || !write_file(s, run->design.sheets[i].file, out.data, out.len)) {
            return false;
        }
    }
    return true;
}

typedef bool (*WriteText)(const CpSchemRun *run, CpText *out);

static bool project_text(const CpSchemRun *run, CpText *out)
{
    return cp_write_project(&run->design, out);
}

static bool table_text(const CpSchemRun *run, CpText *out)
{
    (void)run;
    return cp_write_table(out);
}

static bool toolchain_text(const CpSchemRun *run, CpText *out)
{
    return cp_write_toolchain(&run->toolchain, out);
}

static bool write_small(Stage *s, const char *name, WriteText write)
{
    /* A local buffer would need half of the stack budget. */
    char *buffer = s->run->work.text;
    CpText out;
    cp_text_init(&out, buffer, CP_MAX_PROFILE_BYTES);
    return (bool)((write(s->run, &out) || cp_schem_limit(&s->run->error, name))
                  && write_file(s, name, buffer, out.len));
}

static bool write_library(Stage *s)
{
    CpSchemRun *run = s->run;
    size_t length = 0U;
    if (!run->local_library) {
        return true;
    }
    return (bool)((cp_symbol_write_library(&run->design, &run->work, &length)
                   || cp_schem_limit(&run->error, cp_symbol_local_file()))
                  && write_file(s, cp_symbol_local_file(), run->work.text,
                                length)
                  && (cp_symbol_write_generated(&run->design, &run->work,
                                                &length)
                      || cp_schem_limit(&run->error,
                                        cp_symbol_generated_file()))
                  && write_file(s, cp_symbol_generated_file(), run->work.text,
                                length)
                  && write_small(s, "sym-lib-table", table_text));
}

static bool write_project(Stage *s)
{
    char name[CP_NAME_CAP];
    CpText text;
    cp_text_init(&text, name, sizeof name);
    cp_text_add(&text, s->run->design.project);
    cp_text_add(&text, ".kicad_pro");
    return (bool)(!text.failed && write_small(s, name, project_text)
                  && write_sheets(s) && write_library(s)
                  && write_small(s, "copperline-toolchain.json",
                                 toolchain_text));
}

/* Comparison */

static bool same_bytes(const char *left, const char *right, size_t length) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (i < length && left[i] == right[i]) {
        i++;
    }
    return (bool)(i == length);
}

static bool same_library(Stage *s)
{
    CpSchemRun *run = s->run;
    size_t length = 0U;
    size_t expected = 0U;
    if (!run->local_library) {
        return true;
    }
    if (!read_staged(s, cp_symbol_local_file(), run->readback.text,
                     (size_t)CP_READ_FILE_BYTES, &length)
        || !cp_symbol_write_library(&run->design, &run->work, &expected)
        || length != expected
        || !same_bytes(run->readback.text, run->work.text, length)) {
        return io_error(run, "readback_mismatch", cp_symbol_local_file(),
                        "The project library differs after it was written.");
    }
    return true;
}

/* The definition in the sheets is equal to the one in memory. Compare it also
 * with the files: the installed library, or the staged project library. */
static bool same_source(Stage *s, size_t index)
{
    CpSchemRun *run = s->run;
    const CpSchemPart *part = &run->design.parts[index];
    size_t length = 0U;
    char hash[32] = {0};
    if (part->origin == CP_ORIGIN_STOCK) {
        if (!cp_symbol_read_installed(part->library_id,
                                      run->toolchain.library_root, &run->work,
                                      &length)) {
            return cp_schem_refuse(&run->error, "symbol_not_available",
                part->library_id, "The installed symbol library cannot be read.");
        }
        cp_symbol_hash(run->work.text, length, hash);
        if (!cp_text_is(hash, part->library_hash)) {
            return cp_schem_refuse(&run->error, "symbol_changed",
                part->library_id,
                "The installed library changed during the operation.");
        }
    } else if (!read_staged(s, cp_symbol_local_file(), run->work.text,
                            (size_t)CP_READ_FILE_BYTES, &length)) {
        return io_error(run, "readback_mismatch", cp_symbol_local_file(),
                        "The project library cannot be read again.");
    }
    return (bool)(cp_symbol_match_library(&run->design, index, length,
                                          &run->work)
                  || io_error(run, "readback_mismatch", part->library_id,
                         "The definition in the sheets differs from the library."));
}

static bool same_sources(Stage *s)
{
    size_t count = s->run->design.part_count
        + (s->run->plan.power_flag_count > 0U ? 1U : 0U);
    for (size_t i = 0U; i < count; ++i) {
        if (!same_source(s, i)) {
            return false;
        }
    }
    return true;
}

static bool compare(Stage *s)
{
    CpSchemRun *run = s->run;
    const CpReadSource source = {read_staged, s};
    return (bool)(cp_read_project(&run->readback, run->design.project, &source,
                                  &run->error)
                  && cp_read_connect(&run->readback, &run->error)
                  && cp_schem_verify(&run->design, &run->readback, &run->proof,
                                     &run->error)
                  && same_library(s) && same_sources(s));
}

/* Drawings of the symbols */

static bool join_option(char out[CP_PATH_CAP], const char *option, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *value)
{
    CpText text;
    cp_text_init(&text, out, CP_PATH_CAP);
    cp_text_add(&text, option);
    cp_text_add(&text, value);
    return (bool)!text.failed;
}

static bool library_path(const Stage *s, const CpSchemPart *part,
                         char out[CP_PATH_CAP])
{
    const CpSchemRun *run = s->run;
    if (part->origin != CP_ORIGIN_STOCK) {
        return cp_path_join(out, s->stage_path, cp_symbol_local_file());
    }
    char folder[CP_PATH_CAP];
    char file[CP_NAME_CAP];
    CpText text;
    cp_text_init(&text, file, sizeof file);
    for (size_t i = 0U; part->library_id[i] != '\0'
                        && part->library_id[i] != ':'; ++i) {
        cp_text_char(&text, part->library_id[i]);
    }
    cp_text_add(&text, ".kicad_sym");
    return (bool)(!text.failed
                  && cp_path_join(folder, run->toolchain.library_root, "symbols")
                  && cp_path_join(out, folder, file));
}

static bool draw_part(const Stage *s, const CpSchemPart *part)
{
    const CpSchemRun *run = s->run;
    char folder[CP_PATH_CAP];
    char output[CP_PATH_CAP];
    char symbol[CP_PATH_CAP];
    char library[CP_PATH_CAP];
    char capture[1024];
    if (!cp_path_join(folder, s->stage_path, drawing_directory)
        || !join_option(output, "--output=", folder)
        || !join_option(symbol, "--symbol=", part->symbol_name)
        || !library_path(s, part, library)) {
        return false;
    }
    const char *argv[] = {run->toolchain.launch_path, "sym", "export", "svg",
        output, symbol, library, NULL};
    size_t length = 0U;
    int code = -1;
    return (bool)(cp_platform_spawn_capture(argv, run->timeout_ms,
                      s->stage_path, run->toolchain.library_root, capture,
                      sizeof capture, &length, &code) == CP_SPAWN_OK
                  && code == 0);
}

/* A drawing is a help for the reviewer. Without it the project is still
 * complete, and the report says so. */
static void drop_drawings(Stage *s, const char *reason)
{
    CpSchemDrawings *d = &s->run->drawings;
    CpDirRef folder;
    char path[CP_PATH_CAP];
    cp_platform_dir_init(&folder);
    if (cp_platform_dir_open_at(&s->stage, drawing_directory, &folder)) {
        size_t count = 0U;
        (void)cp_platform_list_names_at(&folder, d->names,
                                        (size_t)CP_SCHEM_MAX_DRAWINGS, &count);
        for (size_t i = 0U; i < count; ++i) {
            (void)cp_platform_unlink_at(&folder, d->names[i]);
        }
        (void)cp_platform_dir_close(&folder);
    }
    if (cp_path_join(path, s->stage_path, drawing_directory)) {
        (void)cp_platform_rmdir(path);
    }
    d->available = false;
    d->count = 0U;
    (void)cp_copy(d->reason, sizeof d->reason, reason);
}

static bool list_drawings(Stage *s)
{
    CpSchemDrawings *d = &s->run->drawings;
    CpDirRef folder;
    cp_platform_dir_init(&folder);
    if (!cp_platform_dir_open_at(&s->stage, drawing_directory, &folder)) {
        return false;
    }
    CpScanStatus status = cp_platform_list_names_at(&folder, d->names,
        (size_t)CP_SCHEM_MAX_DRAWINGS, &d->count);
    return (bool)(cp_platform_dir_close(&folder) && status == CP_SCAN_OK);
}

static bool drawn_before(const CpSchematic *d, size_t part)
{
    for (size_t i = 0U; i < part; ++i) {
        if (cp_text_is(d->parts[i].library_id, d->parts[part].library_id)) {
            return true;
        }
    }
    return false;
}

/* KiCad writes the time of the export in the title. Remove it, because the
 * same input must give the same project. */
static size_t remove_time(char *text, size_t length)
{
    char *title = strstr(text, "<title>");
    char *end = title == NULL ? NULL : strstr(title, "</title>");
    char *from = title == NULL ? NULL : strstr(title, " date ");
    if (end == NULL || from == NULL || from > end) {
        return length;
    }
    size_t left = length - (size_t)(end - text);
    for (size_t i = 0U; i <= left; ++i) {
        from[i] = end[i];
    }
    return length - (size_t)(end - from);
}

/* Write each drawing again without the time, and keep its hash. */
static bool settle_drawings(Stage *s)
{
    CpSchemRun *run = s->run;
    CpSchemDrawings *d = &run->drawings;
    CpDirRef folder;
    cp_platform_dir_init(&folder);
    if (!cp_platform_dir_open_at(&s->stage, drawing_directory, &folder)) {
        return false;
    }
    bool good = true;
    for (size_t i = 0U; i < d->count && good; ++i) {
        char *text = run->work.text;
        size_t length = 0U;
        good = load_file(&folder, d->names[i], text, sizeof run->work.text,
                         &length);
        if (good) {
            length = remove_time(text, length);
            cp_symbol_hash(text, length, d->hashes[i]);
            good = (bool)(cp_platform_unlink_at(&folder, d->names[i])
                          && store_file(&folder, d->names[i], text, length));
        }
    }
    return (bool)(cp_platform_dir_close(&folder) && good);
}

/* Each symbol must add one or more drawings. */
static void draw_parts(Stage *s)
{
    CpSchemRun *run = s->run;
    size_t before = 0U;
    if (cp_platform_dir_make_at(&s->stage, drawing_directory) != CP_DIR_OK) {
        drop_drawings(s, "directory_failed");
        return;
    }
    for (size_t i = 0U; i < run->design.part_count; ++i) {
        if (drawn_before(&run->design, i)) {
            continue;
        }
        if (!draw_part(s, &run->design.parts[i])) {
            drop_drawings(s, "kicad_cli_failed");
            return;
        }
        if (!list_drawings(s) || run->drawings.count <= before) {
            drop_drawings(s, "no_drawing");
            return;
        }
        before = run->drawings.count;
    }
    cp_name_sort(run->drawings.names, run->drawings.count);
    if (!settle_drawings(s)) {
        drop_drawings(s, "drawing_unreadable");
        return;
    }
    run->drawings.available = true;
}

/* Manifest */

static const char *const manifest_name = "copperline-schematic.json";

bool cp_schem_manifest_fits(CpSchemRun *run, size_t bytes)
{
    const size_t reserve = (size_t)CP_SCHEM_MANIFEST_RESERVE;
    CpSink sink;
    if (run == NULL) {
        return false;
    }
    cp_sink_buffer(&sink, run->manifest, sizeof run->manifest);
    return (bool)((cp_schem_manifest_write(run, &sink)
                   && !cp_sink_overflowed(&sink) && bytes >= reserve
                   && sink.len <= bytes - reserve)
                  || cp_schem_limit(&run->error, manifest_name));
}

static bool write_manifest(Stage *s)
{
    CpSchemRun *run = s->run;
    CpSink sink;
    const char *name = manifest_name;
    cp_sink_buffer(&sink, run->manifest, sizeof run->manifest);
    size_t length = 0U;
    if (!cp_schem_manifest_write(run, &sink) || cp_sink_overflowed(&sink)) {
        return cp_schem_limit(&run->error, name);
    }
    if (!write_file(s, name, run->manifest, sink.len)) {
        return false;
    }
    if (!read_staged(s, name, run->work.text, sizeof run->work.text, &length)
        || !cp_schem_old_load(run->work.text, length, &run->work.tree,
                              &run->manifest_check)
        || run->manifest_check.count
            != run->design.part_count + run->design.kept_count) {
        return io_error(run, "readback_mismatch", name,
                        "The manifest cannot be read again.");
    }
    return true;
}

/* The pin comparison is a separate file, because a part can have many pins. */
static bool write_pins(Stage *s)
{
    CpSchemRun *run = s->run;
    CpSink sink;
    static const char name[] = "copperline-pins.json";
    cp_sink_buffer(&sink, run->work.text, sizeof run->work.text);
    if (!cp_schem_pins_write(run, &sink) || cp_sink_overflowed(&sink)) {
        return cp_schem_limit(&run->error, name);
    }
    return write_file(s, name, run->work.text, sink.len);
}

static bool fill_stage(Stage *s)
{
    if (!write_project(s) || !compare(s)) {
        return false;
    }
    draw_parts(s);
    return (bool)(write_pins(s) && write_manifest(s));
}

static bool drop_stage(Stage *s)
{
    bool removed = cp_platform_remove_owned_at(&s->parent, s->stage_name,
        s->stage_path, &s->stage, &s->owned);
    bool closed = cp_platform_dir_close(&s->stage);
    closed = (bool)(cp_platform_dir_close(&s->parent) && closed);
    if (!removed || !closed) {
        CpError *error = &s->run->error.error;
        cp_error_set(error, CP_STATUS_INTERNAL, "internal", "cleanup_failed",
            "The staging directory cannot be removed after a failure.",
            "Remove the staging directory after you check who owns it. The earlier revision is unchanged.");
    }
    return false;
}

bool cp_schem_publish(const CpSchemRequest *request, CpSchemRun *run)
{
    if (request == NULL || run == NULL) {
        return false;
    }
    Stage s;
    cp_zero_bytes(&s, sizeof s);
    s.run = run;
    if (!open_stage(&s, request->output)) {
        return false;
    }
    if (!fill_stage(&s)) {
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
