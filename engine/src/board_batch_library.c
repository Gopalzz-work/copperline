#include "board_batch_input.h"
#include "inspect.h"
#include "kicad_adapter.h"
#include "platform/platform.h"
#include "sexpr_walk.h"
#include "text.h"

enum {
    TABLE_BYTES = 1048576,
    TABLE_ROWS = 4096,
    ROW_FIELDS = 32,
    /* A batch often places one footprint many times, one after the other. */
    LOOK_BACK = 64
};

typedef struct {
    CpEditInput *in;
    const char *project;
    const char *share;
    CpError *error;
    char nickname[CP_NAME_CAP];
    char name[CP_NAME_CAP];
    char uri[CP_PATH_CAP];
} Loader;

static bool refuse(const Loader *l, const char *reason, const char *message, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *recovery)
{
    cp_error_set(l->error, CP_STATUS_INPUT, "invalid_input", reason, message, recovery);
    return false;
}

static bool refuse_missing(const Loader *l)
{
    return refuse(l, "library_not_found",
        "The project and the KiCad installation do not have this footprint library.",
        "Nothing was changed. Name a footprint as Library:Name, as KiCad shows it.");
}

static bool refuse_table(const Loader *l)
{
    return refuse(l, "library_table",
        "A footprint library table cannot be read.",
        "Nothing was changed. Open the footprint libraries of the project in KiCad and save them.");
}

static bool refuse_place(const Loader *l)
{
    return refuse(l, "library_unsupported",
        "The table names a footprint library that is disabled, has another type than KiCad, or is at a place that Copperline does not read.",
        "Nothing was changed. Enable the library in KiCad, or copy the footprint to a library in the project directory.");
}

/* Library:Name. Neither part is a path. */
static bool split(Loader *l, const char *id)
{
    char *part = l->nickname;
    size_t len = 0U;
    size_t colons = 0U;
    for (size_t i = 0U; id[i] != '\0'; ++i) {
        if (id[i] == ':' && colons == 0U) {
            part[len] = '\0';
            part = l->name;
            len = 0U;
            colons++;
            continue;
        }
        if (id[i] == '/' || id[i] == '\\' || id[i] == ':'
            || len + 1U >= (size_t)CP_NAME_CAP) {
            return refuse_missing(l);
        }
        part[len] = id[i];
        len++;
    }
    part[len] = '\0';
    return (bool)((colons == 1U && cp_is_relative_name(l->nickname)
                   && cp_is_relative_name(l->name)) || refuse_missing(l));
}

/* KiCad permits a slash at the end of the directory. */
static void keep_uri(Loader *l, const char *uri)
{
    size_t len = 0U;
    (void)cp_copy(l->uri, sizeof l->uri, uri);
    while (l->uri[len] != '\0') {
        len++;
    }
    if (len > 0U && l->uri[len - 1U] == '/') {
        l->uri[len - 1U] = '\0';
    }
}

/* Read the name and the place of one library. A library that KiCad does not use, or
 * that has another type, gets an empty place. */
static CpKlibStatus read_row(Loader *l, CpSexprReader *r, bool *found)
{
    char keyword[CP_WALK_WORD_CAP];
    char name[CP_NAME_CAP] = {0};
    char uri[CP_PATH_CAP] = {0};
    char type[CP_NAME_CAP] = {0};
    bool disabled = false;
    unsigned depth = r->depth + 1U;
    CpKlibStatus status = CP_KLIB_OK;
    for (size_t i = 0U; i < (size_t)ROW_FIELDS && status == CP_KLIB_OK; ++i) {
        status = cp_walk_child(r, keyword);
        if (status == CP_KLIB_OK && cp_text_is(keyword, "name")) {
            status = cp_walk_text(r, name, sizeof name);
        } else if (status == CP_KLIB_OK && cp_text_is(keyword, "uri")) {
            status = cp_walk_text(r, uri, sizeof uri);
        } else if (status == CP_KLIB_OK && cp_text_is(keyword, "type")) {
            status = cp_walk_text(r, type, sizeof type);
        } else if (status == CP_KLIB_OK && cp_text_is(keyword, "disabled")) {
            disabled = true;
        }
        if (status == CP_KLIB_OK) {
            status = cp_walk_skip(r, depth);
        }
    }
    if (status == CP_KLIB_END && cp_text_is(name, l->nickname)) {
        *found = true;
        keep_uri(l, disabled || !cp_text_is(type, "KiCad") ? "" : uri);
    }
    return status == CP_KLIB_END ? CP_KLIB_OK : CP_KLIB_LIMIT;
}

static bool search(Loader *l, const char *text, size_t len, bool *found)
{
    char keyword[CP_WALK_WORD_CAP];
    CpSexprReader r;
    CpKlibStatus status = cp_walk_open(&r, text, len, "fp_lib_table");
    for (size_t i = 0U; i < (size_t)TABLE_ROWS && status == CP_KLIB_OK; ++i) {
        unsigned depth = r.depth + 1U;
        status = cp_walk_child(&r, keyword);
        if (status == CP_KLIB_OK && cp_text_is(keyword, "lib")) {
            status = read_row(l, &r, found);
        } else if (status == CP_KLIB_OK) {
            status = cp_walk_skip(&r, depth);
        }
    }
    return (bool)(status == CP_KLIB_END || refuse_table(l));
}

