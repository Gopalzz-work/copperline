#include "route_board_inner.h"

#include <string.h>

/* The names of the objects in the way, and the edits for the new copper. */

/* ---- Objects in the way --------------------------------------------------- */

static uint64_t apart(int32_t first, int32_t second)
{
    const int64_t gap = (int64_t)first - second;
    return (uint64_t)(gap < 0 ? -gap : gap);
}

static uint64_t box_difference(const CpBoardBox *first, const CpBoardBox *second)
{
    return apart(first->min.x, second->min.x) + apart(first->min.y, second->min.y)
        + apart(first->max.x, second->max.x) + apart(first->max.y, second->max.y);
}

/* What to look for in the index. net is CP_BOARD_NONE for an area, which can come from
 * an object with or without a net. */
typedef struct {
    CpBoardLayerSet layers;
    CpBoardBox box;
    CpBoardPoint at;
    uint32_t net;
    bool each_net;
} Wanted;

/* The object with the box that is most like the box of the item. */
static CpRouteObject find_object(const CpBoardIndex *index, const Wanted *wanted)
{
    const CpBoardSearch search = {wanted->layers, wanted->box};
    CpRouteObject found = {CP_ROUTE_ON_OTHER, {CP_BOARD_KIND_NONE, 0U}, wanted->at};
    CpBoardRef ref = {CP_BOARD_KIND_NONE, 0U};
    uint64_t best = UINT64_MAX;
    while (cp_board_search_next(index, &search, &ref)) {
        CpBoardFacts facts;
        if (!cp_board_facts(index, ref, &facts) || (!wanted->each_net && facts.net != wanted->net)) {
            continue;
        }
        const uint64_t difference = box_difference(&facts.box, &wanted->box);
        if (difference < best) {
            best = difference;
            found.kind = CP_ROUTE_ON_BOARD;
            found.ref = ref;
        }
    }
    return found;
}

static CpRouteObject find_area(const CpRouteBoard *work, uint32_t number)
{
    const CpDsnJob *job = &work->board->job;
    const CpDsnKeepout *area = &job->keepouts[number];
    const CpGeomShape shape = cp_route_shape(job, &area->shape);
    Wanted wanted = {area->layers, {{0, 0}, {0, 0}}, shape.points[0], CP_BOARD_NONE, true};
    (void)cp_geom_box(&shape, &wanted.box);
    return find_object(work->index, &wanted);
}

static CpRouteObject find_wire(const CpRouteBoard *work, uint32_t number)
{
    const CpDsnWire *wire = &work->board->job.wires[number];
    const CpGeomShape shape = {wire->ends, 2U, wire->width / 2, false};
    Wanted wanted = {{{0U, 0U}}, {{0, 0}, {0, 0}}, wire->ends[0], wire->net, false};
    wanted.layers = cp_dsn_layer_only(wire->layer);
    /* The job has a number for copper without a net. */
    wanted.net = wire->net < work->index->net_count ? wire->net : CP_BOARD_NONE;
    (void)cp_geom_box(&shape, &wanted.box);
    return find_object(work->index, &wanted);
}

/* A via that the job has as a pad. */
static CpRouteObject find_via(const CpRouteBoard *work, uint32_t number)
{
    const CpBoardPoint at = work->board->job.pads[number].position;
    CpRouteObject object = {CP_ROUTE_ON_OTHER, {CP_BOARD_KIND_NONE, 0U}, at};
    for (uint32_t i = 0U; i < work->index->counts.vias; ++i) {
        const CpBoardPoint place = work->index->vias[i].position;
        if (place.x == at.x && place.y == at.y) {
            object.kind = CP_ROUTE_ON_BOARD;
            object.ref.kind = CP_BOARD_KIND_VIA;
            object.ref.index = i;
            return object;
        }
    }
    return object;
}

CpRouteObject cp_route_board_object(const CpRouteBoard *work, uint32_t object)
{
    const uint32_t kind = object >> (uint32_t)CP_ROUTE_OBJECT_SHIFT;
    const uint32_t number = object & (uint32_t)CP_ROUTE_OBJECT_MASK;
    CpRouteObject found = {CP_ROUTE_ON_EDGE, {CP_BOARD_KIND_NONE, 0U}, {0, 0}};
    switch (kind) {
    case CP_ROUTE_OBJECT_EDGE:
        return found;
    case CP_ROUTE_OBJECT_AREA:
        return find_area(work, number);
    case CP_ROUTE_OBJECT_WIRE:
        return find_wire(work, number);
    case CP_ROUTE_OBJECT_VIA_PAD:
        return find_via(work, number);
    case CP_ROUTE_OBJECT_NEW:
        found.kind = CP_ROUTE_ON_NEW;
        found.ref.index = number;
        found.at = work->copper[number].points[0];
        return found;
    default:
        found.kind = CP_ROUTE_ON_BOARD;
        found.ref.kind = (CpBoardKind)kind;
        found.ref.index = number;
        return found;
    }
}

/* ---- Edits ----------------------------------------------------------------- */

/* A name that is not in the text yet is added to it. The text has one name after
 * another, each with its null byte. */
static const char *put_name(const CpRouteBoard *work, CpRouteBoardEdits *edits, size_t *used,
                            CpBoardText name)
{
    char *start = &edits->text[*used];
    if (*used >= edits->text_capacity
        || !cp_board_text_copy(work->index, name, start, edits->text_capacity - *used)) {
        return NULL;
    }
    const size_t len = strlen(start) + 1U;
    for (size_t at = 0U; at < *used; at += strlen(&edits->text[at]) + 1U) {
        if (strcmp(&edits->text[at], start) == 0) {
            return &edits->text[at];
        }
    }
    *used += len;
    return start;
}

bool cp_route_board_edits(const CpRouteBoard *work, CpRouteBoardEdits *edits, CpError *error)
{
    static const CpBoardOp no_op = {0};
    static const CpObjectSpec no_spec = {0};
    size_t used = 0U;
    edits->count = 0U;
    if (work->copper_count > edits->capacity) {
        return cp_route_refuse(error, "limit_exceeded", "There is no space for all edits.");
    }
    for (uint32_t i = 0U; i < work->copper_count; ++i) {
        const CpRouteNew *copper = &work->copper[i];
        CpObjectSpec spec = no_spec;
        CpBoardOp op = no_op;
        const bool via = (bool)(copper->drill > 0);
        spec.type = via ? CP_NAME_VIA : CP_NAME_SEGMENT;
        spec.points = copper->points;
        spec.point_count = via ? 1U : 2U;
        spec.net = put_name(work, edits, &used, work->index->nets[copper->net].name);
        spec.layer = via ? NULL
            : put_name(work, edits, &used, work->index->layers[copper->layer].name);
        if (spec.net == NULL || (!via && spec.layer == NULL)) {
            return cp_route_refuse(error, "limit_exceeded",
                                   "There is no space for the names of the nets.");
        }
        spec.width = via ? 0 : copper->size;
        spec.size = via ? copper->size : 0;
        spec.drill = copper->drill;
        edits->specs[i] = spec;
        op.kind = CP_EDIT_CREATE;
        op.create = &edits->specs[i];
        edits->ops[i] = op;
    }
    edits->count = work->copper_count;
    return true;
}
