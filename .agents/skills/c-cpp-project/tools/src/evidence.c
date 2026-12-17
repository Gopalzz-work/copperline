// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include "verify.h"
#include "platform/platform.h"
#include <stdio.h>
#include <string.h>

static bool clean(const char *text)
{
    return (bool)(text && !strstr(text, "runtime error:") && !strstr(text, "Sanitizer:")
        && !strstr(text, "AddressSanitizer") && !strstr(text, "ThreadSanitizer")
        && !strstr(text, "UndefinedBehaviorSanitizer") && !strstr(text, "LeakSanitizer"));
}

static bool summary(const char *s, const char *prefix)
{
    size_t n = strlen(prefix);
    if (strncmp(s, prefix, n) != 0 || s[n] < '1' || s[n] > '9') {
        return false;
    }
    size_t count = strspn(s + n, "0123456789");
    if (count > 9) {
        return false;
    }
    const char *end = s + n + count;
    end += strspn(end, " \t\r");
    return (bool)(!*end || *end == '\n');
}

bool passed(const char *text)
{
    if (!clean(text) || strstr(text, "***Skipped") || strstr(text, "***Not Run")
        || strstr(text, "tests did not run") || strstr(text, "No tests were found")) {
        return false;
    }
    const char *s = strstr(text, "100% tests passed");
    return (bool)(s && (s == text || s[-1] == '\n')
        && (summary(s, "100% tests passed out of ")
            || summary(s, "100% tests passed, 0 tests failed out of ")));
}

bool fuzzed(const char *text, unsigned runs)
{
    if (!clean(text) || !runs || runs > 1000000U) {
        return false;
    }
    Path done = "Done ";
    if (!decimal(done, runs, 1) || !append(done, " runs in ") || !strstr(text, done)) {
        return false;
    }
    const char *p = strstr(text, "DONE");
    Path prefix = "#";
    if (!p || !decimal(prefix, runs, 1)) {
        return false;
    }
    const char *end = p;
    for (size_t i = 0; i < 32U && end > text && (end[-1] == ' ' || end[-1] == '\t'); ++i) {
        --end;
    }
    size_t length = strlen(prefix);
    if (end == p || (size_t)(end - text) < length) {
        return false;
    }
    const char *line = end - length;
    if ((line != text && line[-1] != '\n') || strncmp(line, prefix, length) != 0) {
        return false;
    }
    p += 4;
    p += strspn(p, " \t");
    if (strncmp(p, "cov:", 4) != 0) {
        return false;
    }
    p += 4;
    p += strspn(p, " \t");
    return (bool)(*p >= '1' && *p <= '9');
}

static unsigned flag(const char *s, Mode mode)
{
    if (mode == ASAN || mode == TSAN) {
        if (strcmp(s, "-fno-omit-frame-pointer") == 0) {
            return 1;
        }
        if (strcmp(s, mode == ASAN ? "-fsanitize=address,undefined" : "-fsanitize=thread") == 0) {
            return 2;
        }
        if (mode == ASAN && strcmp(s, "-fno-sanitize-recover=all") == 0) {
            return 4;
        }
    }
    if (mode == COVER && strcmp(s, "-fprofile-instr-generate") == 0) {
        return 1;
    }
    if (mode == COVER && strcmp(s, "-fcoverage-mapping") == 0) {
        return 2;
    }
    if (mode == FUZZ && (strcmp(s, "-fsanitize=fuzzer,address,undefined") == 0
                        || strcmp(s, "-fsanitize=fuzzer-no-link") == 0
                        || strcmp(s, "-fsanitize=fuzzer") == 0)) {
        return 8;
    }
    if (mode == FUZZ && strcmp(s, "-fno-sanitize-recover=all") == 0) {
        return 0;
    }
    if (*s == '@' || strcmp(s, "--coverage") == 0 || strncmp(s, "/fsanitize", 10) == 0
        || (strncmp(s, "-f", 2) == 0 &&
        (strstr(s, "sanitize") || strstr(s, "coverage") || strstr(s, "profile-instr")
         || strstr(s, "profile-arcs") || strcmp(s, "-fomit-frame-pointer") == 0))) {
        return 16;
    }
    return 0;
}