/* The library in the directory of the project, or an empty path. */
static bool find_in_project(Loader *l, char path[CP_PATH_CAP])
{
    static const char start[] = "${KIPRJMOD}/";
    CpEditInput *in = l->in;
    char table[CP_PATH_CAP];
    size_t len = 0U;
    size_t at = 0U;
    bool found = false;
    path[0] = '\0';
    if (sizeof in->library - in->library_len <= (size_t)TABLE_BYTES
        || !cp_path_join(table, l->project, "fp-lib-table")) {
        return refuse_table(l);
    }
    CpReadStatus read = cp_project_read_bounded(l->project, table,
        in->library + in->library_len, (size_t)TABLE_BYTES, &len);
    if (read == CP_READ_MISSING) {
        return true;
    }
    if (read != CP_READ_OK || !search(l, in->library + in->library_len, len, &found)) {
        return refuse_table(l);
    }
    while (found && at + 1U < sizeof start && l->uri[at] == start[at]) {
        at++;
    }
    if (found && (at + 1U != sizeof start || !cp_is_relative_name(&l->uri[at])
                  || !cp_path_join(path, l->project, &l->uri[at]))) {
        return refuse_place(l);
    }
    return true;
}

static bool find_installed(const Loader *l, char path[CP_PATH_CAP])
{
    CpEditInput *in = l->in;
    char table[CP_PATH_CAP];
    char libraries[CP_PATH_CAP];
    size_t len = 0U;
    if (in->table.count == 0U
        && (!cp_adapter_footprint_paths(l->share, table, libraries)
            || sizeof in->library - in->library_len <= (size_t)TABLE_BYTES
            || cp_project_read_bounded(NULL, table, in->library + in->library_len,
                                       (size_t)TABLE_BYTES, &len) != CP_READ_OK
            || cp_klib_table_parse(in->library + in->library_len, len, false, &in->table)
                != CP_KLIB_OK)) {
        in->table.count = 0U;
        return refuse_table(l);
    }
    size_t row = cp_klib_table_find(&in->table, l->nickname);
    if (row >= in->table.count) {
        return refuse_missing(l);
    }
    if (!in->table.rows[row].supported || !cp_path_join(libraries, l->share, "footprints")
        || !cp_path_join(path, libraries, in->table.rows[row].file)) {
        return refuse_place(l);
    }
    return true;
}

static bool read_footprint(const Loader *l, const char *library, CpBoardOp *edit)
{
    CpEditInput *in = l->in;
    char file[CP_NAME_CAP + 16];
    char path[CP_PATH_CAP];
    size_t len = 0U;
    size_t left = sizeof in->library - in->library_len;
    const char *root = cp_platform_is_within(l->project, library) ? l->project : NULL;
    if (!cp_copy(file, sizeof file, l->name) || !cp_append(file, sizeof file, ".kicad_mod")
        || !cp_path_join(path, library, file)) {
        return refuse_place(l);
    }
    CpReadStatus read = cp_project_read_bounded(root, path, in->library + in->library_len,
                                                left - 1U, &len);
    if (read == CP_READ_LIMIT) {
        return refuse(l, "limit_exceeded", "The footprints of the batch are larger than 16 MiB.",
                      "Nothing was changed. Use smaller batches.");
    }
    if (read != CP_READ_OK) {
        return refuse(l, "footprint_not_found",
            "The library does not have this footprint, or its file cannot be read.",
            "Nothing was changed. Name a footprint as Library:Name, as KiCad shows it.");
    }
    edit->library.data = in->library + in->library_len;
    edit->library.len = len;
    in->library_len += len + 1U;
    return true;
}

/* An earlier edit can have the same footprint. */
static bool reuse(CpEditInput *in, size_t at)
{
    CpBoardOp *edit = &in->edits[at];
    for (size_t i = 1U; i <= at && i <= (size_t)LOOK_BACK; ++i) {
        const CpBoardOp *earlier = &in->edits[at - i];
        if (earlier->kind == CP_EDIT_REPLACE_FOOTPRINT
            && cp_text_is(earlier->text, edit->text)) {
            edit->library = earlier->library;
            return true;
        }
    }
    return false;
}

static bool load(Loader *l, CpBoardOp *edit)
{
    char library[CP_PATH_CAP];
    return (bool)(split(l, edit->text) && find_in_project(l, library)
                  && (library[0] != '\0' || find_installed(l, library))
                  && read_footprint(l, library, edit));
}

bool cp_edit_input_footprints(CpEditInput *input, const char *project, const char *share, // NOLINT(bugprone-easily-swappable-parameters)
                              CpError *error)
{
    Loader loader = {input, project, share, error, {0}, {0}, {0}};
    input->table.count = 0U;
    for (size_t i = 0U; i < input->count; ++i) {
        if (input->edits[i].kind != CP_EDIT_REPLACE_FOOTPRINT || reuse(input, i)) {
            continue;
        }
        if (cp_platform_interrupted()) {
            cp_error_set(error, CP_STATUS_TIMEOUT, "timeout", "stopped",
                "The command was stopped before it was complete.", "Run the command again.");
            return false;
        }
        if (!load(&loader, &input->edits[i])) {
            input->failed = i;
            return false;
        }
    }
    return true;
}
