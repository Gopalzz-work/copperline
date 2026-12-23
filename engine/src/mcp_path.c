#include "mcp_path.h"
#include "platform/platform.h"
#include "text.h"

static bool refuse(CpError *error, const char *reason, const char *message) // NOLINT(bugprone-easily-swappable-parameters)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Use a relative path below the server root, with \"/\" between the names.");
    return false;
}

static char upper(char c)
{
    return (char)((c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c);
}

static bool same_name(const char *name, size_t length, const char *word)
{
    size_t i = 0U;
    while (i < length && word[i] != '\0' && upper(name[i]) == word[i]) {
        i++;
    }
    return (bool)(i == length && word[i] == '\0');
}

/* Windows gives these names to devices, also with an extension. */
static bool device_name(const char *name, size_t length)
{
    static const char *const words[] = {"CON", "PRN", "AUX", "NUL", "CLOCK$",
                                        "CONIN$", "CONOUT$"};
    size_t stem = 0U;
    while (stem < length && name[stem] != '.') {
        stem++;
    }
    while (stem > 0U && name[stem - 1U] == ' ') {
        stem--;
    }
    for (size_t i = 0U; i < sizeof words / sizeof words[0]; ++i) {
        if (same_name(name, stem, words[i])) {
            return true;
        }
    }
    return (bool)(stem == 4U && name[3] >= '0' && name[3] <= '9'
                  && (same_name(name, 3U, "COM") || same_name(name, 3U, "LPT")));
}

static bool component_ok(const char *name, size_t length, CpError *error)
{
    if (length == 0U) {
        return refuse(error, "invalid_path",
            "The path has an empty name between two separators.");
    }
    if (length == 2U && name[0] == '.' && name[1] == '.') {
        return refuse(error, "path_escape",
            "The path leaves the server root with \"..\".");
    }
    if (length >= (size_t)CP_NAME_CAP) {
        return refuse(error, "limit_exceeded",
            "A name in the path is longer than 127 bytes.");
    }
    if (name[length - 1U] == '.' || name[length - 1U] == ' ') {
        return refuse(error, "invalid_path",
            "A name in the path is \".\" or ends with a dot or a space.");
    }
    if (device_name(name, length)) {
        return refuse(error, "invalid_path",
            "A name in the path is a reserved device name.");
    }
    return true;
}

static bool syntax_ok(const char *path, CpError *error)
{
    if (!cp_platform_path_ok(path)) {
        return refuse(error, "invalid_path",
            "The path is empty, too long or has unsupported characters.");
    }
    if (path[0] == '/') {
        return refuse(error, "path_escape", "The path is absolute.");
    }
    size_t start = 0U;
    size_t at = 0U;
    for (; path[at] != '\0'; ++at) {
        if (path[at] == '\\' || path[at] == ':') {
            return refuse(error, "path_escape",
                "The path has a backslash or a colon. Drive, stream, UNC and device paths are refused.");
        }
        if (path[at] != '/') {
            continue;
        }
        if (!component_ok(&path[start], at - start, error)) {
            return false;
        }
        start = at + 1U;
    }
    return component_ok(&path[start], at - start, error);
}

/* Refuse a link at root/partial. Set more when the entry is a directory. */
static bool step_ok(const char *root, const char *partial, // NOLINT(bugprone-easily-swappable-parameters)
                    bool *more, CpError *error)
{
    char step[CP_PATH_CAP] = {0};
    if (!cp_path_join(step, root, partial)) {
        return refuse(error, "limit_exceeded", "The path is too long.");
    }
    CpEntryKind kind = cp_platform_entry_kind(step);
    if (kind == CP_ENTRY_LINK) {
        return refuse(error, "path_escape",
            "The path has a symbolic link or a junction.");
    }
    *more = (bool)(kind == CP_ENTRY_DIR);
    return true;
}

/* Refuse each link between the root and the last name. */
static bool links_ok(const char *root, const char *relative, // NOLINT(bugprone-easily-swappable-parameters)
                     CpError *error)
{
    char partial[CP_PATH_CAP] = {0};
    for (size_t i = 0U; i < (size_t)CP_PATH_CAP - 1U; ++i) {
        bool more = true;
        if ((relative[i] == '/' || relative[i] == '\0')
            && !step_ok(root, partial, &more, error)) {
            return false;
        }
        if (relative[i] == '\0' || !more) {
            return true;
        }
        partial[i] = relative[i];
    }
    return refuse(error, "limit_exceeded", "The path is too long.");
}

bool cp_mcp_path_resolve(const char *root, const char *relative,
                         char out[CP_PATH_CAP], CpError *error)
{
    if (root == NULL || relative == NULL || out == NULL || error == NULL) {
        return false;
    }
    if (cp_text_is(relative, ".")) {
        return (bool)(cp_copy(out, CP_PATH_CAP, root)
                      || refuse(error, "limit_exceeded", "The path is too long."));
    }
    if (!syntax_ok(relative, error) || !links_ok(root, relative, error)) {
        return false;
    }
    if (!cp_path_join(out, root, relative)) {
        return refuse(error, "limit_exceeded", "The path is too long.");
    }
    return true;
}
