#include "handoff_internal.h"
#include "text.h"

/* The names in a package. A person can open the package on another system, so a
 * name that is good on this system only is refused. */

static char lower(char c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
}

bool cp_handoff_starts_as(const char *text, const char *word, size_t *end) // NOLINT(bugprone-easily-swappable-parameters)
{
    size_t i = 0U;
    while (word[i] != '\0' && lower(text[i]) == lower(word[i])) {
        i++;
    }
    *end = i;
    return (bool)(word[i] == '\0');
}

bool cp_handoff_is_derived(const char *path)
{
    static const char *const names[] = {CP_HANDOFF_LIST, CP_HANDOFF_PAGE,
        CP_HANDOFF_MATRIX, CP_HANDOFF_DRAFT};
    bool found = false;
    for (size_t i = 0U; i < sizeof names / sizeof names[0]; ++i) {
        size_t end = 0U;
        found = (bool)(found || (cp_handoff_starts_as(path, names[i], &end)
                                 && (path[end] == '\0' || path[end] == '/')));
    }
    return found;
}

/* Portable names */

/* The word is all of the name, or the name has one digit after it. */
static bool is_word(const char *name, size_t length, const char *word, // NOLINT(bugprone-easily-swappable-parameters)
                    bool digit)
{
    size_t end = 0U;
    if (!cp_handoff_starts_as(name, word, &end)) {
        return false;
    }
    return digit ? (bool)(length == end + 1U && name[end] >= '0'
                          && name[end] <= '9')
                 : (bool)(length == end);
}

/* Windows gives these names to devices, also with an extension. */
static bool is_device(const char *name, size_t length)
{
    size_t stem = 0U;
    while (stem < length && name[stem] != '.') {
        stem++;
    }
    while (stem > 0U && name[stem - 1U] == ' ') {
        stem--;
    }
    return (bool)(is_word(name, stem, "con", false)
                  || is_word(name, stem, "prn", false)
                  || is_word(name, stem, "aux", false)
                  || is_word(name, stem, "nul", false)
                  || is_word(name, stem, "com", true)
                  || is_word(name, stem, "lpt", true));
}

static bool is_special(char c)
{
    return (bool)(c == '<' || c == '>' || c == ':' || c == '"' || c == '|'
                  || c == '?' || c == '*' || c == '\\'
                  || (unsigned char)c < 0x20U);
}

bool cp_handoff_name_ok(const char *path)
{
    size_t start = 0U;
    for (size_t i = 0U; i < (size_t)CP_SHEET_FILE_CAP; ++i) {
        const char c = path[i];
        if (is_special(c) && c != '\0') {
            return false;
        }
        if (c != '\0' && c != '/') {
            continue;
        }
        if (i == start || path[i - 1U] == '.' || path[i - 1U] == ' '
            || is_device(&path[start], i - start)) {
            return false;
        }
        if (c == '\0') {
            return true;
        }
        start = i + 1U;
    }
    return false;
}

static bool is_end(char c)
{
    return (bool)(c == '\0' || c == '/');
}

/* True if a name in both paths, at the same place, differs only in capital
 * letters. The names before it are the same without capital letters. */
static bool clash(const char *left, const char *right)
{
    bool same = true;
    for (size_t i = 0U; i < (size_t)CP_SHEET_FILE_CAP; ++i) {
        const bool ends = (bool)(is_end(left[i]) && is_end(right[i]));
        if (ends && !same) {
            return true;
        }
        if (left[i] == '\0' || lower(left[i]) != lower(right[i])) {
            return false;
        }
        same = (bool)(same && left[i] == right[i]);
    }
    return false;
}

bool cp_handoff_name_clashes(const CpHandoffFiles *files, const char *path)
{
    size_t i = 0U;
    while (i < files->count && !clash(files->files[i].path, path)) {
        i++;
    }
    return (bool)(i < files->count);
}
