#include "route.h"
#include "geom_math.h"

/* Measure new copper against a scene. This is the second calculation: it uses
 * neither the grid nor the distances of the search, but those of geom.h. */

/* Copper or the hole of a new track or via: its middle line and its complete width, so
 * that an odd width has no error. */
typedef struct {
    CpGeomShape middle;
    int32_t width;
    uint32_t layers;
} Body;

typedef struct {
    const CpRouteScene *scene;
    const CpRouteRule *rule;
    CpRouteCheck *check;
} Work;

static bool report(const Work *work, CpRouteFault fault, uint32_t item) // NOLINT(bugprone-easily-swappable-parameters)
{
    work->check->fault = fault;
    work->check->item = item;
    return false;
}

static int32_t larger(int32_t left, int32_t right)
{
    return left > right ? left : right;
}

/* The space between the boxes of a body and an item is sufficient. */
static bool is_far(const Body *body, const CpGeomShape *shape, int64_t needed)
{
    CpBoardBox left = {0};
    CpBoardBox right = {0};
    if (cp_geom_box(&body->middle, &left) != CP_GEOM_OK
        || cp_geom_box(shape, &right) != CP_GEOM_OK) {
        return false;
    }
    const int64_t space = needed + body->width;
    return (bool)((int64_t)left.min.x - right.max.x > space
                  || (int64_t)right.min.x - left.max.x > space
                  || (int64_t)left.min.y - right.max.y > space
                  || (int64_t)right.min.y - left.max.y > space);
}

/* Measure the distance from the edge of the body to the item. */
static bool keeps(const Work *work, const Body *body, uint32_t index, int32_t needed) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpRouteItem *item = &work->scene->items[index];
    CpGeomGap gap = {0};
    /* The opening of an arc is only closed for copper that needs more space than it has. */
    const bool open = (bool)(item->opening > 0
                             && (int64_t)2 * needed + body->width <= (int64_t)2 * item->opening);
    if (open || (body->layers & item->layers) == 0U || is_far(body, &item->shape, needed)) {
        return true;
    }
    if (cp_geom_distance(&body->middle, &item->shape, &gap) != CP_GEOM_OK) {
        return report(work, CP_ROUTE_FAULT_MEASURE, index);
    }
    work->check->checked++;
    /* The distance is rounded to 1 nm, so two times the distance can be 1 nm less. But a
     * middle line on the item is always an overlap. */
    const int64_t space = 2 * gap.distance - body->width;
    if (gap.distance == 0 || space + 1 < (int64_t)2 * needed) {
        work->check->distance = space / 2;
        work->check->needed = needed;
        return report(work, CP_ROUTE_FAULT_CLEARANCE, index);
    }
    return true;
}

static bool is_same_net(const Work *work, const CpRouteItem *item)
{
    return (bool)(item->net == work->rule->net);
}

/* The copper of a track or via against one item. */
static bool copper_keeps(const Work *work, const Body *body, uint32_t index)
{
    const CpRouteItem *item = &work->scene->items[index];
    const bool forbidden = work->check->via ? item->no_vias : item->no_tracks;
    switch (item->kind) {
    case CP_ROUTE_COPPER:
        return is_same_net(work, item)
            || keeps(work, body, index, larger(item->clearance, work->rule->clearance));
    case CP_ROUTE_HOLE:
        return is_same_net(work, item) || keeps(work, body, index, item->clearance);
    case CP_ROUTE_AREA:
        return !forbidden || keeps(work, body, index, item->clearance);
    case CP_ROUTE_EDGE:
    default:
        return keeps(work, body, index, item->clearance);
    }
}

static bool hole_keeps(const Work *work, const Body *hole, uint32_t index)
{
    const CpRouteItem *item = &work->scene->items[index];
    switch (item->kind) {
    case CP_ROUTE_COPPER:
        return is_same_net(work, item) || keeps(work, hole, index, work->rule->hole_clearance);
    case CP_ROUTE_HOLE:
        return keeps(work, hole, index, item->slot ? 0 : work->rule->hole_to_hole);
    case CP_ROUTE_AREA:
        return !item->copper || !item->no_vias
            || keeps(work, hole, index, work->rule->hole_clearance);
    case CP_ROUTE_EDGE:
    default:
        /* The copper of the via is around its hole. */
        return true;
    }
}

