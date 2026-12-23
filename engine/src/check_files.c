#include "check.h"
#include <string.h>
#include "library_convert.h"
#include "text.h"

/* The files of the source and of the upgraded copy. KiCad writes each sheet in
 * another form when the format changes. Such a file is format_only if none of
 * its objects and values has a difference, and if this KiCad writes the same
 * bytes from the source. The last rule also finds a change that no list has,
 * for example of a drawing or of a cached symbol. */

static bool ends_with(const char *text, const char *suffix) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t length = 0U;
    size_t tail = 0U;
    while (text[length] != '\0') {
        length++;
    }
    while (suffix[tail] != '\0') {
        tail++;
    }
    return (bool)(length >= tail && cp_text_is(&text[length - tail], suffix));
}

/* True when path names an object of this sheet, and not of a sheet below. */
static bool is_in_sheet(const char *path, const char *sheet) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t at = 0U;
    while (sheet[at] != '\0' && path[at] == sheet[at]) {
        at++;
    }
    if (sheet[at] != '\0' || (path[at] != '\0' && path[at] != '/')) {
        return false;
    }
    at += path[at] == '/' ? 1U : 0U;
    while (path[at] != '\0' && path[at] != '/') {
        at++;
    }
    return (bool)(path[at] == '\0');
}

static bool is_in_file(const CpSnapshot *s, const char *path, // NOLINT(bugprone-easily-swappable-parameters)
                       const char *file)
{
    for (size_t k = 0U; k < s->sheet_count; ++k) {
        if (cp_text_is(cp_snap_text(s, s->sheets[k].file), file)
            && is_in_sheet(path, cp_snap_text(s, s->sheets[k].path))) {
            return true;
        }
    }
    return false;
}

/* True when a recorded difference is about an object of this file. */
static bool has_difference(const CpCheck *c, const char *file)
{
    const CpSnapshot *s = &c->sides[0].snapshot;
    if (c->comparison.count > c->comparison.stored) {
        return true;
    }
    for (size_t i = 0U; i < c->comparison.stored; ++i) {
        const CpDifference *item = &c->comparison.items[i];
        if (item->level == CP_LEVEL_BLOCKING && item->path[0] != '\0'
            && is_in_file(s, item->path, file)) {
            return true;
        }
    }
    return false;
}

static bool read_file(const CpCheckSide *side, const char *file, char *text, // NOLINT(bugprone-easily-swappable-parameters)
                      size_t *length)
{
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, side->directory, file)
                  && cp_project_read_bounded(side->directory, path, text,
                         (size_t)CP_CONVERT_MAX_BYTES, length) == CP_READ_OK);
}

/* The rule of the conversion of a local library also applies here. */
static bool same_library(CpCheck *c, const char *file)
{
    size_t before = 0U;
    size_t after = 0U;
    return (bool)(read_file(&c->sides[0], file, c->text, &before)
                  && read_file(&c->sides[1], file, c->other, &after)
                  && cp_library_same(c->text, before, c->other, after,
                                     &c->convert));
}

static bool read_sheet(const CpCheckSide *side, const char *file, char *text, // NOLINT(bugprone-easily-swappable-parameters)
                       size_t *length)
{
    char path[CP_PATH_CAP];
    return (bool)(cp_path_join(path, side->directory, file)
                  && cp_project_read_bounded(side->directory, path, text,
                         (size_t)CP_MAX_SHEET_BYTES, length) == CP_READ_OK);
}

/* The target is saved again already. This saves the copy of the source, so it
 * must be the last use of that copy. */
static CpDiffKind compare_saved(CpCheck *c, size_t index)
{
    const char *file = c->files[index];
    char *other = c->context->sheet_buffer;
    size_t before = 0U;
    size_t after = 0U;
    if (!cp_side_resave(c, &c->sides[0], file)
        || !read_sheet(&c->sides[0], file, c->text, &before)
        || !read_sheet(&c->sides[1], file, other, &after)) {
        return CP_DIFF_FILE_CHANGED;
    }
    if (before == after && memcmp(c->text, other, before) == 0) {
        return CP_DIFF_FILE_FORMAT;
    }
    /* KiCad gives a random identifier to an object without one, so two saves
     * of one file are not equal. */
    return c->ids_added[index] ? CP_DIFF_FILE_UNCONFIRMED
                               : CP_DIFF_FILE_CHANGED;
}

static CpDiffKind file_kind(CpCheck *c, const char *file)
{
    for (size_t i = 0U; i < c->file_count; ++i) {
        if (cp_text_is(c->files[i], file)) {
            return c->file_differs[i] || has_difference(c, file)
                ? CP_DIFF_FILE_CHANGED : compare_saved(c, i);
        }
    }
    return cp_text_is(file, "copperline-toolchain.json")
            || (ends_with(file, ".kicad_sym") && same_library(c, file))
        ? CP_DIFF_FILE_FORMAT : CP_DIFF_FILE_CHANGED;
}

static size_t find_file(const CpCopyList *files, const char *name)
{
    size_t i = 0U;
    while (i < files->count && !cp_text_is(files->names[i], name)) {
        i++;
    }
    return i;
}

static void compare_file(CpCheck *c, size_t index)
{
    const CpCopyList *left = &c->sides[0].files;
    const CpCopyList *right = &c->sides[1].files;
    const char *name = left->names[index];
    char before[32] = "";
    char after[32] = "";
    const size_t at = find_file(right, name);
    (void)cp_hash_format(before, left->hashes[index]);
    if (at == right->count) {
        (void)cp_compare_add(&c->comparison, CP_DIFF_FILE_MISSING, name, before,
                             NULL);
        return;
    }
    c->comparison.compared[CP_PART_FILES]++;
    if (left->hashes[index] != right->hashes[at]) {
        (void)cp_hash_format(after, right->hashes[at]);
        (void)cp_compare_add(&c->comparison, file_kind(c, name), name, before,
                             after);
    }
}

bool cp_check_files(CpCheck *c)
{
    if (c == NULL) {
        return false;
    }
    const CpCopyList *left = &c->sides[0].files;
    const CpCopyList *right = &c->sides[1].files;
    for (size_t i = 0U; i < left->count; ++i) {
        if (!cp_side_is_local_state(left->names[i])) {
            compare_file(c, i);
        }
    }
    for (size_t i = 0U; i < right->count; ++i) {
        const char *name = right->names[i];
        if (!cp_side_is_local_state(name)
            && !cp_text_is(name, "copperline-toolchain.json")
            && find_file(left, name) == left->count) {
            char hash[32] = "";
            (void)cp_hash_format(hash, right->hashes[i]);
            (void)cp_compare_add(&c->comparison, CP_DIFF_FILE_EXTRA, name, NULL,
                                 hash);
        }
    }
    return (bool)(c->error.status == CP_STATUS_OK);
}
