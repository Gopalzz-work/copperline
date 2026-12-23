#include "library_guard.h"
#include "pcb.h"
#include "platform/platform.h"
#include "text.h"

/* The output directory. All files are written to a private directory next to
 * the destination, read back and compared. Only then the directory gets its
 * final name, in one step and never over an existing one. */

typedef struct {
    CpPcbRun *run;
    char parent_path[CP_PATH_CAP];
    char base[CP_NAME_CAP];
    char stage_name[CP_NAME_CAP];
    char stage_path[CP_PATH_CAP];
    CpDirRef parent;
    CpDirRef stage;
    CpDirIdentity owned;
} Stage;

static bool io_error(CpPcbRun *run, const char *reason, const char *subject, // NOLINT(bugprone-easily-swappable-parameters)
                     const char *message)
{
    if (run->error.status == CP_STATUS_OK) {
        CpText text;
        cp_error_set(&run->error, CP_STATUS_INTERNAL, "internal", reason,
            message,
            "Check the free space and the permissions of the parent directory. The schematic project is unchanged.");
        cp_text_init(&text, run->path, sizeof run->path);
        cp_text_add(&text, subject);
    }
    return false;
}

/* Destination */

static bool find_destination(Stage *s, const char *output)
{
    char parent[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    CpText full;
    CpText stage;
    cp_text_init(&full, path, sizeof path);
    cp_text_add(&full, cp_platform_is_absolute(output) ? "" : "./");
    cp_text_add(&full, output);
    if (full.failed || !cp_platform_path_ok(output)
        || !cp_path_split_parent(parent, s->base, path)
        || !cp_platform_canonical(s->parent_path, parent)) {
        return cp_pcb_refuse(s->run, "invalid_destination", output,
            "The output must name a new directory in an existing directory.");
    }
    cp_text_init(&stage, s->stage_name, sizeof s->stage_name);
    cp_text_add(&stage, s->base);
    cp_text_add(&stage, ".copperline-stage");
    return !stage.failed
            && cp_path_join(s->stage_path, s->parent_path, s->stage_name)
        ? true : cp_pcb_refuse(s->run, "limit_exceeded", s->base,
                               "The output path is too long.");
}

static bool destination_ok(Stage *s, const char *project)
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, s->parent_path, s->base)) {
        return cp_pcb_refuse(s->run, "limit_exceeded", s->base,
                             "The output path is too long.");
    }
    if (cp_platform_entry_kind(path) != CP_ENTRY_NONE) {
        return cp_pcb_refuse(s->run, "destination_exists", s->base,
            "The output directory already exists. Copperline never replaces it.");
    }
    if (cp_platform_entry_kind(s->stage_path) != CP_ENTRY_NONE) {
        return cp_pcb_refuse(s->run, "staging_exists", s->stage_name,
            "A staging directory of an earlier run exists. Remove it after you check who owns it.");
    }
    return !cp_guard_is_inside(project, s->parent_path)
        ? true : cp_pcb_refuse(s->run, "invalid_destination", s->base,
            "The output must be outside the schematic project.");
}

