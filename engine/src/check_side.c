#include "check.h"
#include "schem_symbol.h"
#include "text.h"

static bool refuse(CpCheck *c, CpStatus status, const char *reason, // NOLINT(bugprone-easily-swappable-parameters)
                   const char *message)
{
    if (c->error.status == CP_STATUS_OK) {
        cp_error_set(&c->error, status,
            status == CP_STATUS_INPUT ? "invalid_input"
                                      : "external_tool_failure",
            reason, message,
            "Inspect the project with 'copperline inspect' and in KiCad, correct it, and run the command again.");
    }
    return false;
}

bool cp_side_is_local_state(const char *file)
{
    static const char suffix[] = ".kicad_prl";
    size_t length = 0U;
    while (file[length] != '\0') {
        length++;
    }
    return (bool)(length >= sizeof suffix - 1U
                  && cp_text_is(&file[length - (sizeof suffix - 1U)], suffix));
}

/* One hash for the names and the hashes of the files. */
static bool make_digest(CpCheckSide *side)
{
    uint64_t hash = 14695981039346656037ULL;
    for (size_t i = 0U; i < side->files.count; ++i) {
        char item[32];
        if (cp_side_is_local_state(side->files.names[i])) {
            continue;
        }
        if (!cp_hash_format(item, side->files.hashes[i])) {
            return false;
        }
        cp_hash_fnv1a_text(&hash, side->files.names[i]);
        cp_hash_fnv1a_text(&hash, "\n");
        cp_hash_fnv1a_text(&hash, item);
        cp_hash_fnv1a_text(&hash, "\n");
    }
    return cp_hash_format(side->digest, hash);
}

/* The list has the order of the directory. A digest needs a fixed order. */
static void sort_files(CpCopyList *files)
{
    for (size_t i = 1U; i < files->count; ++i) {
        for (size_t k = i; k > 0U && cp_string_compare(files->names[k - 1U],
                                         files->names[k]) > 0; --k) {
            char name[CP_SHEET_FILE_CAP];
            const uint64_t hash = files->hashes[k];
            (void)cp_copy(name, sizeof name, files->names[k]);
            (void)cp_copy(files->names[k], sizeof files->names[k],
                          files->names[k - 1U]);
            (void)cp_copy(files->names[k - 1U], sizeof files->names[k - 1U],
                          name);
            files->hashes[k] = files->hashes[k - 1U];
            files->hashes[k - 1U] = hash;
        }
    }
}

bool cp_side_copy(CpCheck *c, CpCheckSide *side, const char *project,
                  CpRoundtripMode mode, bool older)
{
    CpRoundtripRequest request = {project, side->directory, NULL, NULL, NULL,
                                  false, mode, older, false, &side->files};
    if (!cp_kicad_path(&c->kicad, side->name, side->directory, &c->error)) {
        return false;
    }
    cp_context_init(c->context);
    if (!cp_roundtrip_run(c->context, &request, &c->copy)) {
        c->error = c->context->error;
        return refuse(c, CP_STATUS_INTERNAL, "copy_failed",
                      "A private copy of the project cannot be made.");
    }
    side->older = c->copy.conversion_required;
    side->board = side->files.board_present;
    (void)cp_copy(side->project, sizeof side->project, c->copy.project_name);
    sort_files(&side->files);
    return (bool)(make_digest(side)
                  || refuse(c, CP_STATUS_INTERNAL, "copy_failed",
                            "The digest of the project cannot be made."));
}

static bool is_listed(const CpCheck *c, const char *file)
{
    for (size_t k = 0U; k < c->file_count; ++k) {
        if (cp_text_is(c->files[k], file)) {
            return true;
        }
    }
    return false;
}

/* The sheet files one time each. A file can be on more than one place. */
static bool list_files(CpCheck *c)
{
    const CpContext *x = c->context;
    c->file_count = 0U;
    for (size_t i = 0U; i < x->sheet_count; ++i) {
        if (is_listed(c, x->sheets[i].file)) {
            continue;
        }
        if (!cp_copy(c->files[c->file_count], sizeof c->files[0],
                     x->sheets[i].file)) {
            return false;
        }
        c->file_count++;
    }
    return true;
}

/* The first read of a copy also finds the KiCad for it. */
static bool open_copy(CpCheck *c, CpCheckSide *side, bool with_tool)
{
    char path[CP_PATH_CAP];
    CpContext *x = c->context;
    cp_context_init(x);
    if (!cp_path_join(path, side->directory, side->project)
        || !cp_append(path, sizeof path, ".kicad_pro")
        || !(with_tool
             ? cp_project_open(x, path, CP_SHEET_FORMATS_UPGRADE, &x->error)
             : cp_project_open_files(x, path, CP_SHEET_FORMATS_UPGRADE,
                                     &x->error))) {
        c->error = x->error;
        return refuse(c, CP_STATUS_INTERNAL, "copy_failed",
                      "The private copy cannot be read.");
    }
    return (bool)((cp_copy(side->schematic, sizeof side->schematic,
                           x->root_sheet_path) && list_files(c))
                  || refuse(c, CP_STATUS_INPUT, "limit_exceeded",
                            "A path of the project is too long."));
}

