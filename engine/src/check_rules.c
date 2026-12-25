#include "check.h"
#include "project_files.h"
#include "text.h"

/* The electrical rules check of a side. KiCad takes some objects of a report at
 * random, so this file makes the report depend on the files only. */

/* The user has no file with this name, because the directory is private. */
static const char kept_end[] = ".copperline-kept";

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

/* Files of the private copy */

static bool sheet_paths(const CpCheckSide *side, const char *file, // NOLINT(bugprone-easily-swappable-parameters)
                        char path[CP_PATH_CAP], char kept[CP_PATH_CAP])
{
    return (bool)(cp_path_join(path, side->directory, file)
                  && cp_copy(kept, CP_PATH_CAP, path)
                  && cp_append(kept, CP_PATH_CAP, kept_end));
}

static bool write_file(const CpCheckSide *side, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *text, size_t length)
{
    CpPlatformFile out = {-1, NULL, false, {0}};
    if (cp_platform_file_create(&out, side->directory, path) != CP_FILE_OK) {
        return false;
    }
    const CpFileResult wrote = cp_platform_file_write(&out, text, length);
    return (bool)(cp_platform_file_close(&out) && wrote == CP_FILE_OK);
}

/* The files of the first side decide which UUID is not random. */
static const CpCheckSide *source_of(const CpCheck *c, const CpCheckSide *side,
                                    const char *file)
{
    return cp_side_has_file(&c->sides[0], file) ? &c->sides[0] : side;
}

/* Give each symbol of a sheet all its pins, in a new file. The old one stays
 * under another name. */
static bool complete_sheet(CpCheck *c, const CpCheckSide *side, size_t index)
{
    char path[CP_PATH_CAP];
    char kept[CP_PATH_CAP];
    const char *file = c->files[index];
    const char *text = c->context->sheet_buffer;
    size_t length = 0U;
    size_t written = 0U;
    if (!cp_side_marks(c, source_of(c, side, file), file, &c->marks[1])
        || !cp_side_marks(c, side, file, &c->marks[0])) {
        return false;
    }
    if (!sheet_paths(side, file, path, kept)
        || cp_project_read_bounded(side->directory, path,
                                   c->context->sheet_buffer,
                                   (size_t)CP_MAX_SHEET_BYTES, &length)
            != CP_READ_OK) {
        return refuse(c, CP_STATUS_INPUT, "unreadable_sheet",
                      "A sheet file of the copy cannot be read.");
    }
    const CpPinSheet sheet = {text, length, file, &c->marks[0], &c->marks[1]};
    const CpKlibStatus status = cp_pins_complete(&c->pins, &sheet, c->text,
                                                 sizeof c->text, &written);
    if (status != CP_KLIB_OK) {
        return status == CP_KLIB_LIMIT
            ? refuse(c, CP_STATUS_INPUT, "limit_exceeded",
                     "The pins of a sheet file exceed a documented budget of the check.")
            : refuse(c, CP_STATUS_INPUT, "malformed_sheet",
                     "The pins of a sheet file cannot be read.");
    }
    if (written == 0U) {
        return true;
    }
    c->pins_kept[index] = cp_platform_rename(path, kept);
    return (bool)((c->pins_kept[index]
                   && write_file(side, path, c->text, written))
                  || refuse(c, CP_STATUS_INTERNAL, "copy_failed",
                            "A sheet of the private copy cannot be written."));
}

/* The other steps use the files as the user gave them. */
static bool restore_sheets(CpCheck *c, const CpCheckSide *side)
{
    bool good = true;
    for (size_t i = 0U; i < c->file_count; ++i) {
        char path[CP_PATH_CAP];
        char kept[CP_PATH_CAP];
        if (c->pins_kept[i]) {
            good = (bool)(sheet_paths(side, c->files[i], path, kept)
                          && (cp_platform_entry_kind(path) == CP_ENTRY_NONE
                              || cp_platform_unlink(path))
                          && cp_platform_rename(kept, path) && good);
        }
        c->pins_kept[i] = false;
    }
    return (bool)(good || refuse(c, CP_STATUS_INTERNAL, "copy_failed",
                                 "A sheet of the private copy cannot be restored."));
}

static bool complete_sheets(CpCheck *c, const CpCheckSide *side)
{
    cp_zero_bytes(c->pins_kept, sizeof c->pins_kept);
    cp_pins_reset(&c->pins);
    for (size_t i = 0U; i < c->file_count; ++i) {
        if (!complete_sheet(c, side, i)) {
            return false;
        }
    }
    return true;
}

/* The version and the libraries of the KiCad that makes the report. */
static uint64_t hash_tool(const CpCandidate *tool)
{
    const char *const parts[] = {tool->version, tool->commit,
        tool->symbols.fingerprint, tool->footprints.fingerprint};
    uint64_t hash = CP_HASH_START;
    for (size_t i = 0U; i < sizeof parts / sizeof parts[0]; ++i) {
        cp_hash_fnv1a_text(&hash, parts[i]);
        cp_hash_fnv1a_text(&hash, "\n");
    }
    return hash;
}

