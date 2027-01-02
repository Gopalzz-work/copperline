#include "route_move_inner.h"
#include "board_workspace.h"
#include "text.h"

/* The edits of a plan, and the record after them. */

enum {
    NAME_CAP = 4096
};

/* ---- Edits ----------------------------------------------------------------- */

/* Add the deletion of one own object. */
static bool put_deletion(const CpRoutePlan *plan, const CpBoardSource *source,
                         CpRouteBoardEdits *edits, size_t *used)
{
    static const CpBoardOp no_op = {0};
    CpBoardOp op = no_op;
    char *uuid = &edits->text[*used];
    if (edits->count >= edits->capacity || *used + (size_t)CP_OBJECT_UUID_CAP > edits->text_capacity
        || !cp_board_text_copy(plan->source.index, source->uuid, uuid, (size_t)CP_OBJECT_UUID_CAP)) {
        return false;
    }
    *used += (size_t)CP_OBJECT_UUID_CAP;
    op.kind = CP_EDIT_DELETE;
    op.uuid = uuid;
    edits->ops[edits->count] = op;
    edits->count++;
    return true;
}

static bool put_deletions(const CpRoutePlan *plan, CpRouteBoardEdits *edits, size_t *used)
{
    const CpBoardIndex *index = plan->source.index;
    bool good = true;
    for (uint32_t i = 0U; good && i < index->counts.tracks; ++i) {
        good = !plan->now.no_tracks[i] || put_deletion(plan, &index->tracks[i].source, edits, used);
    }
    for (uint32_t i = 0U; good && i < index->counts.vias; ++i) {
        good = !plan->now.no_vias[i] || put_deletion(plan, &index->vias[i].source, edits, used);
    }
    return good;
}

/* Give each new object its UUID. The batch would make the same one for an edit of a person with the same number
 * on the same board. When that person puts an old board back beside the new record, the edit would then be own.
 * So these UUIDs have another label. */
static void put_uuids(const CpRoutePlan *plan, const CpRouteBoardEdits *created, char *text)
{
    static const CpObjectText label = {"route", 5U};
    uint64_t seed = cp_board_hash_start();
    cp_hash_fnv1a_update(&seed, (const unsigned char *)plan->source.index->text, plan->source.index->len);
    for (uint32_t i = 0U; i < created->count; ++i) {
        char *uuid = &text[(size_t)i * (size_t)CP_OBJECT_UUID_CAP];
        cp_object_uuid_make(uuid, seed, label, i);
        created->specs[i].uuid = uuid;
    }
}

bool cp_route_plan_edits(const CpRoutePlan *plan, CpRouteBoardEdits *edits, CpError *error)
{
    size_t used = 0U;
    const size_t uuids = (size_t)plan->work.copper_count * (size_t)CP_OBJECT_UUID_CAP;
    edits->count = 0U;
    if (!plan->done) {
        return cp_route_refuse(error, "not_checked", "There is no plan with a successful check.");
    }
    if (!put_deletions(plan, edits, &used) || uuids > edits->text_capacity - used) {
        edits->count = 0U;
        return cp_route_refuse(error, "limit_exceeded", "There is no space for all edits.");
    }
    CpRouteBoardEdits created = {
        &edits->ops[edits->count], edits->specs, edits->capacity - edits->count,
        &edits->text[used + uuids], edits->text_capacity - used - uuids, 0U};
    if (!cp_route_board_edits(&plan->work, &created, error)) {
        edits->count = 0U;
        return false;
    }
    put_uuids(plan, &created, &edits->text[used]);
    edits->count += created.count;
    return true;
}

/* ---- The record ---------------------------------------------------------------- */

static bool no_space(CpError *error)
{
    return cp_route_refuse(error, "limit_exceeded", "The record of the routes is above a limit.");
}

static bool copy_name(CpRouteRecord *next, const char *name)
{
    const char *text = next->name_count < next->name_capacity ? cp_route_record_text(next, name) : NULL;
    if (text == NULL) {
        return false;
    }
    next->names[next->name_count] = text;
    next->name_count++;
    return true;
}

static bool copy_names(CpRouteRecord *next, const CpRouteRecord *old, uint32_t first, uint32_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    bool good = true;
    for (uint32_t i = 0U; good && i < count; ++i) {
        good = copy_name(next, old->names[first + i]);
    }
    return good;
}

/* Start a route with the request of the old record. */
static bool copy_request(const CpRoutePlan *plan, uint32_t number, CpRouteRecord *next)
{
    const CpRouteRecordRoute *old = &plan->source.record->routes[number];
    CpRouteRecordRoute route = *old;
    route.net = cp_route_record_text(next, old->net);
    route.first_pad = next->name_count;
    bool good = (bool)(route.net != NULL
                       && copy_names(next, plan->source.record, old->first_pad, old->pad_count));
    route.first_layer = next->name_count;
    good = (bool)(good && copy_names(next, plan->source.record, old->first_layer, old->layer_count));
    route.first_object = next->object_count;
    route.object_count = 0U;
    next->routes[next->route_count] = route;
    return good;
}

