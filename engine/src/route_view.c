#include "route_view.h"

#include "route_board_inner.h"

/* An index without some tracks and vias. */

static bool reserve(const CpBoardIndex *index, const CpRouteMemory *memory, CpRouteView *view)
{
    CpRouteArena arena = {memory->bytes, memory->size, 0U, false};
    CpBoardIndex *copy = &view->index;
    copy->tracks = cp_route_reserve(&arena, index->counts.tracks, sizeof *copy->tracks);
    copy->vias = cp_route_reserve(&arena, index->counts.vias, sizeof *copy->vias);
    copy->nets = cp_route_reserve(&arena, index->net_count, sizeof *copy->nets);
    copy->net_items = cp_route_reserve(&arena, index->net_item_count, sizeof *copy->net_items);
    view->tracks = cp_route_reserve(&arena, index->counts.tracks, sizeof *view->tracks);
    view->vias = cp_route_reserve(&arena, index->counts.vias, sizeof *view->vias);
    return (bool)!arena.full;
}

static void copy_tracks(const CpBoardIndex *index, const bool *left_out, CpRouteView *view)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        if (!left_out[i]) {
            view->index.tracks[count] = index->tracks[i];
            view->tracks[count] = i;
            count++;
        }
    }
    view->index.counts.tracks = count;
}

static void copy_vias(const CpBoardIndex *index, const bool *left_out, CpRouteView *view)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        if (!left_out[i]) {
            view->index.vias[count] = index->vias[i];
            view->vias[count] = i;
            count++;
        }
    }
    view->index.counts.vias = count;
}

/* The new number of a record. The numbers are in rising order. */
static uint32_t place_of(const uint32_t *numbers, uint32_t count, uint32_t number) // NOLINT(bugprone-easily-swappable-parameters)
{
    uint32_t low = 0U;
    uint32_t high = count;
    while (low < high) {
        const uint32_t middle = low + (high - low) / 2U;
        if (numbers[middle] < number) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    return low < count && numbers[low] == number ? low : CP_BOARD_NONE;
}

/* The record in the view: its index is CP_BOARD_NONE when it is gone. */
static CpBoardRef move_ref(const CpRouteView *view, CpBoardRef ref)
{
    CpBoardRef moved = ref;
    if (ref.kind == CP_BOARD_KIND_TRACK) {
        moved.index = place_of(view->tracks, view->index.counts.tracks, ref.index);
    } else if (ref.kind == CP_BOARD_KIND_VIA) {
        moved.index = place_of(view->vias, view->index.counts.vias, ref.index);
    } else {
        /* The other records keep their numbers. */
    }
    return moved;
}

/* The list of one net without the records that are gone. used is the number of all items before it, and the
 * result is the number after it. */
static uint32_t copy_net(const CpBoardIndex *index, CpRouteView *view, uint32_t number, uint32_t used) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBoardNet *net = &index->nets[number];
    CpBoardNet *own = &view->index.nets[number];
    uint32_t next = used;
    *own = *net;
    own->first_item = used;
    for (uint32_t i = 0U; i < net->item_count; ++i) {
        const CpBoardRef ref = move_ref(view, index->net_items[net->first_item + i]);
        if (ref.index != CP_BOARD_NONE) {
            view->index.net_items[next] = ref;
            next++;
        } else if (ref.kind == CP_BOARD_KIND_TRACK) {
            own->track_count--;
        } else {
            own->via_count--;
        }
    }
    own->item_count = next - used;
    return next;
}

static void copy_nets(const CpBoardIndex *index, CpRouteView *view)
{
    uint32_t used = 0U;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        used = copy_net(index, view, i, used);
    }
    view->index.counts.connected -= index->net_item_count - used;
    view->index.net_item_count = used;
}

bool cp_route_view_make(const CpBoardIndex *index, const bool *no_tracks, const bool *no_vias, // NOLINT(bugprone-easily-swappable-parameters)
                        const CpRouteMemory *memory, CpRouteView *view, CpError *error)
{
    view->index = *index;
    view->index.items = NULL;
    view->index.counts.items = 0U;
    if (!reserve(index, memory, view)) {
        return cp_route_refuse(error, "limit_exceeded",
            "The board is too large for the memory of the local router.");
    }
    copy_tracks(index, no_tracks, view);
    copy_vias(index, no_vias, view);
    copy_nets(index, view);
    return true;
}

CpBoardRef cp_route_view_source(const CpRouteView *view, CpBoardRef ref)
{
    CpBoardRef source = ref;
    if (ref.kind == CP_BOARD_KIND_TRACK && ref.index < view->index.counts.tracks) {
        source.index = view->tracks[ref.index];
    } else if (ref.kind == CP_BOARD_KIND_VIA && ref.index < view->index.counts.vias) {
        source.index = view->vias[ref.index];
    } else {
        /* The other records keep their numbers. */
    }
    return source;
}
