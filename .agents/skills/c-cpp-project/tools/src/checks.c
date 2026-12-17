// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include "verify.h"
#include "platform/platform.h"
#include <string.h>

void prove(Run *r)
{
    if (!r || r->fault || !*r->cfg.proof) {
        return;
    }
    Step *s = begin(r, r->cfg.eva ? "FRAMA-C EVA" : "CBMC", true);
    Path source;
    if (!s || !inside(source, r->root, r->cfg.proof) || file_state(source) != 1) {
        return;
    }
    if (excluded(&r->cfg.scope, r->root, source)) {
        if (!copy(s->detail, CAP, "The configured proof source is excluded")) {
            r->fault = true;
        }
        return;
    }
    if (r->cfg.eva) {
        Args args = {{"frama-c", "-eva", "-eva-slevel", "32", "-main", "main", "-no-unicode", source}};
        s->ok = (bool)(execute(r, s, args) && load_text(&r->json, s->log)
            && eva_result(r->json.text) && copy(s->detail, CAP, "Eva assertions valid, no reported alarms"));
        return;
    }
    Path bound = {0};
    Args args = {{"cbmc", source, "--unwind", bound, "--unwinding-assertions", "--json-ui"}};
    s->ok = (bool)(decimal(bound, r->cfg.unwind, 1) && execute(r, s, args)
        && load_text(&r->json, s->log) && decode(&r->json) && proof_result(&r->json)
        && copy(s->detail, CAP, "Harness properties passed at unwind bound ") && append(s->detail, bound));
}

void memcheck(Run *r)
{
    if (!r || r->fault || !*r->cfg.memory) {
        return;
    }
    Step *s = begin(r, "MEMCHECK", true);
    Path exe;
    Path log;
    Path option = "--log-file=";
    if (!s || !built_exe(exe, r, r->cfg.memory) || !join(log, r->dir, "memcheck.log")
        || strchr(log, '%') || !append(option, log)) {
        return;
    }
    Args args = {{"valgrind", "--tool=memcheck", "--leak-check=full", "--show-leak-kinds=all",
                  "--errors-for-leak-kinds=all", "--error-exitcode=99", option, exe}};
    bool ok = execute(r, s, args);
    if (file_state(log) == 1 && !copy(s->log, CAP, log)) {
        r->fault = true;
        return;
    }
    s->ok = (bool)(ok && load_text(&r->json, log) && leak_free(r->json.text)
        && copy(s->detail, CAP, "No reported errors or outstanding heap blocks in selected process"));
}