static bool open_stage(Stage *s)
{
    if (!cp_platform_dir_open(&s->parent, s->parent_path)) {
        return io_error(s->run, "write_failed", s->base,
                        "The parent directory cannot be opened.");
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

static bool store(const Stage *s, const char *name, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                  size_t length)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    if (cp_platform_file_create_at(&file, &s->stage, name) != CP_FILE_OK) {
        return false;
    }
    CpFileResult wrote = cp_platform_file_write(&file, text, length);
    return (bool)(cp_platform_file_close(&file) && wrote == CP_FILE_OK);
}

/* Read one byte more than expected, so that a longer file differs. */
static bool same_file(const Stage *s, const char *name, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t length)
{
    CpPlatformFile file = {-1, NULL, false, {0}};
    char *copy = s->run->readback;
    size_t total = 0U;
    size_t got = 1U;
    if (length >= sizeof s->run->readback
        || cp_platform_file_open_at(&file, &s->stage, name) != CP_FILE_OK) {
        return false;
    }
    bool good = true;
    for (size_t i = 0U; i <= length && good && got > 0U && total <= length;
         ++i) {
        got = 0U;
        good = (bool)(cp_platform_file_read(&file, &copy[total],
                                            length + 1U - total, &got)
                      == CP_FILE_OK);
        total += got;
    }
    good = (bool)(cp_platform_file_close(&file) && good && total == length);
    for (size_t i = 0U; i < length && good; ++i) {
        good = (bool)(copy[i] == text[i]);
    }
    return good;
}

static bool write_file(Stage *s, const char *name, const char *text, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t length)
{
    if (!store(s, name, text, length)) {
        return io_error(s->run, "write_failed", name,
                        "A file of the output cannot be written.");
    }
    return same_file(s, name, text, length)
        ? true : io_error(s->run, "readback_mismatch", name,
                          "A file differs after it was written.");
}

typedef bool (*WriteText)(const CpPcbRun *run, CpText *out);

static bool write_kicad_file(Stage *s, const char *extension, WriteText write)
{
    CpPcbRun *run = s->run;
    CpPcbFile *file = &run->files[run->file_count];
    uint64_t hash = 14695981039346656037ULL;
    CpText name;
    CpText out;
    cp_text_init(&name, file->name, sizeof file->name);
    cp_text_add(&name, run->project.project);
    cp_text_add(&name, extension);
    cp_text_init(&out, run->text, sizeof run->text);
    if (name.failed || !write(run, &out)) {
        return cp_pcb_refuse(run, "limit_exceeded", file->name,
                             "The file is larger than the documented limit.");
    }
    cp_hash_fnv1a_update(&hash, (const unsigned char *)run->text, out.len);
    run->file_count++;
    return (bool)(cp_hash_format(file->hash, hash)
                  && write_file(s, file->name, run->text, out.len));
}

static bool fill_stage(Stage *s)
{
    static const char name[] = "copperline-constraints.json";
    CpSink sink;
    if (!write_kicad_file(s, ".kicad_pro", cp_pcb_write_project)
        || !write_kicad_file(s, ".kicad_dru", cp_pcb_write_rules)) {
        return false;
    }
    cp_sink_buffer(&sink, s->run->report, sizeof s->run->report);
    if (!cp_pcb_report_write_sink(s->run, &sink) || cp_sink_overflowed(&sink)) {
        return cp_pcb_refuse(s->run, "limit_exceeded", name,
                             "The report is larger than the documented limit.");
    }
    return write_file(s, name, s->run->report, sink.len);
}

static bool drop_stage(Stage *s)
{
    bool removed = cp_platform_remove_owned_at(&s->parent, s->stage_name,
        s->stage_path, &s->stage, &s->owned);
    bool closed = cp_platform_dir_close(&s->stage);
    closed = (bool)(cp_platform_dir_close(&s->parent) && closed);
    s->run->file_count = 0U;
    if (!removed || !closed) {
        cp_error_set(&s->run->error, CP_STATUS_INTERNAL, "internal",
            "cleanup_failed",
            "The staging directory cannot be removed after a failure.",
            "Remove the staging directory after you check who owns it. The schematic project is unchanged.");
    }
    return false;
}

bool cp_pcb_publish(const CpPcbRequest *request, const char *project_root,
                    CpPcbRun *run)
{
    Stage s;
    if (request == NULL || project_root == NULL || run == NULL) {
        return false;
    }
    cp_zero_bytes(&s, sizeof s);
    s.run = run;
    cp_platform_dir_init(&s.parent);
    cp_platform_dir_init(&s.stage);
    if (!find_destination(&s, request->output)
        || !destination_ok(&s, project_root) || !open_stage(&s)) {
        return false;
    }
    if (!fill_stage(&s)) {
        return drop_stage(&s);
    }
    if (!cp_platform_publish(&s.parent, s.stage_name, &s.stage, &s.owned,
                             s.base)) {
        (void)io_error(run, "publish_failed", s.base,
                       "The complete output cannot get its final name.");
        return drop_stage(&s);
    }
    bool closed = cp_platform_dir_close(&s.stage);
    closed = (bool)(cp_platform_dir_close(&s.parent) && closed);
    return closed ? true : io_error(run, "write_failed", s.base,
        "A directory cannot be closed after publication.");
}
