#include "route_board_inner.h"

#include <string.h>

/* The names of the objects in the way, and the edits for the new copper. */

CpRouteObject cp_route_board_object(uint32_t object)
{
    const uint32_t kind = object >> (uint32_t)CP_ROUTE_OBJECT_SHIFT;
    CpRouteObject found = {CP_ROUTE_ON_BOARD,
                           {CP_BOARD_KIND_NONE, object & (uint32_t)CP_ROUTE_OBJECT_MASK}};
    if (kind == (uint32_t)CP_ROUTE_OBJECT_EDGE) {
        found.kind = CP_ROUTE_ON_EDGE;
    } else if (kind == (uint32_t)CP_ROUTE_OBJECT_NEW) {
        found.kind = CP_ROUTE_ON_NEW;
    } else {
        found.ref.kind = (CpBoardKind)kind;
    }
    return found;
}

/* ---- Edits ----------------------------------------------------------------- */

/* A name that is not in the text yet is added to it. The text has one name after
 * another, each with its null byte. */
static const char *put_name(const CpRouteBoard *work, CpRouteBoardEdits *edits, size_t *used,
                            CpBoardText name)
{
    char *start = &edits->text[*used];
    if (*used >= edits->text_capacity
        || !cp_board_text_copy(work->source.index, name, start, edits->text_capacity - *used)) {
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
    if (!work->checked) {
        return cp_route_refuse(error, "not_checked",
            "The new copper was not checked after its last change, or the check refused it.");
    }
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
        spec.net = put_name(work, edits, &used, work->source.index->nets[copper->net].name);
        spec.layer = via ? NULL
            : put_name(work, edits, &used, work->source.index->layers[copper->layer].name);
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