static void use_marks(CpKicadRun *run, const CpMarks *marks)
{
    for (size_t k = 0U; k < marks->count; ++k) {
        if (marks->marks[k].kind == CP_MARK_SYMBOL) {
            cp_kicad_use_symbol(run, &marks->text[marks->marks[k].text]);
        }
    }
}

/* Each placed symbol, also a power symbol, needs its library in the tables. */
static bool use_symbols(CpCheck *c, const CpCheckSide *side)
{
    for (size_t i = 0U; i < c->file_count; ++i) {
        if (!cp_side_marks(c, side, c->files[i], &c->marks[0])) {
            return false;
        }
        use_marks(&c->kicad, &c->marks[0]);
    }
    return true;
}

bool cp_side_open(CpCheck *c, CpCheckSide *side)
{
    return (bool)(open_copy(c, side, true)
                  && cp_kicad_use(&c->kicad, c->context, &c->error)
                  && use_symbols(c, side));
}

/* KiCad results */

/* The names of the output files need the name of the side. */
static bool output_name(const CpCheckSide *side, const char *output, // NOLINT(bugprone-easily-swappable-parameters)
                        const char *end, char out[CP_NAME_CAP])
{
    CpText text;
    cp_text_init(&text, out, CP_NAME_CAP);
    cp_text_add(&text, side->name);
    cp_text_char(&text, '-');
    cp_text_add(&text, output);
    cp_text_add(&text, end);
    return (bool)!text.failed;
}

bool cp_side_netlist(CpCheck *c, CpCheckSide *side, const char *output)
{
    char name[CP_NAME_CAP];
    size_t length = 0U;
    return (bool)(open_copy(c, side, false)
        && cp_netlist_hierarchy(c->context, &side->snapshot, &c->netlist_work,
                                &c->error)
        && output_name(side, output, ".xml", name)
        && cp_kicad_netlist(&c->kicad, side->schematic, name, c->text,
                            sizeof c->text, &length, &c->error)
        && cp_netlist_read(c->text, length, c->kicad.tool.version,
                           &side->snapshot, &c->netlist_work, &c->error));
}

static void find_items(CpCheck *c, const CpSnapshot *s)
{
    for (size_t i = 0U; i < s->item_count; ++i) {
        c->item_known[i] = (bool)(c->item_known[i]
            || cp_marks_has_id(&c->marks[1],
                               cp_snap_text(s, s->items[i].uuid)));
    }
}

bool cp_side_has_file(const CpCheckSide *side, const char *file)
{
    for (size_t i = 0U; i < side->files.count; ++i) {
        if (cp_text_is(side->files.names[i], file)) {
            return true;
        }
    }
    return false;
}

/* KiCad makes a new random UUID for an object that has none in the file. Such
 * a UUID says nothing, so the position identifies the item. The save of an
 * upgrade writes these UUIDs, so the files of the source decide. */
static bool settle_items(CpCheck *c, CpCheckSide *side)
{
    CpSnapshot *s = &side->snapshot;
    for (size_t i = 0U; i < s->item_count; ++i) {
        c->item_known[i] = false;
    }
    for (size_t i = 0U; i < c->file_count; ++i) {
        const CpCheckSide *from = cp_side_has_file(&c->sides[0], c->files[i])
            ? &c->sides[0] : side;
        if (!cp_side_marks(c, from, c->files[i], &c->marks[1])) {
            return false;
        }
        find_items(c, s);
    }
    for (size_t i = 0U; i < s->item_count; ++i) {
        s->items[i].uuid = c->item_known[i] ? s->items[i].uuid : 0U;
    }
    cp_findings_settle(s);
    return (bool)(!s->overflow
                  || refuse(c, CP_STATUS_INPUT, "limit_exceeded",
                            "The report of the electrical rules check exceeds a documented budget."));
}

/* KiCad opens the same project file. A setting in it can hide a finding, and
 * the report of KiCad does not say so. */
static bool read_settings(CpCheck *c, CpCheckSide *side)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    if (!cp_path_join(path, side->directory, side->project)
        || !cp_append(path, sizeof path, ".kicad_pro")
        || cp_project_read_bounded(side->directory, path, c->text,
                                   sizeof c->text - 1U, &length)
            != CP_READ_OK) {
        return refuse(c, CP_STATUS_INPUT, "unreadable_project",
                      "The project file of the copy cannot be read.");
    }
    return cp_erc_settings(c->text, length, &side->snapshot, &c->erc_work,
                           &c->error);
}

