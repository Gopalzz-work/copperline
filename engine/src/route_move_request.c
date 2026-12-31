#include "route_move_inner.h"
#include "text.h"

/* The requests of the record and of the tasks, and the nets that can move. */

enum {
    NAME_CAP = 4096,
    /* The largest number of comparisons of a name with a pad. The other requests are then not usable,
     * so their nets do not move. */
    NAME_STEPS = 33554432
};

/* Does the pad have this name: its footprint, a point and its number? */
static bool has_name(const CpBoardIndex *index, const CpBoardPad *pad, const char *name)
{
    char own[NAME_CAP];
    size_t used = 0U;
    if (pad->footprint >= index->counts.footprints
        || !cp_board_text_copy(index, index->footprints[pad->footprint].reference, own, sizeof own)) {
        return false;
    }
    while (own[used] != '\0') {
        if (own[used] != name[used]) {
            return false;
        }
        used++;
    }
    return name[used] == '.' && cp_board_text_is(index, pad->number, &name[used + 1U]);
}

/* The only pad of the net with this name, or CP_BOARD_NONE. */
static uint32_t find_pad(const CpBoardIndex *index, uint32_t net, const char *name, uint64_t *steps)
{
    const CpBoardNet *record = &index->nets[net];
    uint32_t found = CP_BOARD_NONE;
    uint32_t count = 0U;
    *steps += record->item_count;
    for (uint32_t i = 0U; i < record->item_count && *steps < (uint64_t)NAME_STEPS; ++i) {
        const CpBoardRef ref = index->net_items[record->first_item + i];
        if (ref.kind == CP_BOARD_KIND_PAD && has_name(index, &index->pads[ref.index], name)) {
            found = ref.index;
            count++;
        }
    }
    /* Without a complete search, a second pad can have the name. */
    return count == 1U && *steps < (uint64_t)NAME_STEPS ? found : CP_BOARD_NONE;
}

/* The bit of a copper layer, or 0. */
static uint32_t find_layer(const CpBoardIndex *index, const char *name)
{
    for (uint32_t i = 0U; i < index->copper_count && i < (uint32_t)CP_ROUTE_MAX_LAYERS; ++i) {
        if (cp_board_text_is(index, index->layers[i].name, name)) {
            return 1U << i;
        }
    }
    return 0U;
}

static CpRouteRequest read_request(CpRoutePlan *plan, const CpRouteRecordRoute *route, uint64_t *steps)
{
    const CpRouteRecord *record = plan->source.record;
    const CpBoardIndex *index = plan->source.index;
    CpRouteRequest request = {{0}, true};
    CpRouteBoardNet *net = &request.net;
    net->net = cp_board_net_find(index, route->net);
    net->pads = &plan->pads[plan->pad_count];
    net->pad_count = route->pad_count;
    net->width = route->width;
    net->min_width = route->min_width;
    net->no_vias = route->no_vias;
    net->via_in_pad = route->via_in_pad;
    request.usable = (bool)(net->net != CP_BOARD_NONE);
    for (uint32_t i = 0U; request.usable && i < route->pad_count; ++i) {
        const uint32_t pad = find_pad(index, net->net, record->names[route->first_pad + i], steps);
        plan->pads[plan->pad_count] = pad;
        plan->pad_count++;
        request.usable = (bool)(pad != CP_BOARD_NONE);
    }
    for (uint32_t i = 0U; request.usable && i < route->layer_count; ++i) {
        const uint32_t layer = find_layer(index, record->names[route->first_layer + i]);
        net->layers |= layer;
        request.usable = (bool)(layer != 0U);
    }
    return request;
}

