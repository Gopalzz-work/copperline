#include <stdio.h>
#include <string.h>
#include "recognise_list.h"

enum {
    LINES_MAX = 2048,
    PARTS_MAX = 512
};

size_t test_list_objects(const CpOblSet *set, const CpObligation *item, char *out, size_t cap)
{
    size_t used = 0U;
    out[0] = '\0';
    for (size_t i = 0U; i < item->object_count && used + 128U < cap; ++i) {
        const CpOblObject *object = cp_obl_object(set, item, i);
        char role = 'A';
        if (object->role == CP_OBL_ROLE_SUBJECT) {
            role = 'S';
        } else if (object->role == CP_OBL_ROLE_SERVES) {
            role = 'V';
        } else if (object->role == CP_OBL_ROLE_REFERENCE) {
            role = 'R';
        }
        char rank[8] = "";
        if (object->rank > 0U) {
            (void)snprintf(rank, sizeof rank, "%u", (unsigned)object->rank);
        }
        int written = snprintf(out + used, cap - used, "%s%c%s:%s", i == 0U ? "" : " ", role, rank,
                               object->name);
        used += written > 0 ? (size_t)written : 0U;
    }
    return used;
}

bool test_list_obligations(const CpOblSet *set, bool join, char out[LINES_CAP])
{
    static char objects[LINES_CAP];
    static char next[LINES_CAP];
    size_t used = 0U;
    out[0] = '\0';
    for (size_t i = 0U; i < set->count; ++i) {
        const CpObligation *item = &set->items[i];
        const CpOblRule *rule = cp_obl_rule(item->rule);
        size_t len = test_list_objects(set, item, objects, sizeof objects);
        next[0] = '\0';
        if (join && i + 1U < set->count) {
            (void)test_list_objects(set, &set->items[i + 1U], next, sizeof next);
        }
        bool same = (bool)(next[0] != '\0' && strcmp(objects, next) == 0);
        if (used + len + 128U >= (size_t)LINES_CAP) {
            return false;
        }
        int written = snprintf(out + used, (size_t)LINES_CAP - used, "%s%s%s%s",
                               rule->name, same ? " " : " | ", same ? "" : objects, same ? "" : "\n");
        used += written > 0 ? (size_t)written : 0U;
    }
    return true;
}

/* Find the start of each line. Return the number of lines. */
static size_t find_lines(const char *text, const char *lines[LINES_MAX])
{
    size_t count = 0U;
    const char *at = text;
    while (*at != '\0' && count < (size_t)LINES_MAX) {
        const char *end = strchr(at, '\n');
        lines[count] = at;
        count++;
        at = end == NULL ? at + strlen(at) : end + 1;
    }
    return count;
}

bool test_same_lines(const char *left, const char *right)
{
    static const char *a[LINES_MAX];
    static const char *b[LINES_MAX];
    static bool used[LINES_MAX];
    size_t count = find_lines(left, a);
    if (find_lines(right, b) != count || count == (size_t)LINES_MAX) {
        return false;
    }
    memset(used, 0, sizeof used);
    for (size_t i = 0U; i < count; ++i) {
        size_t len = strcspn(a[i], "\n");
        bool found = false;
        for (size_t k = 0U; k < count && !found; ++k) {
            found = (bool)(!used[k] && strcspn(b[k], "\n") == len && strncmp(a[i], b[k], len) == 0);
            used[k] = (bool)(used[k] || found);
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

/* The place of the part that comes at this position in the new order. */
static size_t place(size_t at, size_t count, unsigned order)
{
    size_t half = count / 2U;
    if (order == 0U) {
        return count - 1U - at;
    }
    if (order == 1U) {
        return (at + half) % count;
    }
    return at < half ? (at * 2U) + 1U : (at - half) * 2U;
}

bool test_reorder(const char *source, unsigned order, char out[LINES_CAP])
{
    static size_t starts[PARTS_MAX + 1];
    size_t count = 0U;
    size_t used = 0U;
    size_t len = strlen(source);
    for (size_t i = 0U; i < len; ++i) {
        bool first = (bool)(i == 0U || source[i - 1U] == '\n');
        if (first && source[i] != '.' && source[i] != '=') {
            if (count == (size_t)PARTS_MAX) {
                return false;
            }
            starts[count] = i;
            count++;
        }
    }
    starts[count] = len;
    if (len + 1U > (size_t)LINES_CAP || (len > 0U && source[len - 1U] != '\n')) {
        return false;
    }
    for (size_t i = 0U; i < count; ++i) {
        size_t part = place(i, count, order);
        size_t size = starts[part + 1U] - starts[part];
        memcpy(out + used, source + starts[part], size);
        used += size;
    }
    out[used] = '\0';
    return true;
}