/* The name of a pad: its footprint, a point and its number. */
static bool put_pad(const CpBoardIndex *index, uint32_t pad, CpRouteRecord *next)
{
    char name[NAME_CAP] = "";
    char number[NAME_CAP] = "";
    if (pad >= index->counts.pads || index->pads[pad].footprint >= index->counts.footprints) {
        return false;
    }
    const CpBoardFootprint *footprint = &index->footprints[index->pads[pad].footprint];
    return cp_board_text_copy(index, footprint->reference, name, sizeof name)
        && cp_board_text_copy(index, index->pads[pad].number, number, sizeof number)
        && cp_append(name, sizeof name, ".") && cp_append(name, sizeof name, number)
        && copy_name(next, name);
}

static const char *put_text(const CpBoardIndex *index, CpBoardText text, CpRouteRecord *next)
{
    char copy[NAME_CAP] = "";
    return cp_board_text_copy(index, text, copy, sizeof copy) ? cp_route_record_text(next, copy) : NULL;
}

/* Start a route with the request of a task. */
static bool put_request(const CpRoutePlan *plan, uint32_t number, CpRouteRecord *next)
{
    const CpBoardIndex *index = plan->source.index;
    const CpRouteBoardNet *net = &plan->tasks[number].net;
    CpRouteRecordRoute route = {0};
    route.net = put_text(index, index->nets[net->net].name, next);
    route.first_pad = next->name_count;
    route.pad_count = net->pad_count;
    route.width = net->width > 0 ? net->width : 0;
    route.min_width = net->min_width > 0 ? net->min_width : 0;
    route.no_vias = net->no_vias;
    route.via_in_pad = net->via_in_pad;
    bool good = (bool)(route.net != NULL);
    for (uint32_t i = 0U; good && i < net->pad_count; ++i) {
        good = put_pad(index, net->pads[i], next);
    }
    route.first_layer = next->name_count;
    for (uint32_t i = 0U; good && i < index->copper_count && i < (uint32_t)CP_ROUTE_MAX_LAYERS; ++i) {
        if ((net->layers & 1U << i) != 0U) {
            char name[NAME_CAP] = "";
            good = (bool)(cp_board_text_copy(index, index->layers[i].name, name, sizeof name)
                          && copy_name(next, name));
        }
    }
    route.layer_count = next->name_count - route.first_layer;
    route.first_object = next->object_count;
    next->routes[next->route_count] = route;
    return good;
}

static bool put_object(CpRouteRecord *next, const CpRouteRecordObject *object)
{
    if (next->object_count >= next->object_capacity) {
        return false;
    }
    next->objects[next->object_count] = *object;
    next->object_count++;
    return true;
}

/* The old objects of a route that are still own and stay on the board. */
static bool put_old_objects(const CpRoutePlan *plan, uint32_t number, bool vias, CpRouteRecord *next)
{
    const CpRouteRecord *old = plan->source.record;
    const CpRouteRecordRoute *route = &old->routes[number];
    bool good = true;
    for (uint32_t i = 0U; good && i < route->object_count; ++i) {
        CpRouteRecordObject object = old->objects[route->first_object + i];
        if (!plan->own_objects[route->first_object + i] || (object.drill > 0) != vias) {
            continue;
        }
        object.layer = vias ? "" : cp_route_record_text(next, object.layer);
        good = (bool)(object.layer != NULL && put_object(next, &object));
    }
    return good;
}

/* The new objects of a request. Their UUIDs are in the changes of the batch. */
static bool put_new_objects(const CpRoutePlan *plan, uint32_t request, const CpBoardBatch *batch,
                            bool vias, CpRouteRecord *next)
{
    const CpBoardIndex *index = plan->source.index;
    bool good = true;
    for (uint32_t i = 0U; good && i < plan->now.count; ++i) {
        const CpRouteNew *copper = &plan->now.copper[i].copper;
        CpRouteRecordObject object = {{0}, {copper->points[0], copper->points[1]}, copper->size,
                                      copper->drill, ""};
        if (plan->now.copper[i].request != request || (copper->drill > 0) != vias) {
            continue;
        }
        object.layer = vias ? "" : put_text(index, index->layers[copper->layer].name, next);
        good = (bool)(object.layer != NULL
                      && cp_copy(object.uuid, sizeof object.uuid, batch->patches[plan->patches[i]].uuid)
                      && put_object(next, &object));
    }
    return good;
}