bool cp_route_plan_requests(CpRoutePlan *plan, CpError *error)
{
    const CpRouteRecord *record = plan->source.record;
    uint64_t steps = 0U;
    if (plan->request_count < record->route_count) {
        return cp_route_refuse(error, "limit_exceeded", "The record has too many routes.");
    }
    for (uint32_t i = 0U; i < record->route_count; ++i) {
        plan->requests[i] = read_request(plan, &record->routes[i], &steps);
    }
    for (uint32_t i = 0U; i < plan->task_count; ++i) {
        const CpRouteRequest request = {plan->tasks[i].net, true};
        plan->requests[record->route_count + i] = request;
    }
    return true;
}

/* The nets with own copper. */
static void mark_own(CpRoutePlan *plan)
{
    const CpBoardIndex *index = plan->source.index;
    const CpRouteOwn *own = plan->source.own;
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        if (own->tracks[i] != CP_BOARD_NONE) {
            plan->kinds[index->tracks[i].net] = (uint8_t)CP_ROUTE_OWN_MOVES;
        }
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        if (own->vias[i] != CP_BOARD_NONE) {
            plan->kinds[index->vias[i].net] = (uint8_t)CP_ROUTE_OWN_MOVES;
        }
    }
}

/* Does this route of the record have an object that is still own? */
static bool has_own(const CpRoutePlan *plan, uint32_t route)
{
    const CpRouteRecordRoute *known = &plan->source.record->routes[route];
    bool found = false;
    for (uint32_t i = 0U; !found && i < known->object_count; ++i) {
        found = plan->own_objects[known->first_object + i];
    }
    return found;
}

static void mark_objects(CpRoutePlan *plan)
{
    const CpBoardIndex *index = plan->source.index;
    const CpRouteOwn *own = plan->source.own;
    for (uint32_t i = 0U; i < plan->source.record->object_count; ++i) {
        plan->own_objects[i] = false;
    }
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        if (own->tracks[i] != CP_BOARD_NONE) {
            plan->own_objects[own->tracks[i]] = true;
        }
    }
    for (uint32_t i = 0U; i < index->counts.vias; ++i) {
        if (own->vias[i] != CP_BOARD_NONE) {
            plan->own_objects[own->vias[i]] = true;
        }
    }
}

/* The own copper of this net stays. */
static void keep_net(CpRoutePlan *plan, uint32_t net)
{
    if (net < plan->source.index->net_count && plan->kinds[net] == (uint8_t)CP_ROUTE_OWN_MOVES) {
        plan->kinds[net] = (uint8_t)CP_ROUTE_OWN_STAYS;
    }
}

/* A net with own copper can move when:
 *   - each of its requests can run again, and a router can connect it,
 *   - it has no teardrop, because KiCad makes that from the old track,
 *   - none of its own copper is at one of its zones,
 *   - its copper does not touch copper without a net or of another net. KiCad gives a drawing or a track
 *     without a net the net of the copper that touches it, and the check does not count its connections.
 * A net without own copper can move when it got copper in this call. A route without own copper does
 * not run again. */
void cp_route_plan_movable(CpRoutePlan *plan)
{
    const CpBoardIndex *index = plan->source.index;
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        plan->kinds[i] = (uint8_t)CP_ROUTE_OWN_NONE;
    }
    mark_own(plan);
    mark_objects(plan);
    for (uint32_t i = 0U; i < plan->source.record->route_count; ++i) {
        CpRouteRequest *request = &plan->requests[i];
        if (!has_own(plan, i)) {
            request->usable = false;
        } else if (!request->usable) {
            keep_net(plan, request->net.net);
        } else {
            /* This request can run again. */
        }
    }
    for (uint32_t i = 0U; i < index->counts.zones; ++i) {
        if (index->zones[i].teardrop || cp_route_plan_holds_zone(plan, &index->zones[i])) {
            keep_net(plan, index->zones[i].net);
        }
    }
    for (uint32_t i = 0U; i < index->net_count; ++i) {
        if (plan->board.uses[i] != CP_DSN_NET_ROUTED || plan->work.nets[i].contact) {
            keep_net(plan, i);
        }
    }
}