bool instrument(const char *command, Mode mode, bool *feedback)
{
    if (!command || !*command || !feedback) {
        return false;
    }
    unsigned seen = 0;
    Path word;
    size_t length = 0;
    for (size_t i = 0; i < 32768U; ++i) {
        char c = command[i];
        if (length >= CAP - 1U && c && c != ' ' && c != '\t') {
            return false;
        }
        if (!c || c == ' ' || c == '\t') {
            word[length] = '\0';
            seen |= flag(word, mode);
            length = 0;
        } else if (c != '"' && c != '\'') {
            word[length++] = c;
        }
        if (!c) {
            *feedback = (bool)(*feedback || (seen & 8U) != 0);
            unsigned expected = mode == ASAN ? 7U : (mode == COVER || mode == TSAN ? 3U : 0U);
            return (seen & ~8U) == expected;
        }
    }
    return false;
}

bool lines(const Json *j, unsigned minimum, Path detail)
{
    if (!j || !detail || minimum > 100) {
        return false;
    }
    size_t data = field(j, 1, "data");
    if (j->token[data].kind != '[' || j->token[data].next <= data + 1U) {
        return false;
    }
    size_t id = field(j, field(j, data + 1U, "totals"), "lines");
    unsigned count = 0;
    unsigned covered = 0;
    if (!number(j, field(j, id, "count"), &count, 2147483647U) || !count
        || !number(j, field(j, id, "covered"), &covered, count)) {
        return false;
    }
    uint64_t percent = UINT64_C(10000) * covered / count;
    detail[0] = '\0';
    return (bool)(decimal(detail, percent / 100U, 1) && append(detail, ".")
        && decimal(detail, percent % 100U, 2) && append(detail, "% lines (")
        && decimal(detail, covered, 1) && append(detail, "/") && decimal(detail, count, 1)
        && append(detail, "), minimum ") && decimal(detail, minimum, 1) && append(detail, "%")
        && percent >= minimum * UINT64_C(100));
}

static bool section(const Json *j, size_t id, const char *key, unsigned *bytes)
{
    bool found = false;
    if (j->token[id].kind != '[') {
        return false;
    }
    for (size_t i = id + 1U; i < j->token[id].next; i = j->token[i].next) {
        const char *name = string_at(j, field(j, i, "name"));
        if (!name || strcmp(name, key) != 0) {
            continue;
        }
        if (found || !number(j, field(j, i, "size"), bytes, 2147483647U)) {
            return false;
        }
        found = true;
    }
    return found;
}

static bool warnings(const Json *j, size_t id, const Board *board, unsigned *count)
{
    if (!id || j->token[id].kind == 'n') {
        return true;
    }
    if (j->token[id].kind != '[') {
        return false;
    }
    for (size_t i = id + 1U; i < j->token[id].next; i = j->token[i].next) {
        const char *level = string_at(j, field(j, i, "severity"));
        if (!level || strcmp(level, "ERROR") == 0) {
            return false;
        }
        if (strcmp(level, "WARNING") != 0) {
            continue;
        }
        const char *file = string_at(j, field(j, i, "file"));
        Path resolved;
        if (!file || !canonical(resolved, file) || !excluded(board->scope, board->root, resolved)) {
            return false;
        }
        ++*count;
    }
    return true;
}

bool budget(const Json *j, const Board *b, Path detail)
{
    if (!j || !b || !detail || j->token[field(j, 1, "success")].kind != 't') {
        return false;
    }
    size_t result = field(j, 1, "builder_result");
    size_t sections = field(j, result, "executable_sections_size");
    unsigned flash = 0;
    unsigned ram = 0;
    unsigned external = 0;
    if (!section(j, sections, "text", &flash) || !flash || !section(j, sections, "data", &ram)
        || !warnings(j, field(j, result, "diagnostics"), b, &external)) {
        return false;
    }
    return (bool)(copy(detail, CAP, "flash ") && decimal(detail, flash, 1)
        && append(detail, " B, static RAM ") && decimal(detail, ram, 1)
        && append(detail, " B, external warnings ") && decimal(detail, external, 1)
        && (!b->flash || flash <= b->flash) && (!b->ram || ram <= b->ram));
}
