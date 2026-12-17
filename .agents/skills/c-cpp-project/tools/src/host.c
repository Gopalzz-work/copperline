// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include "verify.h"
#include "platform/platform.h"
#include <stdio.h>
#include <string.h>

_Static_assert(MAX_ARGS >= 2 * OBJECTS + 6, "Coverage argument capacity");
_Static_assert(STEPS >= 22 + BOARDS, "Report capacity");

static bool translation_unit(const char *name)
{
    const char *ext = strrchr(name, '.');
    return (bool)(ext && (!strcmp(ext, ".c") || !strcmp(ext, ".cc") || !strcmp(ext, ".cpp")
                   || !strcmp(ext, ".cxx") || !strcmp(ext, ".C") || !strcmp(ext, ".c++")));
}

static bool selected(const Json *j, size_t id, const char *target)
{
    const char *output = string_at(j, field(j, id, "output"));
    Path marker = "CMakeFiles/";
    if (!output || !append(marker, target) || !append(marker, ".dir/")) {
        return false;
    }
    const char *match = strstr(output, marker);
    return (bool)(match && (match == output || match[-1] == '/'));
}

static bool stack_option(Path flag, unsigned bytes)
{
    return (bool)(bytes && copy(flag, CAP, "-Werror=stack-usage=") && decimal(flag, bytes, 1));
}

static bool stack_checked(const char *command, unsigned bytes)
{
    Path option;
    if (!command || !stack_option(option, bytes) || !append(option, " ")) {
        return false;
    }
    const char *match = strstr(command, option);
    return (bool)(match && match > command && match[-1] == ' '
        && !strstr(match + strlen(option), "stack-usage") && !strstr(command, " -w "));
}

/* Reuse the source slots for the expected GCC stack reports in this build only. */
static bool stack_path(Run *r, size_t id)
{
    const Json *j = &r->json;
    const char *output = string_at(j, field(j, id, "output"));
    if (absolute(output) && within(r->build, output) && output[strlen(r->build)] == '/') {
        output += strlen(r->build) + 1U;
    }
    if (!output || absolute(output) || strstr(output, "..") || r->count >= SOURCES) {
        return false;
    }
    char *path = r->files[r->count];
    if (!copy(path, CAP, output)) {
        return false;
    }
    char *ext = strrchr(path, '.');
    if (!ext || (strcmp(ext, ".o") != 0 && strcmp(ext, ".obj") != 0)) {
        return false;
    }
    *ext = '\0';
    return append(path, ".su");
}

/* Require the default Ninja layout: dir/model -> dir/CMakeFiles/model.dir/. */
static bool model_prefix(Path prefix, const Run *r)
{
    Path exe;
    if (!built_exe(exe, r, r->cfg.simulation.binary) || !within(r->build, exe)
        || exe[strlen(r->build)] != '/') {
        return false;
    }
    char *relative = exe + strlen(r->build) + 1U;
    char *name = strrchr(relative, '/');
    prefix[0] = '\0';
    if (name) {
        *name = '\0';
        ++name;
        if (!copy(prefix, CAP, relative) || !append(prefix, "/")) {
            return false;
        }
    } else {
        name = relative;
    }
#ifdef _WIN32
    char *ext = strrchr(name, '.');
    if (ext && strcmp(ext, ".exe") == 0) {
        *ext = '\0';
    }
#endif
    return (bool)(*name && append(prefix, "CMakeFiles/") && append(prefix, name)
                  && append(prefix, ".dir/"));
}

static bool frame_reports(Run *r)
{
    Path path;
    Path prefix;
    bool model = false;
    if (!r || !r->count || r->count > SOURCES || !model_prefix(prefix, r)) {
        return false;
    }
    for (size_t i = 0; i < r->count; ++i) {
        if (!inside(path, r->build, r->files[i]) || !load_text(&r->json, path)
            || !frames(r->json.text, r->cfg.simulation.frame)) {
            return false;
        }
        if (strncmp(r->files[i], prefix, strlen(prefix)) == 0) {
            model = true;
        }
    }
    return model;
}

