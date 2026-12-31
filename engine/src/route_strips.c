#include "route_inner.h"

/* The sides of large outlines in horizontal strips.
 *
 * The filled copper of a zone can have thousands of sides, and most of them are far from a new
 * line. Each strip has the list of the sides that touch it, so a measurement needs only the sides
 * in the strips near the line. The strips do not change a result, only its time. An outline without
 * strips is measured with all its sides. */

enum {
    /* An outline with less sides is fast without strips. */
    LARGE = 48,
    SIDES_PER_STRIP = 4,
    MAX_STRIPS = 512,
    /* A side can touch more than one strip. The lists have at most this number for each side. */
    MAX_ENTRIES = 6,
    /* The strips use at most this part of the memory. */
    MEMORY_PART = 8
};

static bool is_large(const CpRouteItem *item)
{
    return (bool)(item->shape.filled && item->shape.count >= (uint32_t)LARGE);
}

static uint32_t strip_at(const CpRouteStrips *strips, int64_t y)
{
    const int64_t number = (y - strips->top) / strips->height;
    if (y < strips->top) {
        return 0U;
    }
    return number >= (int64_t)strips->count ? strips->count - 1U : (uint32_t)number;
}

/* The first and the last strip of a side. */
static CpRouteRows rows_of_side(const CpRouteStrips *strips, CpGeomSide side)
{
    const bool down = (bool)(side.from.y <= side.to.y);
    const CpRouteRows rows = {strip_at(strips, down ? side.from.y : side.to.y),
                              strip_at(strips, down ? side.to.y : side.from.y)};
    return rows;
}

/* The number of entries in all lists. */
static uint64_t count_entries(const CpRouteStrips *strips, const CpGeomShape *shape)
{
    uint64_t total = 0U;
    for (uint32_t i = 0U; i < shape->count; ++i) {
        const CpRouteRows rows = rows_of_side(strips, cp_geom_shape_side(shape, i));
        total += (uint64_t)(rows.last - rows.first) + 1U;
    }
    return total;
}

/* Take as many strips as possible, but not more entries than the limit. */
static uint64_t choose_height(CpRouteStrips *strips, const CpGeomShape *shape, int64_t high)
{
    const uint32_t wanted = shape->count / (uint32_t)SIDES_PER_STRIP;
    uint64_t total = UINT64_MAX;
    strips->count = wanted < (uint32_t)MAX_STRIPS ? wanted : (uint32_t)MAX_STRIPS;
    while (total > (uint64_t)MAX_ENTRIES * shape->count) {
        strips->count = total == UINT64_MAX ? strips->count : strips->count / 2U + 1U;
        strips->height = high / (int64_t)strips->count + 1;
        total = count_entries(strips, shape);
    }
    return total;
}

static void fill_lists(const CpRouteStrips *strips, const CpGeomShape *shape)
{
    uint32_t total = 0U;
    for (uint32_t i = 0U; i <= strips->count; ++i) {
        strips->first[i] = 0U;
    }
    for (uint32_t i = 0U; i < shape->count; ++i) {
        const CpRouteRows rows = rows_of_side(strips, cp_geom_shape_side(shape, i));
        for (uint32_t k = rows.first; k <= rows.last; ++k) {
            strips->first[k]++;
        }
    }
    for (uint32_t i = 0U; i <= strips->count; ++i) {
        total += strips->first[i];
        strips->first[i] = total;
    }
    /* Each strip now has the end of its list, and the writing goes to its start. */
    for (uint32_t i = 0U; i < shape->count; ++i) {
        const CpRouteRows rows = rows_of_side(strips, cp_geom_shape_side(shape, i));
        for (uint32_t k = rows.first; k <= rows.last; ++k) {
            strips->first[k]--;
            strips->list[strips->first[k]] = i;
        }
    }
}

/* Make the strips of one item. Return false when there is no memory for them. */
static bool make_strips(CpRouteRun *run, uint32_t index, size_t limit) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpGeomShape *shape = &run->scene->items[index].shape;
    const CpBoardBox *box = &run->boxes[index];
    CpRouteArena *arena = &run->arena;
    CpRouteStrips *strips = &run->strips[run->strip_count];
    *strips = (CpRouteStrips){0};
    strips->item = index;
    strips->top = box->min.y;
    const uint64_t total = choose_height(strips, shape, (int64_t)box->max.y - box->min.y);
    const uint64_t bytes = (total + strips->count + 2U) * sizeof *strips->list;
    if (bytes > limit || arena->used > limit - (size_t)bytes) {
        return false;
    }
    strips->first = cp_route_reserve(arena, (size_t)strips->count + 1U, sizeof *strips->first);
    strips->list = cp_route_reserve(arena, (size_t)total, sizeof *strips->list);
    if (strips->first == NULL || strips->list == NULL) {
        return false;
    }
    fill_lists(strips, shape);
    run->strip_count++;
    return true;
}

void cp_route_make_strips(CpRouteRun *run)
{
    const uint32_t items = run->scene->item_count;
    const size_t limit = run->arena.used + run->arena.size / (size_t)MEMORY_PART;
    uint32_t large = 0U;
    for (uint32_t i = 0U; i < items; ++i) {
        large += is_large(&run->scene->items[i]) ? 1U : 0U;
    }
    run->strip_count = 0U;
    if (large == 0U || large * sizeof *run->strips > run->arena.size / (size_t)MEMORY_PART) {
        return;
    }
    run->strips = cp_route_reserve(&run->arena, large, sizeof *run->strips);
    bool room = (bool)(run->strips != NULL);
    for (uint32_t i = 0U; i < items && room; ++i) {
        room = !is_large(&run->scene->items[i]) || make_strips(run, i, limit);
    }
    /* Without this memory, the lines are only slower. */
    run->arena.full = false;
}

const CpRouteStrips *cp_route_strips_of(const CpRouteRun *run, uint32_t index)
{
    uint32_t low = 0U;
    uint32_t high = run->strip_count;
    while (low < high) {
        const uint32_t middle = low + (high - low) / 2U;
        if (run->strips[middle].item < index) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low < run->strip_count && run->strips[low].item == index ? &run->strips[low] : NULL;
}

CpRouteRows cp_route_strip_rows(const CpRouteStrips *strips, const CpBoardBox *box, int64_t margin)
{
    const CpRouteRows rows = {strip_at(strips, box->min.y - margin),
                              strip_at(strips, box->max.y + margin)};
    return rows;
}
