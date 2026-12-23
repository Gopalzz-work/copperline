#include "fab.h"
#include "text.h"

/* Parts of lines that KiCad writes with the time of the export. Such a line is
 * left out of the comparison. */
static const char *const dates[] = {
    "TF.CreationDate,", "G04 Created by KiCad", "; DRILL file", "\"CreationDate\"",
    "/CreationDate", "/ModDate", "FILE_NAME("};

static bool starts_with(const char *line, size_t len, const char *word)
{
    size_t i = 0U;
    while (i < len && word[i] != '\0' && line[i] == word[i]) {
        i++;
    }
    return (bool)(word[i] == '\0');
}

static bool date_at(const char *line, size_t len)
{
    for (size_t i = 0U; i < sizeof dates / sizeof dates[0]; ++i) {
        if (starts_with(line, len, dates[i])) {
            return true;
        }
    }
    return false;
}

static bool has_date(const char *line, size_t len)
{
    for (size_t i = 0U; i < len; ++i) {
        if (date_at(line + i, len - i)) {
            return true;
        }
    }
    return false;
}

static bool content_hash(CpFabWork *work, size_t file, char out[CP_SHA256_CAP])
{
    size_t len = 0U;
    size_t pos = 0U;
    CpSha256 hash;
    if (!cp_fab_file_load(&work->files, file, work->text, &len)) {
        return false;
    }
    cp_sha256_init(&hash);
    while (pos < len) {
        size_t start = pos;
        while (pos < len && work->text[pos] != '\n') {
            pos++;
        }
        pos += pos < len ? 1U : 0U;
        if (!has_date(&work->text[start], pos - start)) {
            cp_sha256_update(&hash, &work->text[start], pos - start);
        }
    }
    cp_sha256_final(&hash, out);
    return true;
}

/* Replace the hash of each file by the hash without its dates. */
static bool scan(CpFabWork *work, const char *directory, CpError *error)
{
    cp_fab_results_init(&work->results);
    bool ok = cp_fab_files_scan(&work->files, directory, work->text, &work->results);
    for (size_t i = 0U; i < work->files.count && ok; ++i) {
        ok = content_hash(work, i, work->files.files[i].sha256);
    }
    if (!ok) {
        cp_error_set(error, CP_STATUS_INPUT, "invalid_input", "unreadable_input",
            "A package is not a directory with at most 128 normal files of at most 64 MiB.",
            "Compare two complete packages.");
    }
    return ok;
}

static void add(CpFabSame *same, const char *name, CpFabCode code)
{
    if (same->count < sizeof same->differences / sizeof same->differences[0]
        && cp_copy(same->differences[same->count].name, (size_t)CP_NAME_CAP, name)) {
        same->differences[same->count].code = code;
        same->count++;
    }
}

bool cp_fab_same_package(CpFabWork *work, const char *left, const char *right,
                         CpFabSame *same, CpError *error)
{
    same->count = 0U;
    same->compared = 0U;
    if (!scan(work, left, error)) {
        return false;
    }
    work->other_files = work->files;
    if (!scan(work, right, error)) {
        return false;
    }
    for (size_t i = 0U; i < work->other_files.count; ++i) {
        const CpFabFile *file = &work->other_files.files[i];
        size_t other = cp_fab_file_named(&work->files, file->name);
        /* The record has the hashes of the files, with their dates. */
        if (file->role == CP_FAB_ROLE_RECORD) {
            continue;
        }
        same->compared++;
        if (other == (size_t)CP_FAB_MAX_FILES) {
            add(same, file->name, CP_FAB_MISSING_FILE);
        } else if (!cp_text_is(file->sha256, work->files.files[other].sha256)) {
            add(same, file->name, CP_FAB_CONTENT_DIFFERS);
        }
    }
    for (size_t i = 0U; i < work->files.count; ++i) {
        const CpFabFile *file = &work->files.files[i];
        if (file->role != CP_FAB_ROLE_RECORD
            && cp_fab_file_named(&work->other_files, file->name) == (size_t)CP_FAB_MAX_FILES) {
            add(same, file->name, CP_FAB_UNEXPECTED_FILE);
        }
    }
    return true;
}