/* Keep CMake's database intact. Both analyzers consume the same owned entries. */
static bool analysis_database(Run *r, const size_t *ids)
{
    if (!join(r->analysis, r->dir, "owned") || !new_directory(r->analysis)
        || !join(r->database, r->analysis, "compile_commands.json")) {
        return false;
    }
    FILE *f = fopen(r->database, "wbx");
    if (!f) {
        return false;
    }
    const Json *j = &r->json;
    bool ok = fputc('[', f) != EOF;
    for (size_t i = 0; ok && i < r->count; ++i) {
        const char *dir = string_at(j, field(j, ids[i], "directory"));
        const char *cmd = string_at(j, field(j, ids[i], "command"));
        ok = (bool)((!i || fputc(',', f) != EOF)
            && fputs("{\"directory\":", f) != EOF && json_string(f, dir)
            && fputs(",\"command\":", f) != EOF && json_string(f, cmd)
            && fputs(",\"file\":", f) != EOF && json_string(f, r->files[i])
            && fputc('}', f) != EOF);
    }
    ok = (bool)(ok && fputc(']', f) != EOF);
    return (bool)(fclose(f) == 0 && ok);
}

static bool database(Run *r, Mode mode)
{
    Json *j = &r->json;
    r->count = 0;
    if (!join(r->database, r->build, "compile_commands.json") || !load_text(j, r->database)
        || !decode(j) || j->token[1].kind != '[') {
        return false;
    }
    size_t ids[SOURCES] = {0};
    bool feedback = false;
    for (size_t i = 2; i < j->end; i = j->token[i].next) {
        const char *file = string_at(j, field(j, i, "file"));
        const char *command = string_at(j, field(j, i, "command"));
        if (!absolute(file) || !command) {
            return false;
        }
        if (!translation_unit(file) || excluded(&r->cfg.scope, r->root, file)) {
            continue;
        }
        if (mode == FUZZ && !selected(j, i, r->cfg.target)) {
            continue;
        }
        Path resolved;
        if (!canonical(resolved, file) || !within(r->root, resolved)) {
            return false;
        }
        if (strcmp(file, resolved) != 0 && excluded(&r->cfg.scope, r->root, resolved)) {
            continue;
        }
        feedback = false;
        if (r->count >= SOURCES || !copy(r->files[r->count], CAP, resolved)
            || !instrument(command, mode, &feedback)
            || (mode == SIM && (!stack_checked(command, r->cfg.simulation.frame) || !stack_path(r, i)))
            || (mode == FUZZ && !feedback)) {
            return false;
        }
        ids[r->count++] = i;
    }
    if (!r->count) {
        /* Build dependencies and run CTest, but do not claim analysis evidence. */
        return (bool)(mode == NORMAL && j->end > 2);
    }
    return (bool)(mode != NORMAL || named(r, "test") || named(r, "format")
        || named(r, "memory") || named(r, "mutate") || analysis_database(r, ids));
}

static const char *instrumentation(Mode mode)
{
    if (mode == ASAN) {
        return "-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all";
    }
    if (mode == TSAN) {
        return "-O1 -g -fno-omit-frame-pointer -fsanitize=thread";
    }
    if (mode == COVER) {
        return "-O0 -g -fprofile-instr-generate -fcoverage-mapping";
    }
    return NULL;
}

static bool configure(Run *r, Step *s, Mode mode, const char *src)
{
    Args args = {{"cmake", "-S", src, "-B", r->build, "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
                  "-DFETCHCONTENT_FULLY_DISCONNECTED=ON", "-G", "Ninja"}};
    if (r->cfg.preset[0]) {
        args.v[7] = "--preset";
        args.v[8] = r->cfg.preset;
    }
    Path c;
    Path cpp;
    const char *flags = instrumentation(mode);
    Path stack;
    if (mode == SIM) {
        Path option;
        if (!stack_option(option, r->cfg.simulation.frame)
            || !copy(stack, CAP, "-Werror -fstack-usage ") || !append(stack, option)) {
            return false;
        }
        flags = stack;
    }
    if (flags) {
        if (!copy(c, CAP, "-DCMAKE_C_FLAGS=") || !append(c, flags)
            || !copy(cpp, CAP, "-DCMAKE_CXX_FLAGS=") || !append(cpp, flags)) {
            return false;
        }
        args.v[9] = mode == SIM ? "-DCMAKE_BUILD_TYPE=Release" : "-DCMAKE_BUILD_TYPE=Debug";
        args.v[10] = c;
        args.v[11] = cpp;
    } else if (mode == TIMED) {
        args.v[9] = "-DCMAKE_BUILD_TYPE=Release";
    } else if (mode == FUZZ) {
        args.v[9] = "-DC_CPP_FUZZ=ON";
    }
    return execute(r, s, args);
}

