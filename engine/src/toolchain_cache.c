#include <string.h>
#include "platform/platform.h"
#include "text.h"
#include "toolchain_cache.h"

/* The first file is the executable. Then there are the table and the sample of
 * the symbols, and those of the footprints. */
enum { EXECUTABLE = 0, SYMBOLS = 1, FOOTPRINTS = 3 };

typedef struct {
    size_t start;
    size_t length;
    bool present;
} KeptFile;

typedef struct {
    CpCandidate result;
    KeptFile files[CP_CACHE_FILES];
} Entry;

typedef struct {
    Entry entries[CP_MAX_CANDIDATES];
    size_t count;
    char bytes[CP_CACHE_TEXT_BYTES];
    size_t used;
    /* The value of used before the identity in progress. */
    size_t mark;
    char step[CP_CACHE_STEP];
    bool on;
    /* The entry at count has the identity of the installation in progress. */
    bool watched;
    size_t checked;
    size_t reused;
} Cache;

/* One process runs one operation at a time. */
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
static Cache cache;

void cp_toolchain_cache_use(bool on)
{
    cache.on = on;
    cache.watched = false;
    if (on) {
        cache.checked = 0U;
        cache.reused = 0U;
    }
}

bool cp_toolchain_cache_on(void)
{
    return cache.on;
}

void cp_toolchain_cache_forget(void)
{
    cache.count = 0U;
    cache.used = 0U;
    cache.watched = false;
}

void cp_toolchain_cache_counts(size_t *checked, size_t *reused) // NOLINT(bugprone-easily-swappable-parameters)
{
    *checked = cache.checked;
    *reused = cache.reused;
}

/* The paths of the five files. A file without a path has an empty text. */
static void list_paths(const CpCandidate *c,
                       char paths[CP_CACHE_FILES][CP_PATH_CAP])
{
    for (size_t i = 0U; i < (size_t)CP_CACHE_FILES; ++i) {
        paths[i][0] = '\0';
    }
    if (!cp_copy(paths[EXECUTABLE], CP_PATH_CAP, c->path)) {
        paths[EXECUTABLE][0] = '\0';
    }
    if (c->library_root[0] == '\0') {
        return;
    }
    if (!cp_adapter_symbol_paths(c->library_root, paths[SYMBOLS],
                                 paths[SYMBOLS + 1])) {
        paths[SYMBOLS][0] = '\0';
    }
    if (!cp_adapter_footprint_paths(c->library_root, paths[FOOTPRINTS],
                                    paths[FOOTPRINTS + 1])) {
        paths[FOOTPRINTS][0] = '\0';
    }
}

/* Compare the file with the kept bytes, step by step. */
static bool same_file(const char *path, const char *bytes, size_t length) // NOLINT(bugprone-easily-swappable-parameters)
{
    CpPlatformFile file;
    if (path[0] == '\0' || cp_platform_file_open(&file, NULL, path)
        != CP_FILE_OK) {
        return false;
    }
    size_t at = 0U;
    size_t got = 1U;
    bool same = true;
    for (size_t i = 0U; i <= length + 1U && same && got > 0U; ++i) {
        same = (bool)(cp_platform_file_read(&file, cache.step,
                                            sizeof cache.step, &got)
                          == CP_FILE_OK
                      && got <= length - at
                      && (got == 0U || memcmp(cache.step, &bytes[at], got) == 0));
        at += same ? got : 0U;
    }
    return (bool)(cp_platform_file_close(&file) && same && at == length);
}

static bool same_identity(const Entry *entry, const CpCandidate *c)
{
    char paths[CP_CACHE_FILES][CP_PATH_CAP];
    list_paths(c, paths);
    for (size_t i = 0U; i < (size_t)CP_CACHE_FILES; ++i) {
        const KeptFile *f = &entry->files[i];
        if (f->present
            && !same_file(paths[i], &cache.bytes[f->start], f->length)) {
            return false;
        }
    }
    return true;
}

static bool same_paths(const CpCandidate *left, const CpCandidate *right)
{
    return (bool)(cp_text_is(left->launch_path, right->launch_path)
        && cp_text_is(left->path, right->path)
        && cp_text_is(left->library_root, right->library_root)
        && cp_text_is(left->source, right->source)
        && left->explicit_setting == right->explicit_setting
        && left->exists == right->exists);
}

/* The bytes of a removed entry stay in the list until it is full. */
static void drop(size_t index)
{
    for (size_t i = index + 1U; i < cache.count; ++i) {
        cache.entries[i - 1U] = cache.entries[i];
    }
    cache.count--;
}