/* The digest of all files that KiCad can read. A state that is not sure needs it.
 * A backup, a lock or a record of Copperline is no change of the design. */
static void store_digest(CpCheckSide *side, uint64_t tool)
{
    char digest[32];
    uint64_t hash = tool;
    for (size_t i = 0U; i < side->files.count; ++i) {
        if (!cp_project_file_is_unread(side->files.names[i])) {
            cp_hash_fnv1a_text(&hash, side->files.names[i]);
            cp_hash_fnv1a_text(&hash, "\n");
            cp_input_number(&hash, side->files.hashes[i]);
        }
    }
    side->snapshot.digest = cp_hash_format(digest, hash)
        ? cp_snap_store(&side->snapshot, digest) : 0U;
}

/* The library tables of the project, and the files that they name. */
static bool read_libraries(CpCheck *c, CpCheckSide *side)
{
    static const char *const tables[] = {"sym-lib-table", "fp-lib-table"};
    static const CpTableKind kinds[] = {CP_TABLE_SYMBOLS, CP_TABLE_FOOTPRINTS};
    CpProjectInputs *project = &c->states.objects.project;
    const uint64_t tool = hash_tool(&c->kicad.tool);
    cp_project_tool(project, tool);
    store_digest(side, tool);
    for (size_t i = 0U; i < sizeof tables / sizeof tables[0]; ++i) {
        char path[CP_PATH_CAP];
        size_t length = 0U;
        if (!cp_side_has_file(side, tables[i])) {
            continue;
        }
        if (!cp_path_join(path, side->directory, tables[i])
            || cp_project_read_bounded(side->directory, path, c->text,
                                       sizeof c->text - 1U, &length)
                != CP_READ_OK) {
            return refuse(c, CP_STATUS_INPUT, "unreadable_project",
                          "A library table of the copy cannot be read.");
        }
        cp_project_table(project, kinds[i], c->text, length, &side->files);
    }
    return true;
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
    if (!cp_erc_settings(c->text, length, &side->snapshot, &c->erc_work,
                         &c->error)) {
        return false;
    }
    cp_project_read(&c->states.objects.project, c->text, length,
                    &c->erc_work.pull);
    return read_libraries(c, side);
}

static bool run_rules(CpCheck *c, CpCheckSide *side, const char *output)
{
    char name[CP_NAME_CAP];
    size_t length = 0U;
    const bool good = (bool)(cp_side_output(side, output, ".json", name)
        && complete_sheets(c, side)
        && cp_kicad_rules(&c->kicad, side->schematic, name, c->text,
                          sizeof c->text, &length, &c->error));
    return (bool)(restore_sheets(c, side) && good
        && cp_erc_read(c->text, length, c->kicad.tool.version,
                       &side->snapshot, &c->erc_work, &c->error));
}

/* Findings */

static bool refuse_sheet(CpCheck *c, const char *reason, const char *file, // NOLINT(bugprone-easily-swappable-parameters)
                         const char *problem)
{
    char message[CP_ERROR_CAP];
    CpText text;
    cp_text_init(&text, message, sizeof message);
    cp_text_add(&text, "The sheet ");
    cp_text_add(&text, file);
    cp_text_add(&text, problem);
    return refuse(c, CP_STATUS_INPUT, reason,
                  text.failed ? "A sheet file has too many objects for the names of its nets, or it cannot be read."
                              : message);
}

/* KiCad takes the second name of a net at random, so without the names the
 * finding would stay random. With two names on the sheet it has no choice. The
 * reader counts the names also in a sheet that is over a limit for its objects,
 * but not after a definition or a text that does not fit. */
static bool read_names(CpCheck *c, const char *file, size_t length, bool *use)
{
    CpRvMap *map = &c->names.map;
    const CpKlibStatus status = cp_rv_names_read(map, c->context->sheet_buffer,
                                                 length);
    *use = (bool)(status == CP_KLIB_OK);
    if (*use || (status == CP_KLIB_LIMIT && map->name_count == 2U)) {
        return true;
    }
    if (status == CP_KLIB_LIMIT) {
        return refuse_sheet(c, "limit_exceeded", file, map->name_count > 0U
            ? " has a net with two or more names, and more than 16384 connected objects, 16384 instances of its symbols and sheets, or 32768 pins. KiCad takes the second name at random."
            : " has a net with two or more names, and too many or too large objects or definitions of symbols. KiCad takes the second name at random.");
    }
    return refuse_sheet(c, "malformed_sheet", file,
        " has a net with two or more names, and its objects cannot be read.");
}