static bool build(Run *r, Mode mode, const char *name)
{
    Step *s = begin(r, name, true);
    Path source;
    if (!s || !inside(source, r->root, r->cfg.host) || !join(r->build, r->dir, name)
        || !change_dir(source)) {
        return false;
    }
    Args args = {{"cmake", "--build", r->build, "--parallel", "2"}};
    if (mode == FUZZ) {
        args.v[5] = "--target";
        args.v[6] = r->cfg.target;
    }
    bool ok = (bool)(configure(r, s, mode, source) && database(r, mode) && execute(r, s, args)
                     && (mode != SIM || frame_reports(r)));
    if (!change_dir(r->root)) {
        r->fault = true;
        return false;
    }
    if (ok) {
        s->detail[0] = '\0';
        s->ok = (bool)(decimal(s->detail, r->count, 1) && append(s->detail, " source entries"));
    }
    return s->ok;
}

static bool tests(Run *r, const char *name)
{
    Step *s = begin(r, name, true);
    Args args = {{"ctest", "--test-dir", r->build, "--no-tests=error", "--verbose", "--timeout", "60"}};
    if (!s) {
        return false;
    }
    s->ok = (bool)(execute(r, s, args) && load_text(&r->json, s->log) && passed(r->json.text)
        && copy(s->detail, CAP, "Complete CTest run"));
    return s->ok;
}

/* Only consult policies inside the selected project. */
static int policy(const char *file, const Run *r, const char *name)
{
    Path dir;
    if (!copy(dir, CAP, file)) {
        return -1;
    }
    for (size_t i = 0; i < CAP; ++i) {
        char *slash = strrchr(dir, '/');
        if (!slash) {
            return 0;
        }
        *slash = '\0';
        if (!within(r->root, dir)) {
            return 0;
        }
        Path path;
        if (!join(path, dir, name)) {
            return -1;
        }
        int state = file_state(path);
        if (state != 0) {
            return state;
        }
    }
    return -1;
}

static bool tidy(Run *r, Step *s, const char *file, unsigned threshold)
{
    Args args = {{"clang-tidy", "-p", r->analysis, "--warnings-as-errors=*", file, "--header-filter=^$"}};
    Path config;
    if (threshold) {
        if (!copy(config, CAP, "--config={Checks: '-*,readability-function-cognitive-complexity', "
                  "CheckOptions: {readability-function-cognitive-complexity.Threshold: '")
            || !decimal(config, threshold, 1) || !append(config, "'}}")) {
            return false;
        }
        args.v[6] = config;
    } else {
        int state = policy(file, r, ".clang-tidy");
        if (state < 0) {
            return false;
        }
        if (!state) {
            args.v[6] = "--config-file=" POLICY_FILE;
        }
    }
    return execute(r, s, args);
}

static void analyze(Run *r, unsigned threshold)
{
    Step *s = begin(r, threshold ? "COMPLEXITY" : "CLANG-TIDY", true);
    if (!s || !r->count || r->count > SOURCES) {
        return;
    }
    for (size_t i = 0; i < r->count; ++i) {
        if (!tidy(r, s, r->files[i], threshold)) {
            return;
        }
    }
    s->ok = (bool)(load_text(&r->json, s->log) && !strstr(r->json.text, "Skipping ")
        && !strstr(r->json.text, "Error while processing")
        && copy(s->detail, CAP, "All project source entries"));
}

/* In quiet mode Cppcheck emits one line per finding. Reject unrecognized
 * output and tool failures. Scope included headers by the reported file. */
