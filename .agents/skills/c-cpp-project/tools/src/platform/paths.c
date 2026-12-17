// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define EXT ".exe"
#define SEP ';'
#else
#define EXT ""
#define SEP ':'
#endif

bool printable(const char *s)
{
    if (!s || !*s) {
        return false;
    }
    for (size_t i = 0; i < CAP; ++i) {
        if (!s[i]) {
            return true;
        }
        if ((unsigned char)s[i] < 32U || (unsigned char)s[i] > 126U || s[i] == '"') {
            return false;
        }
    }
    return false;
}

bool absolute(const char *path)
{
    if (!path || !*path) {
        return false;
    }
#ifdef _WIN32
    return (bool)(path[1] == ':' && (path[2] == '/' || path[2] == '\\'));
#else
    return *path == '/';
#endif
}

bool within(const char *base, const char *file)
{
    if (!base || !*base || !file) {
        return false;
    }
    size_t n = strlen(base);
    return (bool)(strncmp(base, file, n) == 0 && (!file[n] || file[n] == '/' || base[n - 1U] == '/'));
}

static unsigned char lower(unsigned char c)
{
    return (unsigned char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

static bool matches(const char *path, bool prefix, const char *name)
{
    size_t length = strlen(name);
    for (size_t i = 0; i < length; ++i) {
        if (!path[i] || lower((unsigned char)name[i]) != lower((unsigned char)path[i])) {
            return false;
        }
    }
    return (bool)(prefix || !path[length] || path[length] == '/');
}

static const char *const names[] = {
    "third_party", "third-party", "thirdparty", "vendor", "external", "_deps", "deps",
    "node_modules", "vcpkg_installed", "build", "CMakeFiles", "generated", "out", ".pio",
    ".agents", ".pi", ".git"
};

static bool dependency(const char *file, size_t n, const char *part)
{
    for (size_t i = 0; i < sizeof names / sizeof names[0]; ++i) {
        if (matches(part, false, names[i])) {
            return true;
        }
    }
    if (matches(part, true, "cmake-build-")) {
        return true;
    }
    Path marker;
    if (n + sizeof "/.git" > CAP || !copy(marker, CAP, file)) {
        return false;
    }
    marker[n] = '\0';
    return (bool)(append(marker, "/.git") && file_state(marker) != 0);
}

/* Match components below the root, never a substring of an owned name. */
bool excluded(const Scope *scope, const char *root, const char *file)
{
    if (!within(root, file)) {
        return true;
    }
    const char *path = file + strlen(root);
    if (*path == '/') {
        ++path;
    }
    for (size_t i = 0; scope && i < scope->count; ++i) {
        if (matches(path, false, scope->paths[i])) {
            return true;
        }
    }
    for (const char *part = path; *part;) {
        const char *slash = strchr(part, '/');
        if (!slash) {
            break;
        }
        if (dependency(file, (size_t)(slash - file), part)) {
            return true;
        }
        part = slash + 1;
    }
    return false;
}

bool inside(Path result, const char *base, const char *name)
{
    Path path;
    return (bool)(result && name && !absolute(name) && join(path, base, name)
        && canonical(result, path) && within(base, result));
}

bool built_exe(Path out, const Run *r, const char *name)
{
    if (!out || !r || !name || !*name || !*r->build) {
        return false;
    }
    if (inside(out, r->build, name) && file_state(out) == 1) {
        return true;
    }
#ifdef _WIN32
    Path native;
    return (bool)(copy(native, CAP, name) && append(native, EXT)
        && inside(out, r->build, native) && file_state(out) == 1);
#else
    return false;
#endif
}

static bool search(Path out, const char *path, const char *name)
{
    if (!path || !name || !*name) {
        return false;
    }
    Path dir;
    size_t used = 0;
    for (size_t i = 0; i < 32768U; ++i) {
        char c = path[i];
        if (c != SEP && c && used < CAP) {
            dir[used++] = c;
            continue;
        }
        if (c != SEP && c) {
            continue;
        }
        if (used < CAP) {
            dir[used] = '\0';
        }
        if (used && used < CAP && absolute(dir) && join(out, dir, name)
            && append(out, EXT) && printable(out) && file_state(out) == 1) {
            return true;
        }
        if (!c) {
            return false;
        }
        used = 0;
    }
    return false;
}

/* Only the main thread reads the environment. No result survives a mutation. */
const char *setting(const char *key)
{
    return key ? getenv(key) : NULL; // NOLINT(concurrency-mt-unsafe)
}

bool program(Path out, const char *name)
{
    if (!out || !printable(name)) {
        return false;
    }
    bool arduino = strcmp(name, "arduino-cli") == 0;
    const char *override = arduino ? setting("ARDUINO_CLI") : NULL;
    if (override || absolute(name)) {
        const char *exe = override ? override : name;
        return (bool)(absolute(exe) && printable(exe) && copy(out, CAP, exe) && file_state(out) == 1);
    }
    if (search(out, setting("PATH"), name)) {
        return true;
    }
#ifdef _WIN32
    const char *base = setting("ProgramFiles");
    return (bool)(arduino && absolute(base)
        && join(out, base, "Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe")
        && printable(out) && file_state(out) == 1);
#else
    return false;
#endif
}
