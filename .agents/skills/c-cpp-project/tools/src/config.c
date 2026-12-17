// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include "verify.h"
#include "platform/platform.h"
#include <string.h>

static bool allowed(const Json *j, size_t id, const char *keys)
{
    if (!id || j->token[id].kind != '{') {
        return false;
    }
    for (size_t i = id + 1U; i < j->token[id].next; i = j->token[i + 1U].next) {
        const char *key = string_at(j, i);
        if (!key || !*key || strchr(key, ' ')) {
            return false;
        }
        const char *found = strstr(keys, key);
        if (!found || found == keys || found[-1] != ' ' || found[strlen(key)] != ' ') {
            return false;
        }
    }
    return true;
}

static bool limit(const Json *j, size_t id, unsigned min, unsigned max, unsigned *value)
{
    return (bool)(!id || (number(j, id, value, max) && *value >= min));
}

static bool identifier(const char *s, const char *extra)
{
    const char alnum[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
    if (!s || !*s || !strchr(alnum, *s)) {
        return false;
    }
    for (size_t i = 1; i < CAP; ++i) {
        if (!s[i]) {
            return true;
        }
        if (!strchr(alnum, s[i]) && !strchr(extra, s[i])) {
            return false;
        }
    }
    return false;
}

static bool local(Path out, const char *s)
{
    return (bool)(s && *s && !strchr("-/ @", *s) && !strpbrk(s, "\\:;\"")
        && !strstr(s, "..") && printable(s) && copy(out, CAP, s));
}

static bool fqbn(Path out, const char *s)
{
    if (!identifier(s, ".,=:+-")) {
        return false;
    }
    size_t separators = 0;
    for (size_t i = 0; i < CAP && s[i]; ++i) {
        if (s[i] != ':') {
            continue;
        }
        if (i + 1U >= CAP || !s[i + 1U] || s[i + 1U] == ':') {
            return false;
        }
        ++separators;
    }
    return (bool)(separators >= 2 && separators <= 3 && copy(out, CAP, s));
}

static bool boards(const Json *j, Config *c, size_t id, const char *root)
{
    if (!id || j->token[id].kind != '[') {
        return (bool)(!id);
    }
    for (size_t i = id + 1U; i < j->token[id].next; i = j->token[i].next) {
        if (c->nboards >= BOARDS || !allowed(j, i, " fqbn sketch flash ram ")) {
            return false;
        }
        Board *b = &c->boards[c->nboards++];
        b->scope = &c->scope;
        if (!local(b->sketch, string_at(j, field(j, i, "sketch")))
            || !fqbn(b->fqbn, string_at(j, field(j, i, "fqbn")))
            || !limit(j, field(j, i, "flash"), 1, 2147483647U, &b->flash)
            || !limit(j, field(j, i, "ram"), 1, 2147483647U, &b->ram)
            || !copy(b->root, CAP, root)) {
            return false;
        }
    }
    return true;
}

static bool coverage(const Json *j, Config *c, size_t id)
{
    if (!allowed(j, id, " binaries minLines ")) {
        return false;
    }
    size_t list = field(j, id, "binaries");
    if (j->token[list].kind != '[') {
        return false;
    }
    for (size_t i = list + 1U; i < j->token[list].next; i = j->token[i].next) {
        if (c->count >= OBJECTS || !local(c->objects[c->count], string_at(j, i))) {
            return false;
        }
        ++c->count;
    }
    return (bool)(c->count && limit(j, field(j, id, "minLines"), 0, 100, &c->minimum));
}

static bool fuzz(const Json *j, Config *c, size_t id)
{
    const char *target = string_at(j, field(j, id, "target"));
    size_t corpus = field(j, id, "corpus");
    c->runs = 1000;
    return (bool)(allowed(j, id, " target binary runs corpus ")
        && (!corpus || local(c->corpus, string_at(j, corpus))) && identifier(target, ".+-")
        && copy(c->target, CAP, target)
        && local(c->binary, string_at(j, field(j, id, "binary")))
        && limit(j, field(j, id, "runs"), 1, 1000000, &c->runs));
}

static bool trial(const Json *j, size_t id, Trial *t, bool simulation)
{
    if (!id) {
        return true;
    }
    const char *fields = simulation ? " binary expect maxMs maxFrame " : " binary expect maxMs ";
    const char *expect = string_at(j, field(j, id, "expect"));
    return (bool)(allowed(j, id, fields) && printable(expect) && copy(t->expect, CAP, expect)
        && local(t->binary, string_at(j, field(j, id, "binary")))
        && number(j, field(j, id, "maxMs"), &t->max_ms, 60000U) && t->max_ms > 0
        && (!simulation || (number(j, field(j, id, "maxFrame"), &t->frame, 1048576U)
                            && t->frame > 0)));
}

static bool proof(const Json *j, Config *c, size_t id)
{
    if (!id) {
        return true;
    }
    const char *engine = string_at(j, field(j, id, "engine"));
    if (!engine || !local(c->proof, string_at(j, field(j, id, "source")))) {
        return false;
    }
    c->eva = strcmp(engine, "eva") == 0;
    if (c->eva) {
        return allowed(j, id, " engine source ");
    }
    return (bool)(!strcmp(engine, "cbmc") && allowed(j, id, " engine source unwind ")
        && number(j, field(j, id, "unwind"), &c->unwind, 1000U) && c->unwind > 0);
}

static bool specialist(const Json *j, Config *c)
{
    size_t mem = field(j, 1, "memory");
    size_t profile = field(j, 1, "profile");
    size_t sim = field(j, 1, "simulate");
    size_t mut = field(j, 1, "mutation");
    if (!*c->host && (mem || profile || sim || mut)) {
        return false;
    }
    if (mut && (!allowed(j, mut, " baseline mutant ")
                || !local(c->baseline, string_at(j, field(j, mut, "baseline")))
                || !local(c->mutant, string_at(j, field(j, mut, "mutant"))))) {
        return false;
    }
    return (bool)((!mem || local(c->memory, string_at(j, mem)))
        && trial(j, profile, &c->profile, false) && trial(j, sim, &c->simulation, true)
        && proof(j, c, field(j, 1, "proof")));
}

static bool options(const Json *j, Config *c)
{
    size_t preset = field(j, 1, "preset");
    size_t threaded = field(j, 1, "threaded");
    size_t complexity = field(j, 1, "complexity");
    size_t cov = field(j, 1, "coverage");
    size_t f = field(j, 1, "fuzz");
    if (!*c->host && (preset || threaded || complexity || cov || f)) {
        return false;
    }
    const char *name = string_at(j, preset);
    c->threaded = j->token[threaded].kind == 't';
    return (bool)((!preset || (identifier(name, ".+-") && copy(c->preset, CAP, name)))
        && (!threaded || c->threaded || j->token[threaded].kind == 'f')
        && limit(j, complexity, 1, 1000, &c->complexity)
        && (!cov || coverage(j, c, cov)) && (!f || fuzz(j, c, f)));
}

static bool add_path(Scope *scope, const char *s)
{
    if (scope->count >= EXCLUDES + MODULES || !local(scope->paths[scope->count], s)
        || strpbrk(s, "*?[]") || strstr(s, "//") || !strcmp(s, ".") || !strncmp(s, "./", 2)
        || strstr(s, "/./")) {
        return false;
    }
    char *path = scope->paths[scope->count];
    size_t n = strlen(path);
    if (path[n - 1U] == '/') {
        path[--n] = '\0';
    }
    if (n > 1U && !strcmp(path + n - 2U, "/.")) {
        return false;
    }
    ++scope->count;
    return true;
}

static bool module_path(Scope *scope, char *line)
{
    line += strspn(line, " \t");
    if (*line++ != '=') {
        return false;
    }
    line += strspn(line, " \t");
    size_t n = strlen(line);
    while (n && (line[n - 1U] == ' ' || line[n - 1U] == '\t')) {
        line[--n] = '\0';
    }
    if (n >= 2 && *line == '"' && line[n - 1U] == '"') {
        line[n - 1U] = '\0';
        ++line;
    }
    return add_path(scope, line);
}

static bool exclusions(Run *r)
{
    Json *j = &r->json;
    Scope *scope = &r->cfg.scope;
    size_t id = field(j, 1, "exclude");
    if (id && j->token[id].kind != '[') {
        return false;
    }
    for (size_t i = id + 1U; i < j->token[id].next; i = j->token[i].next) {
        if (scope->count >= EXCLUDES || !add_path(scope, string_at(j, i))) {
            return false;
        }
    }
    /* Parse standard Git path entries without executing Git or its helpers. */
    if (file_state(".gitmodules") == 0) {
        return true;
    }
    if (!load_text(j, ".gitmodules")) {
        return false;
    }
    char *line = j->text;
    while (*line) {
        char *next = line + strcspn(line, "\r\n");
        if (*next) {
            *next++ = '\0';
        }
        line += strspn(line, " \t");
        if (!strncmp(line, "path", 4) && !module_path(scope, line + 4)) {
            return false;
        }
        line = next;
    }
    return true;
}

static bool verification(const Json *j, Config *c)
{
    const size_t id = field(j, 1, "verification");
    const char *policy = string_at(j, id);
    if (!id || (policy && strcmp(policy, "local") == 0)) {
        return true;
    }
    if (!policy || strcmp(policy, "github-hosted") != 0 || !*c->host || c->nboards) {
        return false;
    }
    c->github_hosted = true;
    return true;
}

bool settings(Run *r)
{
    if (!r || !*r->root) {
        return false;
    }
    Json *j = &r->json;
    int state = file_state(".c-cpp.json");
    if (state < 0 || (state && !load_text(j, ".c-cpp.json"))) {
        return false;
    }
    if (!state && !copy(j->text, MAX_INPUT_BYTES, "{}")) {
        return false;
    }
    if (!decode(j) || !allowed(j, 1, " host preset threaded coverage fuzz boards complexity "
                               "memory profile simulate mutation proof exclude verification ")) {
        return false;
    }
    size_t id = field(j, 1, "host");
    int project = file_state("CMakeLists.txt");
    if (!id && project < 0) {
        return false;
    }
    if (id && j->token[id].kind != 'f' && !local(r->cfg.host, string_at(j, id))) {
        return false;
    }
    if (!id && project && !copy(r->cfg.host, CAP, ".")) {
        return false;
    }
    return (bool)(options(j, &r->cfg) && specialist(j, &r->cfg)
                  && boards(j, &r->cfg, field(j, 1, "boards"), r->root)
                  && verification(j, &r->cfg) && exclusions(r));
}