static bool cppcheck_clean(Run *r, Step *s)
{
    if (!load_text(&r->json, s->log)) {
        return false;
    }
    char *line = r->json.text;
    while (*line) {
        char *next = line + strcspn(line, "\r\n");
        if (*next) {
            *next = '\0';
            ++next;
            next += strspn(next, "\r\n");
        }
        char *end = strchr(line, '|');
        if (!end || end == line) {
            return false;
        }
        *end = '\0';
        Path file;
        if (!canonical(file, line) || !excluded(&r->cfg.scope, r->root, file)) {
            return false;
        }
        line = next;
    }
    return copy(s->detail, CAP, "No findings in project-owned code");
}

static void lint(Run *r)
{
    if (!r->count) {
        Step *missing = begin(r, "LINT", true);
        if (missing && !copy(missing->detail, CAP, "No project-owned sources to check")) {
            r->fault = true;
        }
        return;
    }
    analyze(r, 0);
    Step *s = begin(r, "CPPCHECK", true);
    Path project = "--project=";
    if (s && append(project, r->database)) {
        Args args = {{"cppcheck", project, "--enable=warning,performance,portability",
                      "--quiet", "--template={file}|{line}|{id}|{message}"}};
        s->ok = (bool)(execute(r, s, args) && cppcheck_clean(r, s));
    }
    if (r->cfg.complexity) {
        analyze(r, r->cfg.complexity);
    }
}

static void format(Run *r)
{
    Step *s = begin(r, "FORMAT", named(r, "format"));
    if (!s || r->count > SOURCES) {
        return;
    }
    size_t count = 0;
    for (size_t i = 0; i < r->count; ++i) {
        const char *file = r->files[i];
        int style = policy(file, r, ".clang-format");
        if (style == 0) {
            style = policy(file, r, "_clang-format");
        }
        if (!style) {
            continue;
        }
        s->required = true;
        Args args = {{"clang-format", "--dry-run", "--Werror", "--style=file", file}};
        if (style < 0 || !execute(r, s, args)) {
            return;
        }
        ++count;
    }
    s->detail[0] = '\0';
    s->ok = (bool)(decimal(s->detail, count, 1) && append(s->detail, "/")
        && decimal(s->detail, r->count, 1) && append(s->detail, " sources with project style")
        && count > 0);
}

static void export_lines(Run *r, const char *merged)
{
    Step *s = begin(r, "COVERAGE", true);
    if (!s || !r->cfg.count || r->cfg.count > OBJECTS) {
        return;
    }
    Path objects[OBJECTS];
    Args args = {{"llvm-cov", "export", "--summary-only", "--instr-profile", merged}};
    size_t next = 5;
    for (size_t i = 0; i < r->cfg.count; ++i) {
        if (!inside(objects[i], r->build, r->cfg.objects[i])) {
            return;
        }
        if (i) {
            args.v[next++] = "--object";
        }
        args.v[next++] = objects[i];
    }
    s->ok = (bool)(execute(r, s, args) && load_text(&r->json, s->log) && decode(&r->json)
        && lines(&r->json, r->cfg.minimum, s->detail));
}

static void coverage(Run *r)
{
    if (!build(r, COVER, "coverage")) {
        return;
    }
    Step *s = begin(r, "PROFILES", true);
    Path raw;
    Path pattern;
    Path merged;
    if (!s || !join(raw, r->build, "raw") || !join(pattern, raw, "%p-%m.profraw")
        || !join(merged, r->build, "merged.profdata") || !environment("LLVM_PROFILE_FILE", pattern)
        || !tests(r, "COVERAGE TEST")) {
        return;
    }
    Args args = {{"llvm-profdata", "merge", "-sparse", "-o", merged, raw}};
    s->ok = (bool)(execute(r, s, args) && copy(s->detail, CAP, "Merged test profiles"));
    if (s->ok) {
        export_lines(r, merged);
    }
}

static bool seeded(const char *text)
{
    const char prefix[] = "INFO: seed corpus: files: ";
    const char *p = strstr(text, prefix);
    if (!p) {
        return false;
    }
    p += sizeof prefix - 1U;
    return (bool)(*p >= '1' && *p <= '9');
}

