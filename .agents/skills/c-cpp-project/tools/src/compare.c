// SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note
#include "verify.h"
#include <string.h>

/* Fixed sample count: nearest-rank median and p95 are observations 16 and 30. */
enum { PAIRS = 31, MEDIAN = 15, P95 = 29 };
typedef struct {
    unsigned us[PAIRS];
    unsigned peak;
} Series;

static bool sample(const Json *j, size_t id, Series *series, size_t count)
{
    if (!j || !id || !series || count >= PAIRS) {
        return false;
    }
    unsigned time_us = 0;
    unsigned kib = 0;
    if (!number(j, field(j, id, "us"), &time_us, 2147483647U) || !time_us
        || !number(j, field(j, id, "kib"), &kib, 2147483647U) || !kib) {
        return false;
    }
    if (kib > series->peak) {
        series->peak = kib;
    }
    size_t at = count;
    for (; at > 0 && series->us[at - 1U] > time_us; --at) {
        series->us[at] = series->us[at - 1U];
    }
    series->us[at] = time_us;
    return true;
}

static bool equivalent(const Json *j, size_t baseline, size_t candidate)
{
    const char *a = string_at(j, field(j, baseline, "digest"));
    const char *b = string_at(j, field(j, candidate, "digest"));
    return (bool)(a && b && strlen(a) == 64U && strspn(a, "0123456789abcdef") == 64U
                  && strcmp(a, b) == 0);
}

static bool collect(const Json *j, Series *before, Series *after)
{
    size_t list = field(j, 1, "pairs");
    if (!list || j->token[list].kind != '[') {
        return false;
    }
    size_t count = 0;
    for (size_t i = list + 1U; i < j->token[list].next; i = j->token[i].next) {
        size_t a = field(j, i, "baseline");
        size_t b = field(j, i, "candidate");
        if (!equivalent(j, a, b) || !sample(j, a, before, count) || !sample(j, b, after, count)) {
            return false;
        }
        ++count;
    }
    return count == PAIRS;
}

static bool describe(Path out, const Series *series)
{
    return (bool)(decimal(out, series->us[MEDIAN], 1) && append(out, "/")
        && decimal(out, series->us[P95], 1) && append(out, " us, peak ")
        && decimal(out, series->peak, 1) && append(out, " KiB"));
}

bool compare(const Json *j, Path detail)
{
    if (!j || !detail) {
        return false;
    }
    unsigned factor = 0;
    unsigned cap = 0;
    Series before = {0};
    Series after = {0};
    if (!number(j, field(j, 1, "minSpeedup"), &factor, 1000000U) || !factor
        || !number(j, field(j, 1, "maxKiB"), &cap, 2147483647U) || !cap
        || !collect(j, &before, &after)) {
        return false;
    }
    return (bool)(copy(detail, CAP, "median/p95: ") && describe(detail, &before)
        && append(detail, " -> ") && describe(detail, &after)
        && append(detail, "; goal ") && decimal(detail, factor, 1) && append(detail, "x")
        && after.peak <= cap && after.peak <= before.peak
        && (uint64_t)factor * after.us[MEDIAN] <= before.us[MEDIAN]
        && (uint64_t)factor * after.us[P95] <= before.us[P95]);
}
