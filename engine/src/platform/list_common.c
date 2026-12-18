#include "platform.h"
#include "../text.h"

void cp_name_scan_init(CpNameScan *scan)
{
    if (scan == NULL) {
        return;
    }
    scan->count = 0U;
    scan->seen = 0U;
    scan->truncated = false;
    scan->failed = false;
}

bool cp_name_scan_add(CpNameScan *scan, const char *name,
                      char names[][CP_NAME_CAP], size_t max)
{
    if (scan == NULL || name == NULL || names == NULL) {
        return false;
    }
    if (cp_text_is(name, ".") || cp_text_is(name, "..")) {
        return true;
    }
    scan->seen++;
    if (scan->seen > max) {
        scan->truncated = true;
        return false;
    }
    if (!cp_copy(names[scan->count], CP_NAME_CAP, name)) {
        scan->truncated = true;
        return false;
    }
    scan->count++;
    return true;
}

void cp_name_scan_fail(CpNameScan *scan)
{
    if (scan != NULL) {
        scan->failed = true;
    }
}

CpScanStatus cp_name_scan_status(const CpNameScan *scan)
{
    if (scan == NULL || scan->failed) {
        return CP_SCAN_ERROR;
    }
    if (scan->truncated) {
        return CP_SCAN_TRUNCATED;
    }
    return CP_SCAN_OK;
}

static void name_swap(char left[CP_NAME_CAP], char right[CP_NAME_CAP])
{
    char held[CP_NAME_CAP];
    if (!cp_copy(held, sizeof held, left)
        || !cp_copy(left, CP_NAME_CAP, right)) {
        return;
    }
    if (!cp_copy(right, CP_NAME_CAP, held)) {
        return;
    }
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
static size_t name_lowest(char names[][CP_NAME_CAP], size_t start,
                          size_t limit)
{
    size_t best = start;
    for (size_t j = start + 1U; j < limit; ++j) {
        if (cp_string_compare(names[best], names[j]) > 0) {
            best = j;
        }
    }
    return best;
}

void cp_name_sort(char names[][CP_NAME_CAP], size_t count)
{
    if (names == NULL) {
        return;
    }
    size_t limit = count < CP_MAX_SCAN_ENTRIES ? count : CP_MAX_SCAN_ENTRIES;
    for (size_t i = 0U; i + 1U < limit; ++i) {
        size_t best = name_lowest(names, i, limit);
        if (best != i) {
            name_swap(names[i], names[best]);
        }
    }
}