static void fuzz(Run *r)
{
    if (!build(r, FUZZ, "fuzz")) {
        return;
    }
    Step *s = begin(r, "FUZZ", true);
    Path exe;
    Path limit = "-runs=";
    if (!s || !decimal(limit, r->cfg.runs, 1)
        || !built_exe(exe, r, r->cfg.binary)) {
        return;
    }
    Args args = {{exe, limit, "-timeout=5"}};
    Path seeds;
    Path corpus;
    if (*r->cfg.corpus) {
        if (!inside(seeds, r->root, r->cfg.corpus) || !join(corpus, r->dir, "new-seeds")
            || !new_directory(corpus)) {
            return;
        }
        args.v[3] = corpus;
        args.v[4] = seeds;
    }
    if (!change_dir(r->build)) {
        return;
    }
    s->ok = (bool)(execute(r, s, args)
        && load_text(&r->json, s->log) && fuzzed(r->json.text, r->cfg.runs)
        && (!*r->cfg.corpus || seeded(r->json.text))
        && copy(s->detail, CAP, limit));
    if (!change_dir(r->root)) {
        r->fault = true;
    }
}

static void focus(Run *r)
{
    Step *s = begin(r, "FOCUS", true);
    Path file;
    if (!s || !inside(file, r->root, r->focus)) {
        return;
    }
    for (size_t i = 0; i < r->count; ++i) {
        if (strcmp(r->files[i], file) != 0) {
            continue;
        }
        s->ok = (bool)(tidy(r, s, file, 0) && load_text(&r->json, s->log)
            && !strstr(r->json.text, "Skipping ") && !strstr(r->json.text, "Error while processing")
            && copy(s->detail, CAP, "One source only, not a full check: ") && append(s->detail, r->focus));
        return;
    }
    if (!copy(s->detail, CAP, "Select a compiled, project-owned source, not a header or excluded file.")) {
        r->fault = true;
    }
}

static bool normal(Run *r)
{
    if (!build(r, NORMAL, "normal")) {
        return false;
    }
    if (!named(r, "lint") && !named(r, "format") && !tests(r, "TEST")) {
        return false;
    }
    if (!named(r, "test") && !named(r, "format")) {
        lint(r);
    }
    if (!named(r, "test")) {
        format(r);
    }
    return (bool)(!r->fault);
}

static void extras(Run *r, bool all)
{
    bool memory = (bool)((all || named(r, "memory")) && *r->cfg.memory);
    bool mutation = (bool)((all || named(r, "mutate")) && *r->cfg.baseline);
    if (!all && (memory || mutation || named(r, "focus")) && !build(r, NORMAL, "normal")) {
        return;
    }
    if (named(r, "focus")) {
        focus(r);
    }
    if (memory) {
        memcheck(r);
    }
    if (mutation) {
        mutate(r);
    }
    if ((all || named(r, "profile")) && *r->cfg.profile.binary && build(r, TIMED, "timed")) {
        measure(r, &r->cfg.profile);
    }
    if ((all || named(r, "simulate")) && *r->cfg.simulation.binary && build(r, SIM, "simulation")) {
        measure(r, &r->cfg.simulation);
    }
}

void host(Run *r)
{
    if (!r || !r->cfg.host[0]) {
        return;
    }
    bool all = named(r, "verify");
    bool standard = (bool)(all || named(r, "check") || named(r, "lint") || named(r, "format") || named(r, "test"));
    if (standard && !normal(r)) {
        return;
    }
    extras(r, all);
    if (all || named(r, "sanitize")) {
        if (build(r, ASAN, "asan") && !tests(r, "ASAN + UBSAN")) {
            return;
        }
        if (r->cfg.threaded && build(r, TSAN, "tsan") && !tests(r, "TSAN")) {
            return;
        }
    }
    if ((all || named(r, "fuzz")) && r->cfg.runs) {
        fuzz(r);
    }
    if ((all || named(r, "coverage")) && r->cfg.count) {
        coverage(r);
    }
}
