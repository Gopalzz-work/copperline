#include "geom_net.h"

/* The layers of one net and the links between them. */

static CpGeomStatus check_net(const CpGeomNet *net)
{
    if (net->layers == NULL || net->depth == NULL || net->layer_count == 0U
        || net->layer_count > (uint32_t)CP_GEOM_MAX_LAYERS
        || (net->link_count > 0U && (net->links == NULL || net->state == NULL))) {
        return CP_GEOM_BAD_INPUT;
    }
    for (uint32_t i = 0U; i < net->layer_count; ++i) {
        if (net->layers[i].status != CP_GEOM_OK) {
            return net->layers[i].status;
        }
        if (net->layers[i].memory != net->layers[0].memory) {
            return CP_GEOM_BAD_INPUT;
        }
    }
    uint64_t places = (uint64_t)net->link_count * net->layer_count;
    if (places > net->state_capacity || places > (uint64_t)(INT32_MAX / 4)) {
        return CP_GEOM_FULL;
    }
    return CP_GEOM_OK;
}

static CpGeomStatus check_link(const CpGeomNet *net, const CpGeomLink *link)
{
    uint32_t unknown = net->layer_count < 32U ? link->layers >> net->layer_count : 0U;
    if (link->width <= 0 || link->layers == 0U || unknown != 0U) {
        return CP_GEOM_BAD_INPUT;
    }
    return cp_geom_in_range(link->at) ? CP_GEOM_OK : CP_GEOM_OUT_OF_RANGE;
}

/* Find the copper of one link on one layer, and add it to the list of the
 * triangle. */
static void join(CpGeomNet *net, uint32_t link, uint32_t layer)
{
    uint32_t place = link * net->layer_count + layer;
    CpGeomMesh *mesh = &net->layers[layer];
    CpGeomLinkState state = {
        .back = CP_GEOM_NONE, .triangle = CP_GEOM_NONE, .next = CP_GEOM_NONE};
    if (((net->links[link].layers >> layer) & 1U) != 0U) {
        int32_t index = cp_geom_tri_best(mesh, net->links[link].at);
        CpGeomTriangle *triangle = &mesh->triangles[index];
        if (triangle->part > 0) {
            state.triangle = index;
            state.next = triangle->port;
            triangle->port = (int32_t)place;
            net->joints++;
        } else {
            net->joints_skipped++;
        }
    }
    net->state[place] = state;
}

CpGeomStatus cp_geom_net_init(CpGeomNet *net)
{
    net->status = CP_GEOM_NOT_READY;
    net->joints = 0U;
    net->joints_skipped = 0U;
    net->measured = false;
    CpGeomStatus status = check_net(net);
    for (uint32_t i = 0U; status == CP_GEOM_OK && i < net->link_count; ++i) {
        status = check_link(net, &net->links[i]);
    }
    if (status != CP_GEOM_OK) {
        return status;
    }
    CpGeomMemory *memory = net->layers[0].memory;
    memory->stamp = memory->stamp == UINT32_MAX ? 1U : memory->stamp + 1U;
    net->stamp = memory->stamp;
    for (uint32_t layer = 0U; layer < net->layer_count; ++layer) {
        net->layers[layer].stamp = net->stamp;
        for (uint32_t i = 0U; i < net->layers[layer].triangle_count; ++i) {
            net->layers[layer].triangles[i].port = CP_GEOM_NONE;
            net->layers[layer].triangles[i].circle = CP_GEOM_NONE;
        }
    }
    for (uint32_t link = 0U; link < net->link_count; ++link) {
        for (uint32_t layer = 0U; layer < net->layer_count; ++layer) {
            join(net, link, layer);
        }
    }
    net->status = CP_GEOM_OK;
    return CP_GEOM_OK;
}

/* The triangles still have the places of the links of the net. A search does not use them,
 * because joints is 0. */
CpGeomStatus cp_geom_net_layer(const CpGeomNet *net, uint32_t layer, CpGeomNet *single)
{
    const CpGeomNet empty = {.status = net->status};
    *single = empty;
    if (net->status == CP_GEOM_OK && layer >= net->layer_count) {
        single->status = CP_GEOM_BAD_INPUT;
    }
    if (single->status == CP_GEOM_OK) {
        single->layers = &net->layers[layer];
        single->depth = &net->depth[layer];
        single->layer_count = 1U;
        single->stamp = net->stamp;
    }
    return single->status;
}

