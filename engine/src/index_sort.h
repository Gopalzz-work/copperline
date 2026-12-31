#ifndef COPPERLINE_INDEX_SORT_H
#define COPPERLINE_INDEX_SORT_H

#include <stddef.h>

/* The order of two items: negative, zero or positive. */
typedef int (*CpIndexCompare)(const void *context, size_t left, size_t right);

/* Sort indexes in place without recursion. The time is bounded by
 * count * log(count) comparisons. Equal items keep no defined order, so a
 * comparison must end with the index if the order must be stable. */
void cp_index_sort(size_t *items, size_t count, CpIndexCompare compare,
                   const void *context);
/* Set items to 0, 1, 2 and so on, and sort it. */
void cp_index_order(size_t *items, size_t count, CpIndexCompare compare,
                    const void *context);

#endif
