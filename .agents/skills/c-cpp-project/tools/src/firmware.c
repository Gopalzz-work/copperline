// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include "verify.h"
#include "platform/platform.h"
#include <stdio.h>

static bool indexes(Run *r)
{
    Step *s = begin(r, "ARDUINO INDEXES", true);
    Args args = {{"arduino-cli", "config", "get", "directories.data", "--json"}};
    if (!s || !execute(r, s, args) || !load_text(&r->json, s->log) || !decode(&r->json)) {
        return false;
    }
    const char *data = string_at(&r->json, 1);
    Path path;
    s->ok = (bool)(absolute(data) && printable(data)
        && join(path, data, "package_index.json") && file_state(path) == 1
        && join(path, data, "library_index.json") && file_state(path) == 1
        && copy(s->detail, CAP, "Local indexes present"));
    return s->ok;
}

void firmware(Run *r)
{
    if (!r || !r->cfg.nboards || r->cfg.nboards > BOARDS || !indexes(r)) {
        return;
    }
    for (size_t i = 0; i < r->cfg.nboards; ++i) {
        const Board *b = &r->cfg.boards[i];
        Step *s = begin(r, b->fqbn, true);
        Path dir;
        Path sketch;
        if (!s || !join(dir, r->dir, "board-") || !decimal(dir, i, 1)
            || !inside(sketch, r->root, b->sketch)) {
            return;
        }
        Args args = {{"arduino-cli", "compile", "--json", "--warnings", "all",
                      "--fqbn", b->fqbn, "--build-path", dir, sketch}};
        s->ok = (bool)(execute(r, s, args) && load_text(&r->json, s->log)
            && decode(&r->json) && budget(&r->json, b, s->detail));
    }
}
