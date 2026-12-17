// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include "verify.h"
#include "platform/platform.h"
#include <stdio.h>
#include <string.h>

static const char usage[] =
    "c-cpp <doctor|local|check|lint|format|test|sanitize|coverage|fuzz|firmware|verify|compare|"
    "memory|profile|prove|simulate|mutate|focus> [--project DIR] [--file SOURCE] [--json]";

static const char help[] =
    "First time? Run c-cpp doctor to check your tools.\n"
    "  doctor     List available tools. Missing optional tools are OK.\n"
    "  local      Run verify by default, or test for the github-hosted profile.\n"
    "  test       Build and run the tests in a trusted CMake project.\n"
    "  check      Test, lint, check style and compile configured boards.\n"
    "  verify     Run check plus host sanitizers and configured extra checks.\n"
    "  focus      Check one compiled source with --file relative/path.c.\n"
    "  firmware   Compile configured boards. Never upload.\n"
    "Example: c-cpp test --project my-project\n"
    "Installed skill: references/c-cpp/verification.md\n"
    "Source checkout: skills/c-cpp/verification.md";

bool named(const Run *r, const char *name)
{
    return (bool)(r && r->command && name && strcmp(r->command, name) == 0);
}

static bool valid(const Run *r)
{
    return (bool)(named(r, "local") || named(r, "doctor") || named(r, "check") || named(r, "verify")
        || named(r, "test") || named(r, "format") || named(r, "lint")
        || named(r, "sanitize") || named(r, "coverage") || named(r, "fuzz")
        || named(r, "firmware") || named(r, "compare") || named(r, "memory")
        || named(r, "profile") || named(r, "prove") || named(r, "simulate")
        || named(r, "mutate") || named(r, "focus"));
}

Step *begin(Run *r, const char *name, bool required)
{
    if (!r || !name || r->used >= STEPS) {
        if (r) {
            r->fault = true;
        }
        return NULL;
    }
    Step *s = &r->steps[r->used++];
    s->required = required;
    if (!copy(s->log, CAP, r->dir) || !append(s->log, "/") || !decimal(s->log, r->used, 2)
        || !append(s->log, ".log") || !copy(s->name, CAP, name)
        || !copy(s->detail, CAP, "Missing or invalid evidence")) {
        r->fault = true;
        return NULL;
    }
    return s;
}

bool execute(Run *r, Step *s, Args args)
{
    if (!r || !s || !args.v[0] || r->fault) {
        return false;
    }
    unsigned timeout = named(r, "doctor") ? 8U : 300U;
    if (!launch(&args, s->log, timeout)) {
        if (!copy(s->detail, CAP, "Check tool, log or timeout: ") || !append(s->detail, args.v[0])) {
            r->fault = true;
        }
        return false;
    }
    return true;
}

static void doctor(Run *r)
{
    const char *tools[] = {"cmake", "ctest", "ninja", "clang", "clang++", "gcc", "g++",
                           "clang-tidy", "clang-format", "clangd", "cppcheck", "llvm-profdata",
                           "llvm-cov", "arduino-cli", "lizard", "cbmc", "frama-c", "valgrind"};
    for (size_t i = 0; i < sizeof tools / sizeof tools[0]; ++i) {
        const char *name = tools[i];
        const char *arg = strcmp(name, "arduino-cli") == 0 ? "version" : "--version";
        if (strcmp(name, "frama-c") == 0) {
            arg = "-version";
        }
        Step *s = begin(r, name, false);
        if (s && execute(r, s, (Args){{name, arg}}) && load_text(&r->json, s->log)) {
            size_t n = strcspn(r->json.text, "\r\n");
            r->json.text[n > 100 ? 100 : n] = '\0';
            const char *line = printable(r->json.text) ? r->json.text : "Available";
            s->ok = copy(s->detail, CAP, line);
        }
    }
}

static void note(Run *r, const char *name, bool required, const char *message)
{
    Step *s = begin(r, name, required);
    if (!s || !copy(s->detail, CAP, message)) {
        r->fault = true;
    } else {
        s->log[0] = '\0';
    }
}

static bool run_checks(Run *r)
{
    /* Only the explicit local entry point delegates. Never narrow verify or check. */
    r->local_request = named(r, "local");
    if (r->local_request) {
        r->command = r->cfg.github_hosted ? "test" : "verify";
    }
    bool suite = (bool)(named(r, "verify") || named(r, "check"));
    if (named(r, "doctor")) {
        doctor(r);
    } else if (named(r, "compare")) {
        Step *s = begin(r, "BENCHMARK", true);
        if (s) {
            s->log[0] = '\0';
            s->ok = (bool)(load_text(&r->json, ".c-cpp-bench.json")
                && decode(&r->json) && compare(&r->json, s->detail));
        }
    } else {
        if (!named(r, "firmware") && r->cfg.host[0]) {
            host(r);
        }
        if (named(r, "firmware") || (suite && r->cfg.nboards)) {
            firmware(r);
        }
        if ((named(r, "prove") || named(r, "verify")) && r->cfg.proof[0]) {
            prove(r);
        }
        if (!r->used) {
            note(r, "TARGET", true, "No applicable project. Check --project and .c-cpp.json. Run c-cpp --help.");
        }
        if (r->local_request && r->cfg.github_hosted) {
            note(r, "GITHUB-HOSTED", false, "Functional tests only. Hosted checks required before merge.");
        }
        if (named(r, "verify")) {
            note(r, "POWER OF TEN", false, "Manual review required");
            note(r, "MISRA", false, "No formal assessment");
        }
    }
    for (size_t i = 0; i < r->used; ++i) {
        if (r->steps[i].required && !r->steps[i].ok) {
            return false;
        }
    }
    return (bool)(!r->fault && r->used > 0);
}

