// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include "verify.h"
#include "platform/platform.h"
#include <stdio.h>
#include <string.h>

/* Each observation gets a fresh log. Never compare a stale or partial output. */
static bool observe(Run *r, Step *s, Args args, unsigned index)
{
    Path path;
    if (!r || !s || !*s->log || !copy(path, CAP, s->log) || !append(path, ".")
        || !decimal(path, index, 1) || file_state(path) != 0) {
        return false;
    }
    if (!launch(&args, path, 60)
        || !load_text(&r->json, path)) {
        s->ok = false;
        if (!copy(s->log, CAP, path) || !copy(s->detail, CAP, "Trial failed or exceeded 60 seconds")) {
            r->fault = true;
        }
        return false;
    }
    char *text = r->json.text;
    size_t n = strlen(text);
    if (n && text[n - 1U] == '\n') {
        text[--n] = '\0';
    }
    if (n && text[n - 1U] == '\r') {
        text[--n] = '\0';
    }
    return printable(text);
}

static bool record(Step *s, unsigned index, uint64_t ms)
{
    Path line = "sample ";
    if (!s || !decimal(line, index, 1) || !append(line, ": ") || !decimal(line, ms, 1)
        || !append(line, " ms\n")) {
        return false;
    }
    FILE *log = fopen(s->log, index == 0 ? "wbx" : "ab");
    if (!log) {
        return false;
    }
    bool ok = fputs(line, log) != EOF;
    return (bool)(fclose(log) == 0 && ok);
}

static bool trial_run(Run *r, Step *s, const Trial *trial, unsigned index, uint64_t *elapsed)
{
    Path exe;
    uint64_t start = 0;
    uint64_t end = 0;
    if (!built_exe(exe, r, trial->binary) || !clock_ms(&start)
        || !observe(r, s, (Args){{exe}}, index) || !clock_ms(&end) || end < start) {
        return false;
    }
    *elapsed = end - start;
    if (strcmp(r->json.text, trial->expect) != 0) {
        if (!copy(s->detail, CAP, "Output does not match expect. Check the numbered trial logs.")) {
            r->fault = true;
        }
        return false;
    }
    return record(s, index, *elapsed);
}

void measure(Run *r, const Trial *trial)
{
    if (!r || !trial || !trial->max_ms || r->fault) {
        return;
    }
    Step *s = begin(r, trial->frame ? "SIMULATE" : "PROFILE", true);
    uint64_t samples[9] = {0};
    uint64_t warmup = 0;
    if (!s || !trial_run(r, s, trial, 0, &warmup)) {
        return;
    }
    for (unsigned i = 0; i < 9; ++i) {
        uint64_t ms = 0;
        if (!trial_run(r, s, trial, i + 1U, &ms)) {
            return;
        }
        unsigned pos = i;
        for (; pos && samples[pos - 1U] > ms; --pos) {
            samples[pos] = samples[pos - 1U];
        }
        samples[pos] = ms;
    }
    s->ok = (bool)(copy(s->detail, CAP, "9 runs: median ") && decimal(s->detail, samples[4], 1)
        && append(s->detail, " ms, max ") && decimal(s->detail, samples[8], 1)
        && append(s->detail, " ms, limit ") && decimal(s->detail, trial->max_ms, 1)
        && append(s->detail, " ms") && samples[8] <= trial->max_ms);
}

/* Mutants are reviewed build targets. Crashes and timeouts are errors, not kills. */
static bool distinguish(Run *r, Step *s, const Args *pair, unsigned i, bool *different)
{
    Path expected;
    Path actual;
    if (!observe(r, s, pair[0], i * 4U) || !copy(expected, CAP, r->json.text)
        || !observe(r, s, pair[0], i * 4U + 1U) || strcmp(expected, r->json.text) != 0
        || !observe(r, s, pair[1], i * 4U + 2U) || !copy(actual, CAP, r->json.text)
        || !observe(r, s, pair[1], i * 4U + 3U) || strcmp(actual, r->json.text) != 0) {
        return false;
    }
    *different = strcmp(expected, r->json.text) != 0;
    return true;
}

void mutate(Run *r)
{
    if (!r || r->fault) {
        return;
    }
    Step *s = begin(r, "MUTATION", true);
    Path baseline;
    Path mutant;
    if (!s || !built_exe(baseline, r, r->cfg.baseline)
        || !built_exe(mutant, r, r->cfg.mutant) || !strcmp(baseline, mutant)) {
        return;
    }
    const unsigned boundaries[] = {0, 1, 2, 127, 128, 255, 256, 65535};
    unsigned differences = 0;
    for (unsigned i = 0; i < sizeof boundaries / sizeof boundaries[0]; ++i) {
        Path input = {0};
        Args pair[] = {{{baseline, input}}, {{mutant, input}}};
        bool different = false;
        if (!decimal(input, boundaries[i], 1) || !distinguish(r, s, pair, i, &different)) {
            return;
        }
        if (different) {
            ++differences;
        }
    }
    s->log[0] = '\0';
    s->ok = (bool)(copy(s->detail, CAP, "Different outputs: ") && decimal(s->detail, differences, 1)
        && append(s->detail, "/8 boundary inputs") && differences > 0);
}
