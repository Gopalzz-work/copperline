#include "index_sort.h"

/* Move the item at root down to its place in the heap of this size. */
static void sift(size_t *items, size_t root, size_t size, // NOLINT(bugprone-easily-swappable-parameters)
                 CpIndexCompare compare, const void *context)
{
    const size_t item = items[root];
    size_t hole = root;
    size_t child = 2U * root + 1U;
    while (child < size) {
        if (child + 1U < size
            && compare(context, items[child], items[child + 1U]) < 0) {
            child++;
        }
        if (compare(context, item, items[child]) >= 0) {
            break;
        }
        items[hole] = items[child];
        hole = child;
        child = 2U * hole + 1U;
    }
    items[hole] = item;
}

void cp_index_sort(size_t *items, size_t count, CpIndexCompare compare,
                   const void *context)
{
    if (items == NULL || compare == NULL || count < 2U) {
        return;
    }
    for (size_t i = count / 2U; i > 0U; --i) {
        sift(items, i - 1U, count, compare, context);
    }
    for (size_t last = count - 1U; last > 0U; --last) {
        const size_t top = items[0];
        items[0] = items[last];
        items[last] = top;
        sift(items, 0U, last, compare, context);
    }
}

void cp_index_order(size_t *items, size_t count, CpIndexCompare compare,
                    const void *context)
{
    if (items == NULL) {
        return;
    }
    for (size_t i = 0U; i < count; ++i) {
        items[i] = i;
    }
    cp_index_sort(items, count, compare, context);
}