bool cp_toolchain_cache_take(CpCandidate *candidate)
{
    if (!cache.on) {
        return false;
    }
    for (size_t i = 0U; i < cache.count; ++i) {
        if (!same_paths(&cache.entries[i].result, candidate)) {
            continue;
        }
        if (same_identity(&cache.entries[i], candidate)) {
            *candidate = cache.entries[i].result;
            cache.reused++;
            return true;
        }
        drop(i);
        break;
    }
    cache.checked++;
    return false;
}

/* Append the bytes of one file. */
static void read_kept(const char *path, size_t limit, KeptFile *kept)
{
    CpPlatformFile file;
    kept->present = false;
    kept->start = cache.used;
    kept->length = 0U;
    if (path[0] == '\0' || cp_platform_file_open(&file, NULL, path)
        != CP_FILE_OK) {
        return;
    }
    const size_t space = sizeof cache.bytes - cache.used;
    const size_t cap = limit < space ? limit : space;
    size_t got = 1U;
    bool good = true;
    for (size_t i = 0U; i <= cap && good && got > 0U && kept->length < cap;
         ++i) {
        good = (bool)(cp_platform_file_read(&file,
            &cache.bytes[kept->start + kept->length], cap - kept->length, &got)
            == CP_FILE_OK);
        kept->length += good ? got : 0U;
    }
    /* A file that fills the space can be longer, so it is not complete. */
    if (cp_platform_file_close(&file) && good && kept->length < cap) {
        kept->present = true;
        cache.used += kept->length;
    }
}

/* Only a program file is an identity. */
static bool is_program(const KeptFile *file)
{
    static const unsigned char marks[4][4] = {{0x7FU, 'E', 'L', 'F'},
        {'M', 'Z', 0U, 0U}, {0xCFU, 0xFAU, 0xEDU, 0xFEU},
        {0xCAU, 0xFEU, 0xBAU, 0xBEU}};
    if (!file->present || file->length < 4U) {
        return false;
    }
    for (size_t i = 0U; i < 4U; ++i) {
        const size_t size = i == 1U ? 2U : 4U;
        if (memcmp(&cache.bytes[file->start], marks[i], size) == 0) {
            return true;
        }
    }
    return false;
}

void cp_toolchain_cache_watch(const CpCandidate *candidate)
{
    cache.watched = false;
    if (!cache.on || !candidate->exists) {
        return;
    }
    if (cache.count >= (size_t)CP_MAX_CANDIDATES
        || cache.used > sizeof cache.bytes / 2U) {
        cp_toolchain_cache_forget();
    }
    char paths[CP_CACHE_FILES][CP_PATH_CAP];
    Entry *entry = &cache.entries[cache.count];
    cache.mark = cache.used;
    list_paths(candidate, paths);
    for (size_t i = 0U; i < (size_t)CP_CACHE_FILES; ++i) {
        read_kept(paths[i], i == (size_t)EXECUTABLE
            ? (size_t)CP_CACHE_EXECUTABLE_BYTES
            : (size_t)CP_MAX_SAMPLE_BYTES + 1U, &entry->files[i]);
    }
    cache.watched = is_program(&entry->files[EXECUTABLE]);
    if (!cache.watched) {
        cache.used = cache.mark;
    }
}

/* A failed or stopped call can succeed the next time. */
static bool finished(const Entry *entry, const CpCandidate *c)
{
    if (c->probe_failed || c->timed_out || c->exact_build[0] == '\0') {
        return false;
    }
    bool present = true;
    for (size_t i = (size_t)SYMBOLS; i < (size_t)CP_CACHE_FILES; ++i) {
        present = (bool)(present && entry->files[i].present);
    }
    return (bool)(!c->supported
        || (present && c->libraries_checked && c->symbols.status == CP_LIB_OK
            && c->footprints.status == CP_LIB_OK));
}

void cp_toolchain_cache_keep(const CpCandidate *candidate)
{
    Entry *entry = &cache.entries[cache.count % (size_t)CP_MAX_CANDIDATES];
    if (!cache.on || !cache.watched) {
        return;
    }
    cache.watched = false;
    if (finished(entry, candidate) && same_identity(entry, candidate)) {
        entry->result = *candidate;
        cache.count++;
    } else {
        /* Its bytes must not fill the list and remove the other entries. */
        cache.used = cache.mark;
    }
}