/* Find the change of the batch for each new piece. The deletions are the first edits. */
static bool find_patches(CpRoutePlan *plan, const CpBoardBatch *batch)
{
    uint32_t removed = 0U;
    bool good = (bool)(batch->state != CP_BATCH_EMPTY);
    for (uint32_t i = 0U; i < plan->source.index->counts.tracks; ++i) {
        removed += plan->now.no_tracks[i] ? 1U : 0U;
    }
    for (uint32_t i = 0U; i < plan->source.index->counts.vias; ++i) {
        removed += plan->now.no_vias[i] ? 1U : 0U;
    }
    for (uint32_t i = 0U; i < plan->now.count; ++i) {
        plan->patches[i] = CP_BOARD_NONE;
    }
    for (size_t i = 0U; good && i < batch->count; ++i) {
        const CpBatchPatch *patch = &batch->patches[i];
        if (patch->action == CP_BATCH_CREATED && patch->edit >= removed
            && patch->edit - removed < plan->now.count) {
            plan->patches[patch->edit - removed] = (uint32_t)i;
        }
    }
    for (uint32_t i = 0U; good && i < plan->now.count; ++i) {
        good = (bool)(plan->patches[i] != CP_BOARD_NONE
                      && batch->patches[plan->patches[i]].type
                          == (plan->now.copper[i].copper.drill > 0 ? CP_NAME_VIA : CP_NAME_SEGMENT));
    }
    return good;
}

/* The own objects that stay. */
static void mark_removed(CpRoutePlan *plan)
{
    const CpRouteOwn *own = plan->source.own;
    for (uint32_t i = 0U; i < plan->source.index->counts.tracks; ++i) {
        if (own->tracks[i] != CP_BOARD_NONE) {
            plan->own_objects[own->tracks[i]] = !plan->now.no_tracks[i];
        }
    }
    for (uint32_t i = 0U; i < plan->source.index->counts.vias; ++i) {
        if (own->vias[i] != CP_BOARD_NONE) {
            plan->own_objects[own->vias[i]] = !plan->now.no_vias[i];
        }
    }
}

/* Write one route. A route without an object is not in the record. */
static bool put_route(const CpRoutePlan *plan, uint32_t request, const CpBoardBatch *batch,
                      CpRouteRecord *next)
{
    const uint32_t routes = plan->source.record->route_count;
    const bool old = (bool)(request < routes);
    if (next->route_count >= next->route_capacity) {
        return false;
    }
    bool good = old ? copy_request(plan, request, next) : put_request(plan, request - routes, next);
    for (uint32_t kind = 0U; good && kind < 2U; ++kind) {
        const bool vias = (bool)(kind == 1U);
        good = (bool)((!old || put_old_objects(plan, request, vias, next))
                      && put_new_objects(plan, request, batch, vias, next));
    }
    CpRouteRecordRoute *route = &next->routes[next->route_count];
    route->object_count = next->object_count - route->first_object;
    next->route_count += route->object_count > 0U ? 1U : 0U;
    return good;
}

/* Has the request an object on the new board? */
static bool is_used(const CpRoutePlan *plan, uint32_t request)
{
    const CpRouteRecord *old = plan->source.record;
    bool found = false;
    for (uint32_t i = 0U; request < old->route_count && !found
             && i < old->routes[request].object_count; ++i) {
        found = plan->own_objects[old->routes[request].first_object + i];
    }
    for (uint32_t i = 0U; !found && i < plan->now.count; ++i) {
        found = (bool)(plan->now.copper[i].request == request);
    }
    return found;
}

bool cp_route_plan_record(CpRoutePlan *plan, const CpBoardBatch *batch, const char *board,
                          const CpRouteMemory *memory, CpRouteRecord *next, CpError *error)
{
    if (!plan->done) {
        return cp_route_refuse(error, "not_checked", "There is no plan with a successful check.");
    }
    if (!cp_route_record_can_replace(plan->source.record->state)) {
        return cp_route_refuse(error, "record_unusable",
            "The record of the routes cannot be used, so it stays as it is.");
    }
    if (!cp_route_record_init(next, 0U, memory)) {
        return no_space(error);
    }
    if (!find_patches(plan, batch)) {
        return cp_route_refuse(error, "invalid_route_batch",
                               "The batch does not have the edits of this plan.");
    }
    mark_removed(plan);
    next->board = cp_route_record_text(next, board);
    bool good = (bool)(next->board != NULL);
    for (uint32_t i = 0U; good && i < plan->request_count; ++i) {
        good = !is_used(plan, i) || put_route(plan, i, batch, next);
    }
    next->state = good ? CP_ROUTE_RECORD_GOOD : CP_ROUTE_RECORD_NOT_READ;
    return good || no_space(error);
}
