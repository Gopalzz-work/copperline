#include "fab.h"
#include "text.h"

/* The starts of the lines where KiCad writes the time of the export. Only the
 * time in such a line is left out of the comparison. */
static const char *const dates[] = {
    "%TF.CreationDate,", "; #@! TF.CreationDate,", "G04 #@! TF.CreationDate,",
    "G04 Created by KiCad", "; DRILL file", "\"CreationDate\"", "/CreationDate", "/ModDate",
    "FILE_NAME("};

static bool starts_with(const char *line, size_t len, const char *word)
{
    size_t i = 0U;
    while (i < len && word[i] != '\0' && line[i] == word[i]) {
        i++;
    }
    return (bool)(word[i] == '\0');
}

static bool has_date(const char *line, size_t len)
{
    size_t start = 0U;
    while (start < len && (line[start] == ' ' || line[start] == '\t')) {
        start++;
    }
    for (size_t i = 0U; i < sizeof dates / sizeof dates[0]; ++i) {
        if (starts_with(line + start, len - start, dates[i])) {
            return true;
        }
    }
    return false;
}

static bool is_one_of(char c, const char *letters)
{
    size_t i = 0U;
    while (letters[i] != '\0' && letters[i] != c) {
        i++;
    }
    return (bool)(letters[i] != '\0');
}

/* Go over count digits. Return false when there are fewer. */
static bool digits(const char *text, size_t len, size_t *pos, size_t count)
{
    size_t i = 0U;
    while (i < count && *pos < len && is_one_of(text[*pos], "0123456789")) {
        (*pos)++;
        i++;
    }
    return (bool)(i == count);
}

/* The length of a time such as 2026-12-23T09:08:49+00:00, or 0. The PDF format
 * has other characters between the numbers, or none. */
static size_t time_length(const char *text, size_t len)
{
    size_t pos = 0U;
    bool ok = digits(text, len, &pos, 4U);
    for (size_t i = 0U; i < 5U && ok; ++i) {
        pos += pos < len && is_one_of(text[pos], "-:T ") ? 1U : 0U;
        ok = digits(text, len, &pos, 2U);
    }
    if (!ok) {
        return 0U;
    }
    if (pos < len && is_one_of(text[pos], "+-")) {
        size_t zone = pos + 1U;
        bool hours = digits(text, len, &zone, 2U);
        zone += hours && zone < len && is_one_of(text[zone], ":'") ? 1U : 0U;
        pos = hours && digits(text, len, &zone, 2U) ? zone : pos;
    } else {
        pos += pos < len && text[pos] == 'Z' ? 1U : 0U;
    }
    return pos;
}

/* Add a line to the hash without its first time. */
static void hash_dated(CpSha256 *hash, const char *line, size_t len)
{
    for (size_t i = 0U; i < len; ++i) {
        size_t time = time_length(line + i, len - i);
        if (time > 0U) {
            cp_sha256_update(hash, line, i);
            cp_sha256_update(hash, "<time>", 6U);
            cp_sha256_update(hash, line + i + time, len - i - time);
            return;
        }
    }
    cp_sha256_update(hash, line, len);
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
        if (has_date(&work->text[start], pos - start)) {
            hash_dated(&hash, &work->text[start], pos - start);
        } else {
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
            "A package is not a directory with at most 128 files, or a file is empty, larger than 64 MiB or not of its type.",
            "Compare two complete packages.");
    }
    return ok;
}

static void add(CpFabSame *same, const char *name, CpFabCode code)
{
    if (same->count < sizeof same->differences / sizeof same->differences[0]
        && cp_copy(same->differences[same->count].name, (size_t)CP_NAME_CAP, name)) {
        same->differences[same->count].code = code;
        same->differences[same->count].picture = false;
        same->count++;
    }
}

/* Each picture of KiCad 10 has other pixels, also of the same board. So another
 * content of a picture says nothing about the board. */
static void add_content(CpFabSame *same, const CpFabFile *file)
{
    add(same, file->name, CP_FAB_CONTENT_DIFFERS);
    if (file->role == CP_FAB_ROLE_PICTURE && same->count > 0U) {
        same->differences[same->count - 1U].picture = true;
        same->pictures++;
        same->compared--;
    }
}

bool cp_fab_same_package(CpFabWork *work, const char *left, const char *right,
                         CpFabSame *same, CpError *error)
{
    same->count = 0U;
    same->compared = 0U;
    same->pictures = 0U;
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
            add_content(same, file);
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
