#include "check.h"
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

/* The finding of a sheet that cannot be read would stay random, so it is an
 * error. */
static bool read_names(CpCheck *c, size_t length)
{
    const CpKlibStatus status = cp_rv_names_read(&c->names.map,
                                                 c->context->sheet_buffer,
                                                 length);
    if (status == CP_KLIB_LIMIT) {
        return refuse(c, CP_STATUS_INPUT, "limit_exceeded",
                      "The names of a sheet file exceed a documented budget of the check.");
    }
    return (bool)(status == CP_KLIB_OK
                  || refuse(c, CP_STATUS_INPUT, "malformed_sheet",
                            "The names of a sheet file cannot be read."));
}

static bool settle_names(CpCheck *c, CpCheckSide *side)
{
    CpSnapshot *s = &side->snapshot;
    for (size_t i = 0U; i < s->sheet_count; ++i) {
        const char *sheet = cp_snap_text(s, s->sheets[i].path);
        char path[CP_PATH_CAP];
        size_t length = 0U;
        if (!cp_net_names_has(s, sheet)) {
            continue;
        }
        if (!cp_path_join(path, side->directory,
                          cp_snap_text(s, s->sheets[i].file))
            || cp_project_read_bounded(side->directory, path,
                                       c->context->sheet_buffer,
                                       (size_t)CP_MAX_SHEET_BYTES, &length)
                != CP_READ_OK) {
            return refuse(c, CP_STATUS_INPUT, "unreadable_sheet",
                          "A sheet file of the copy cannot be read.");
        }
        if (!read_names(c, length)) {
            return false;
        }
        cp_net_names_settle(&c->names, s, sheet);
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

/* KiCad reports a symbol that is off the grid at one of its pins. If this pin
 * is not certain, the UUID and the place of the symbol identify the finding. A symbol without a
 * UUID has its place only.
 * Each unit of a part is a symbol with its own UUID. In another finding, the
 * place of the pin is certain, but the UUID can be that of the other pin with
 * the same number. */
static void settle_place(CpCheck *c, CpSnapshot *s, CpSnapItem *item,
                         bool off_grid)
{
    const CpPinPlace *place = cp_pins_place(&c->pins,
                                            cp_snap_text(s, item->uuid));
    if (place == NULL) {
        return;
    }
    if (off_grid) {
        item->uuid = cp_snap_store(s, place->symbol);
        item->x = place->x;
        item->y = place->y;
    } else if (place->twice) {
        item->uuid = 0U;
    }
}

static void settle_places(CpCheck *c, CpSnapshot *s)
{
    for (size_t i = 0U; i < s->finding_count; ++i) {
        const CpSnapFinding *finding = &s->findings[i];
        const bool off_grid = cp_text_is(cp_snap_text(s, finding->rule),
                                         "endpoint_off_grid");
        for (size_t k = 0U; k < finding->items.count; ++k) {
            settle_place(c, s, &s->items[finding->items.start + k], off_grid);
        }
    }
}

/* KiCad makes a new random UUID for an object that has none in the file. Such
 * a UUID says nothing, so the position identifies the item. The save of an
 * upgrade writes these UUIDs, so the files of the source decide. */
static bool settle_items(CpCheck *c, CpCheckSide *side)
{
    CpSnapshot *s = &side->snapshot;
    settle_places(c, s);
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
        || !settle_names(c, side) || !settle_items(c, side)) {
        return false;
    }
    if (side->snapshot.overflow) {
        return refuse(c, CP_STATUS_INPUT, "limit_exceeded",
                      "The findings of the rules check exceed a documented budget.");
    }
    cp_order_findings(&side->snapshot, &c->compare_work);
    return true;
}
