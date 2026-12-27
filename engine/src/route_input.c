#include "route_inner.h"

/* Check the input of the router before any work. */

static CpRouteReason fail(const char **detail, const char *text, CpRouteReason reason)
{
    *detail = text;
    return reason;
}

static bool is_size(int32_t value)
{
    return (bool)(value >= 0 && value <= (int32_t)CP_ROUTE_MAX_SIZE_NM);
}

static bool in_range(const CpBoardBox *box)
{
    return (bool)(cp_geom_in_range(box->min) && cp_geom_in_range(box->max)
                  && box->min.x <= box->max.x && box->min.y <= box->max.y);
}

static bool has_layers(uint32_t layers, uint32_t count) // NOLINT(bugprone-easily-swappable-parameters)
{
    const uint32_t all = count >= (uint32_t)CP_ROUTE_MAX_LAYERS ? UINT32_MAX : (1U << count) - 1U;
    return (bool)(layers != 0U && (layers & ~all) == 0U);
}

static CpRouteReason check_rule(const CpRouteScene *scene, const CpRouteRule *rule,
                                const char **detail)
{
    if (rule->net == CP_BOARD_NONE) {
        return fail(detail, "net", CP_ROUTE_BAD_INPUT);
    }
    if (rule->min_width <= 0 || rule->width < rule->min_width || !is_size(rule->width)) {
        return fail(detail, "width", CP_ROUTE_BAD_INPUT);
    }
    if (!is_size(rule->clearance) || !is_size(rule->hole_clearance)
        || !is_size(rule->hole_to_hole)) {
        return fail(detail, "clearance", CP_ROUTE_BAD_INPUT);
    }
    const bool via = (bool)(rule->via_drill > 0 && rule->via_drill < rule->via_size
                            && is_size(rule->via_size));
    if (rule->via_size != 0 && !via) {
        return fail(detail, "via", CP_ROUTE_BAD_INPUT);
    }
    if (!has_layers(rule->layers, scene->layer_count)) {
        return fail(detail, "layers", CP_ROUTE_BAD_INPUT);
    }
    /* The copper of a track or via at the side of the region is in the range too. */
    const int32_t half = (rule->width > rule->via_size ? rule->width : rule->via_size) / 2 + 1;
    const CpBoardBox *region = &scene->region;
    const CpBoardBox copper = {{region->min.x - half, region->min.y - half},
                               {region->max.x + half, region->max.y + half}};
    return in_range(&copper) ? CP_ROUTE_REASON_NONE : fail(detail, "scene", CP_ROUTE_BAD_INPUT);
}

static CpRouteReason check_counts(const CpRouteScene *scene, const char **detail)
{
    if (scene->layer_count == 0U || (scene->items == NULL && scene->item_count > 0U)
        || !in_range(&scene->region)) {
        return fail(detail, "scene", CP_ROUTE_BAD_INPUT);
    }
    if (scene->layer_count > (uint32_t)CP_ROUTE_MAX_LAYERS) {
        return fail(detail, "layers", CP_ROUTE_TOO_LARGE);
    }
    if (scene->item_count > (uint32_t)CP_ROUTE_MAX_ITEMS) {
        return fail(detail, "items", CP_ROUTE_TOO_LARGE);
    }
    return CP_ROUTE_REASON_NONE;
}

static bool is_item(const CpRouteScene *scene, const CpRouteItem *item)
{
    const bool kind = (bool)(item->kind == CP_ROUTE_COPPER || item->kind == CP_ROUTE_HOLE
                             || item->kind == CP_ROUTE_EDGE || item->kind == CP_ROUTE_AREA);
    return (bool)(kind && is_size(item->clearance) && has_layers(item->layers, scene->layer_count)
                  && cp_geom_shape_check(&item->shape) == CP_GEOM_OK);
}

static bool is_end(const CpRouteScene *scene, const CpRouteEnd *end)
{
    return (bool)(end->group < (uint32_t)CP_ROUTE_MAX_GROUPS
                  && has_layers(end->layers, scene->layer_count)
                  && cp_geom_shape_check(&end->shape) == CP_GEOM_OK
                  && (end->shape.filled || end->shape.count <= 2U));
}

/* The number of the points of all items. The number of items must be checked before. */
static uint64_t item_points(const CpRouteScene *scene)
{
    uint64_t points = 0U;
    for (uint32_t i = 0U; i < scene->item_count; ++i) {
        points += scene->items[i].shape.count;
    }
    return points;
}

static CpRouteReason check_items(const CpRouteScene *scene, const char **detail)
{
    if (item_points(scene) > (uint64_t)CP_ROUTE_MAX_POINTS) {
        return fail(detail, "points", CP_ROUTE_TOO_LARGE);
    }
    for (uint32_t i = 0U; i < scene->item_count; ++i) {
        if (!is_item(scene, &scene->items[i])) {
            return fail(detail, "item", CP_ROUTE_BAD_INPUT);
        }
    }
    return CP_ROUTE_REASON_NONE;
}

static CpRouteReason check_ends(const CpRouteScene *scene, const char **detail)
{
    if (scene->ends == NULL || scene->end_count == 0U) {
        return fail(detail, "scene", CP_ROUTE_BAD_INPUT);
    }
    if (scene->end_count > (uint32_t)CP_ROUTE_MAX_ENDS) {
        return fail(detail, "ends", CP_ROUTE_TOO_LARGE);
    }
    uint64_t points = item_points(scene);
    for (uint32_t i = 0U; i < scene->end_count; ++i) {
        points += scene->ends[i].shape.count;
    }
    if (points > (uint64_t)CP_ROUTE_MAX_POINTS) {
        return fail(detail, "points", CP_ROUTE_TOO_LARGE);
    }
    for (uint32_t i = 0U; i < scene->end_count; ++i) {
        if (!is_end(scene, &scene->ends[i])) {
            return fail(detail, "end", CP_ROUTE_BAD_INPUT);
        }
    }
    return CP_ROUTE_REASON_NONE;
}

CpRouteReason cp_route_scene(const CpRouteScene *scene, const CpRouteRule *rule,
                             const char **detail)
{
    static const char none[] = "";
    if (detail == NULL) {
        return CP_ROUTE_BAD_INPUT;
    }
    *detail = none;
    if (scene == NULL || rule == NULL) {
        return fail(detail, "pointer", CP_ROUTE_BAD_INPUT);
    }
    CpRouteReason reason = check_counts(scene, detail);
    if (reason == CP_ROUTE_REASON_NONE) {
        reason = check_rule(scene, rule, detail);
    }
    return reason == CP_ROUTE_REASON_NONE ? check_items(scene, detail) : reason;
}

CpRouteReason cp_route_input(const CpRouteScene *scene, const CpRouteRule *rule,
                             const CpRouteMemory *memory, const char **detail)
{
    if (detail == NULL) {
        return CP_ROUTE_BAD_INPUT;
    }
    if (memory == NULL) {
        return fail(detail, "pointer", CP_ROUTE_BAD_INPUT);
    }
    if (memory->bytes == NULL || memory->size < (size_t)CP_ROUTE_MIN_MEMORY
        || (uintptr_t)memory->bytes % sizeof(uint64_t) != 0U) {
        return fail(detail, "memory", CP_ROUTE_BAD_INPUT);
    }
    const CpRouteReason reason = cp_route_scene(scene, rule, detail);
    return reason == CP_ROUTE_REASON_NONE ? check_ends(scene, detail) : reason;
}