bool cp_side_rules(CpCheck *c, CpCheckSide *side, const char *output)
{
    char name[CP_NAME_CAP];
    size_t length = 0U;
    return (bool)(read_settings(c, side)
        && output_name(side, output, ".json", name)
        && cp_kicad_rules(&c->kicad, side->schematic, name, c->text,
                          sizeof c->text, &length, &c->error)
        && cp_erc_read(c->text, length, c->kicad.tool.version,
                       &side->snapshot, &c->erc_work, &c->error)
        && settle_items(c, side));
}

static bool list_drawings(CpCheck *c, const char *folder, size_t *count)
{
    CpDirRef dir;
    cp_platform_dir_init(&dir);
    if (!cp_platform_dir_open_at(&c->kicad.root, folder, &dir)) {
        return false;
    }
    const CpScanStatus status = cp_platform_list_names_at(&dir, c->drawings,
        (size_t)CP_MAX_SHEETS + 1U, count);
    return (bool)(cp_platform_dir_close(&dir) && status == CP_SCAN_OK);
}

static bool read_drawing(CpCheck *c, CpCheckSide *side, const char *folder, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *name)
{
    char root[CP_PATH_CAP];
    char path[CP_PATH_CAP];
    char hash[32];
    size_t length = 0U;
    if (!cp_kicad_path(&c->kicad, folder, root, &c->error)) {
        return false;
    }
    if (!cp_path_join(path, root, name)
        || cp_project_read_bounded(root, path, c->text, sizeof c->text - 1U,
                                   &length) != CP_READ_OK
        || !cp_kicad_drawing_complete(c->text, length)) {
        return refuse(c, CP_STATUS_TOOL, "drawing_malformed",
                      "KiCad wrote a drawing that is not complete.");
    }
    length = cp_kicad_drawing_settle(c->text, length);
    length = cp_kicad_drawing_unversion(c->text, length);
    cp_symbol_hash(c->text, length, hash);
    return (bool)(cp_snap_add_drawing(&side->snapshot, name, hash)
                  || refuse(c, CP_STATUS_INPUT, "limit_exceeded",
                            "The drawings exceed a documented budget."));
}

/* KiCad writes one drawing for each use of a sheet. */
bool cp_side_draw(CpCheck *c, CpCheckSide *side, const char *output)
{
    char folder[CP_NAME_CAP];
    size_t count = 0U;
    if (!output_name(side, output, "", folder)
        || !cp_kicad_draw(&c->kicad, side->schematic, folder, &c->error)) {
        return false;
    }
    if (!list_drawings(c, folder, &count)
        || count != side->snapshot.sheet_count) {
        return refuse(c, CP_STATUS_TOOL, "drawings_partial",
            "KiCad did not write one drawing for each sheet, or the name of a drawing is too long.");
    }
    cp_name_sort(c->drawings, count);
    for (size_t i = 0U; i < count; ++i) {
        if (!read_drawing(c, side, folder, c->drawings[i])) {
            return false;
        }
    }
    return true;
}

/* Sheet files */

bool cp_side_marks(CpCheck *c, const CpCheckSide *side, const char *file,
                   CpMarks *marks)
{
    char path[CP_PATH_CAP];
    size_t length = 0U;
    char *text = c->context->sheet_buffer;
    if (!cp_path_join(path, side->directory, file)
        || cp_project_read_bounded(side->directory, path, text,
                                   (size_t)CP_MAX_SHEET_BYTES, &length)
            != CP_READ_OK) {
        return refuse(c, CP_STATUS_INPUT, "unreadable_sheet",
                      "A sheet file of the copy cannot be read.");
    }
    const CpKlibStatus status = cp_marks_read(marks, text, length);
    if (status == CP_KLIB_LIMIT) {
        return refuse(c, CP_STATUS_INPUT, "limit_exceeded",
                      "A sheet file exceeds a documented budget of the check.");
    }
    return status == CP_KLIB_OK ? true
        : refuse(c, CP_STATUS_INPUT, "malformed_sheet",
                 "The objects of a sheet file cannot be read.");
}

bool cp_side_resave(CpCheck *c, const CpCheckSide *side, const char *file)
{
    char path[CP_PATH_CAP];
    if (!cp_path_join(path, side->directory, file)) {
        return refuse(c, CP_STATUS_INPUT, "limit_exceeded",
                      "A path of the project is too long.");
    }
    return cp_kicad_resave(&c->kicad, path, &c->error);
}