static const char *status(const Step *s)
{
    if (s->ok) {
        return "PASS";
    }
    return s->required ? "FAIL" : "SKIPPED";
}

static bool report(FILE *f, const Run *r, bool ok)
{
    if (!f || !r || fputs("{\"command\":", f) == EOF
        || (r->local_request && fputs("\"local\",\"pipeline\":", f) == EOF)
        || !json_string(f, r->command)
        || fputs(",\"root\":", f) == EOF || !json_string(f, r->root)
        || fputs(",\"directory\":", f) == EOF || !json_string(f, r->dir)
        || fputs(ok ? ",\"ok\":true" : ",\"ok\":false", f) == EOF
        || fputs(",\"results\":[", f) == EOF) {
        return false;
    }
    for (size_t i = 0; i < r->used; ++i) {
        const Step *s = &r->steps[i];
        if ((i && fputc(',', f) == EOF) || fputs("{\"name\":", f) == EOF || !json_string(f, s->name)
            || fputs(",\"status\":", f) == EOF || !json_string(f, status(s))
            || fputs(s->required ? ",\"required\":true" : ",\"required\":false", f) == EOF
            || fputs(",\"detail\":", f) == EOF || !json_string(f, s->detail)
            || fputs(",\"log\":", f) == EOF || !json_string(f, s->log) || fputc('}', f) == EOF) {
            return false;
        }
    }
    return fputs("]}\n", f) != EOF;
}

static bool publish(const Run *r, bool json, bool ok)
{
    Path path;
    if (!r || !join(path, r->dir, "report.json")) {
        return false;
    }
    FILE *f = fopen(path, "wbx");
    if (!f) {
        return false;
    }
    bool written = report(f, r, ok);
    if (fclose(f) != 0 || !written) {
        return false;
    }
    if (json) {
        return (bool)(report(stdout, r, ok) && fflush(stdout) == 0);
    }
    for (size_t i = 0; i < r->used; ++i) {
        const Step *s = &r->steps[i];
        if (printf("%-20s %-8s %s %s\n", s->name, status(s), s->detail,
                   s->ok || !s->required ? "" : s->log) < 0) {
            return false;
        }
    }
    return (bool)(printf("Report: %s\n", path) > 0 && fflush(stdout) == 0);
}

static int error(bool json, const char *message)
{
    int result = json ? printf("{\"ok\":false,\"error\":\"%s\"}\n", message)
                      : (fputs(message, stderr) == EOF ? -1 : fputc('\n', stderr));
    return result < 0 ? 1 : 2;
}

int main(int argc, char *argv[])
{
    static Run run;
    bool json = false;
    const char *project = NULL;
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        return puts("c-cpp " CLI_VERSION " " CLI_REVISION) == EOF ? 1 : 0;
    }
    if (argc == 1 || (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h")))) {
        return puts(usage) == EOF || puts(help) == EOF ? 1 : 0;
    }
    if (argc < 2 || argc > 7) {
        return error(false, usage);
    }
    run.command = argv[1];
    for (int i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--json") && !json) {
            json = true;
        } else if (!strcmp(argv[i], "--file") && !run.focus[0] && i + 1 < argc
                   && argv[i + 1][0] != '-' && printable(argv[i + 1])
                   && copy(run.focus, CAP, argv[i + 1])) {
            ++i;
        } else if (!strcmp(argv[i], "--project") && !project && i + 1 < argc && argv[i + 1][0] != '-') {
            project = argv[++i];
        } else {
            return error(json, usage);
        }
    }
    if (!valid(&run) || named(&run, "focus") != (bool)(run.focus[0] != 0)
        || !canonical(run.root, project ? project : ".") || !change_dir(run.root)) {
        return error(json, usage);
    }
    if (!named(&run, "doctor") && !named(&run, "compare") && !settings(&run)) {
        return error(json, "Invalid .c-cpp.json or project");
    }
    if (!workspace(run.dir) || !environment("LC_ALL", "C")
        || !environment("ARDUINO_UPDATER_ENABLE_NOTIFICATION", "false")) {
        return error(json, "Cannot initialize workspace");
    }
    bool ok = run_checks(&run);
    if (!publish(&run, json, ok)) {
        return 1;
    }
    return ok ? 0 : 1;
}