/* ---- Ports --------------------------------------------------------------- */

typedef struct {
    const CpGeomPort *ports;
    uint32_t count;
} PortList;

static CpGeomStatus find_ports(const CpGeomNet *net, PortList list,
                               int32_t triangles[CP_GEOM_MAX_PORTS], uint32_t *skipped)
{
    uint32_t found = 0U;
    int32_t near = CP_GEOM_NONE;
    if (list.ports == NULL || list.count == 0U
        || list.count > (uint32_t)CP_GEOM_MAX_PORTS) {
        return CP_GEOM_BAD_INPUT;
    }
    for (uint32_t i = 0U; i < list.count; ++i) {
        const CpGeomPort *port = &list.ports[i];
        if (port->layer >= net->layer_count) {
            return CP_GEOM_BAD_INPUT;
        }
        if (!cp_geom_in_range(port->at)) {
            return CP_GEOM_OUT_OF_RANGE;
        }
        const CpGeomMesh *mesh = &net->layers[port->layer];
        /* The ports of one pad are near to each other. */
        near = i > 0U && port->layer == list.ports[i - 1U].layer ? near : CP_GEOM_NONE;
        near = cp_geom_tri_best_from(mesh, near, port->at);
        triangles[i] = near;
        if (mesh->triangles[triangles[i]].part > 0) {
            found++;
        } else {
            triangles[i] = CP_GEOM_NONE;
        }
    }
    *skipped += list.count - found;
    return found > 0U ? CP_GEOM_OK : CP_GEOM_OFF_COPPER;
}

CpGeomStatus cp_geom_ends_find(const CpGeomNet *net, const CpGeomEnds *ends,
                               CpGeomPlaces *places)
{
    if (net->status != CP_GEOM_OK) {
        return net->status;
    }
    for (uint32_t i = 0U; i < net->layer_count; ++i) {
        if (net->layers[i].status != CP_GEOM_OK || net->layers[i].stamp != net->stamp) {
            return CP_GEOM_NOT_READY;
        }
    }
    if (net->layers[0].memory->steps == NULL) {
        return CP_GEOM_FULL;
    }
    places->skipped = 0U;
    const PortList from = {ends->from, ends->from_count};
    const PortList to = {ends->to, ends->to_count};
    CpGeomStatus first = find_ports(net, from, places->from, &places->skipped);
    CpGeomStatus second = find_ports(net, to, places->to, &places->skipped);
    /* A problem of the input comes before a result. */
    if (first == CP_GEOM_OK || (first == CP_GEOM_OFF_COPPER && second != CP_GEOM_OK)) {
        return second;
    }
    return first;
}

/* ---- Queue --------------------------------------------------------------- */

CpGeomHeap cp_geom_heap(const CpGeomNet *net)
{
    CpGeomHeap heap = {
        net->layers[0].memory->steps, net->layers[0].memory->step_capacity, 0U
    };
    return heap;
}

bool cp_geom_heap_push(CpGeomHeap *heap, const CpGeomStep *step)
{
    if (heap->count >= heap->capacity) {
        return false;
    }
    uint32_t place = heap->count;
    heap->count++;
    while (place > 0U && step->key < heap->steps[(place - 1U) / 2U].key) {
        heap->steps[place] = heap->steps[(place - 1U) / 2U];
        place = (place - 1U) / 2U;
    }
    heap->steps[place] = *step;
    return true;
}

bool cp_geom_heap_pop(CpGeomHeap *heap, CpGeomStep *step)
{
    if (heap->count == 0U) {
        return false;
    }
    *step = heap->steps[0];
    heap->count--;
    const CpGeomStep last = heap->steps[heap->count];
    uint32_t place = 0U;
    uint32_t child = 1U;
    while (child < heap->count) {
        if (child + 1U < heap->count && heap->steps[child + 1U].key < heap->steps[child].key) {
            child++;
        }
        if (heap->steps[child].key >= last.key) {
            break;
        }
        heap->steps[place] = heap->steps[child];
        place = child;
        child = 2U * place + 1U;
    }
    heap->steps[place] = last;
    return true;
}