static bool in_region(const Work *work, CpBoardPoint at)
{
    const CpBoardBox *region = &work->scene->region;
    return (bool)(at.x >= region->min.x && at.x <= region->max.x && at.y >= region->min.y
                  && at.y <= region->max.y);
}

static bool check_track(const Work *work, const CpRouteTrack *track)
{
    const CpBoardPoint points[2] = {track->from, track->to};
    const Body body = {{points, 2U, 0, false}, track->width, 1U << (track->layer % 32U)};
    const int64_t dx = (int64_t)track->to.x - track->from.x;
    const int64_t dy = (int64_t)track->to.y - track->from.y;
    const bool straight = (bool)(dx == 0 || dy == 0 || dx == dy || dx == -dy);
    if (!straight || (dx == 0 && dy == 0)) {
        return report(work, CP_ROUTE_FAULT_ANGLE, CP_BOARD_NONE);
    }
    if (track->width < work->rule->min_width) {
        work->check->distance = track->width;
        work->check->needed = work->rule->min_width;
        return report(work, CP_ROUTE_FAULT_WIDTH, CP_BOARD_NONE);
    }
    if (track->layer >= work->scene->layer_count
        || (work->rule->layers >> track->layer & 1U) == 0U) {
        return report(work, CP_ROUTE_FAULT_LAYER, CP_BOARD_NONE);
    }
    if (!in_region(work, track->from) || !in_region(work, track->to)) {
        return report(work, CP_ROUTE_FAULT_REGION, CP_BOARD_NONE);
    }
    for (uint32_t i = 0U; i < work->scene->item_count; ++i) {
        if (!copper_keeps(work, &body, i)) {
            return false;
        }
    }
    return true;
}

static bool check_via(const Work *work, const CpRouteCopper *copper, uint32_t index)
{
    const CpBoardPoint at = copper->vias[index].at;
    const Body body = {{&at, 1U, 0, false}, work->rule->via_size, UINT32_MAX};
    const Body hole = {{&at, 1U, 0, false}, work->rule->via_drill, UINT32_MAX};
    if (work->rule->via_size <= 0) {
        return report(work, CP_ROUTE_FAULT_LAYER, CP_BOARD_NONE);
    }
    if (!in_region(work, at)) {
        return report(work, CP_ROUTE_FAULT_REGION, CP_BOARD_NONE);
    }
    for (uint32_t i = 0U; i < work->scene->item_count; ++i) {
        if (!copper_keeps(work, &body, i) || !hole_keeps(work, &hole, i)) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < index; ++i) {
        const CpGeomSide line = {copper->vias[i].at, at};
        const int64_t space = (int64_t)cp_geom_span(line) - work->rule->via_drill;
        work->check->checked++;
        if (space < work->rule->hole_to_hole) {
            work->check->distance = space;
            work->check->needed = work->rule->hole_to_hole;
            return report(work, CP_ROUTE_FAULT_HOLES, CP_BOARD_NONE);
        }
    }
    return true;
}

/* Is there something to measure, and can it be measured? */
static bool is_measurable(const Work *work, const CpRouteCopper *copper)
{
    const char *detail = NULL;
    return (bool)(copper != NULL && (copper->track_count > 0U || copper->via_count > 0U)
                  && (copper->track_count == 0U || copper->tracks != NULL)
                  && (copper->via_count == 0U || copper->vias != NULL)
                  && cp_route_scene(work->scene, work->rule, &detail) == CP_ROUTE_REASON_NONE);
}

bool cp_route_check(const CpRouteScene *scene, const CpRouteRule *rule,
                    const CpRouteCopper *copper, CpRouteCheck *check)
{
    const Work work = {scene, rule, check};
    if (check == NULL) {
        return false;
    }
    *check = (CpRouteCheck){0};
    check->fault = CP_ROUTE_FAULT_NOT_CHECKED;
    check->item = CP_BOARD_NONE;
    if (!is_measurable(&work, copper)) {
        return false;
    }
    for (uint32_t i = 0U; i < copper->track_count; ++i) {
        check->index = i;
        if (!check_track(&work, &copper->tracks[i])) {
            return false;
        }
    }
    check->via = true;
    for (uint32_t i = 0U; i < copper->via_count; ++i) {
        check->index = i;
        if (!check_via(&work, copper, i)) {
            return false;
        }
    }
    check->via = false;
    check->index = 0U;
    check->fault = CP_ROUTE_FAULT_NONE;
    return true;
}