/* Read a sheet file of the copy to the buffer. */
static bool read_sheet(CpCheck *c, const CpCheckSide *side, const char *file,
                       size_t *length)
{
    char path[CP_PATH_CAP];
    return (bool)((cp_path_join(path, side->directory, file)
                   && cp_project_read_bounded(side->directory, path,
                                              c->context->sheet_buffer,
                                              (size_t)CP_MAX_SHEET_BYTES,
                                              length) == CP_READ_OK)
                  || refuse(c, CP_STATUS_INPUT, "unreadable_sheet",
                            "A sheet file of the copy cannot be read."));
}

/* The nets of one sheet file. The second step is for the nets that are on more
 * sheets. An UUID that only the save of an upgrade added says nothing. */
static bool read_nets(CpCheck *c, const CpCheckSide *side, const char *file, // NOLINT(bugprone-easily-swappable-parameters)
                      bool second)
{
    const CpNetSheet sheet = {&side->snapshot, &c->names.map, &c->marks[1],
                              &c->places, 0U};
    size_t length = 0U;
    if (!cp_side_marks(c, source_of(c, side, file), file, &c->marks[1])
        || !read_sheet(c, side, file, &length)) {
        return false;
    }
    cp_findings_text(&c->states, file, c->context->sheet_buffer, length,
                     second);
    if (cp_rv_names_read(&c->names.map, c->context->sheet_buffer, length)
        != CP_KLIB_OK) {
        cp_members_lose(&c->members, &side->snapshot, file);
        cp_findings_lose(&c->states);
        return true;
    }
    cp_net_read_places(&sheet);
    if (cp_members_need(&c->members, &side->snapshot, file, second)) {
        cp_members_sheet(&c->members, &sheet, file, second);
    }
    cp_findings_read(&c->states, &sheet, file, second);
    return true;
}

static bool read_all_nets(CpCheck *c, const CpCheckSide *side, bool second)
{
    for (size_t i = 0U; i < c->file_count; ++i) {
        if (!read_nets(c, side, c->files[i], second)) {
            return false;
        }
    }
    return true;
}

static bool settle_nets(CpCheck *c, CpCheckSide *side)
{
    cp_members_start(&c->members, &side->snapshot);
    cp_findings_start(&c->states, &side->snapshot);
    const bool need = cp_findings_need(&c->states);
    if (need && !read_all_nets(c, side, false)) {
        return false;
    }
    cp_members_join(&c->members, &side->snapshot);
    cp_findings_join(&c->states, &side->snapshot);
    if (need && !read_all_nets(c, side, true)) {
        return false;
    }
    cp_findings_finish(&c->states, &side->snapshot);
    cp_members_finish(&c->members, &side->snapshot);
    return true;
}

static bool settle_names(CpCheck *c, CpCheckSide *side)
{
    CpSnapshot *s = &side->snapshot;
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        const char *sheet = cp_snap_text(s, s->sheets[i].path);
        const char *file = cp_snap_text(s, s->sheets[i].file);
        size_t length = 0U;
        bool use = false;
        if (!cp_net_names_has(s, sheet)) {
            continue;
        }
        if (!read_sheet(c, side, file, &length)
            || !read_names(c, file, length, &use)) {
            return false;
        }
        if (use) {
            cp_net_names_settle(&c->names, s, sheet);
        }
    }
    return true;
}

static void find_items(CpCheck *c, const CpSnapshot *s)
{
    for (size_t i = 0U; i < s->item_count; ++i) {
        c->item_known[i] = (bool)(c->item_known[i]
            || cp_marks_has_id(&c->marks[1],
                               cp_snap_text(s, s->items[i].uuid)));
    }
}

/* KiCad makes a new random UUID for an object that has none in the file. Such
 * a UUID says nothing, so the position identifies the item. The save of an
 * upgrade writes these UUIDs, so the files of the source decide. */
static bool settle_items(CpCheck *c, CpCheckSide *side)
{
    CpSnapshot *s = &side->snapshot;
    cp_pins_settle(&c->pins, s);
    for (size_t i = 0U; i < s->item_count; ++i) {
        c->item_known[i] = false;
    }
    for (size_t i = 0U; i < c->file_count; ++i) {
        if (!cp_side_marks(c, source_of(c, side, c->files[i]), c->files[i],
                           &c->marks[1])) {
            return false;
        }
        find_items(c, s);
    }
    for (size_t i = 0U; i < s->item_count; ++i) {
        s->items[i].uuid = c->item_known[i] ? s->items[i].uuid : 0U;
    }
    return true;
}

bool cp_side_rules(CpCheck *c, CpCheckSide *side, const char *output)
{
    if (!read_settings(c, side) || !run_rules(c, side, output)
        || !settle_nets(c, side) || !settle_names(c, side)
        || !settle_items(c, side)) {
        return false;
    }
    if (side->snapshot.overflow) {
        return refuse(c, CP_STATUS_INPUT, "limit_exceeded",
                      "The findings of the rules check exceed a documented budget.");
    }
    cp_findings_explain(&side->snapshot, c->text, sizeof c->text);
    cp_order_findings(&side->snapshot, &c->compare_work);
    return true;
}
