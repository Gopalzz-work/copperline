#include "route_board_inner.h"

#include <math.h>

/* Arcs that are almost a circle.
 *
 * When an arc is more than half of a circle and its ends are nearer together than the distance to a
 * new track, KiCad 10.0.9 measures to the complete circle (SHAPE_ARC::Collide). So a line across the
 * opening is an item too, as wide as the missing part of the circle. Its number for the opening says
 * for which distances KiCad uses it. */

enum {
    POINTS_FOR_LINE = 2,
    /* The error of a circle through three whole points, and of a length that is rounded. */
    SPARE_NM = 1000
};

/* The missing part of a circle. */
typedef struct {
    int32_t width;
    int32_t height;
} Opening;

static double distance(CpBoardPoint from, CpBoardPoint to)
{
    return hypot((double)from.x - (double)to.x, (double)from.y - (double)to.y);
}

/* Return false for an arc that is not more than half of a circle. */
static bool find_opening(CpBoardPoint start, CpBoardPoint mid, CpBoardPoint end, Opening *opening)
{
    const double first = distance(start, mid);
    const double second = distance(mid, end);
    const double width = distance(start, end);
    const double x = (double)start.x - (double)mid.x;
    const double y = (double)start.y - (double)mid.y;
    const double to_x = (double)end.x - (double)mid.x;
    const double to_y = (double)end.y - (double)mid.y;
    const double cross = fabs(x * to_y - y * to_x);
    /* The angle at a point of the arc is less than 90 degrees for more than half of a circle. */
    if (x * to_x + y * to_y <= 0.0 || cross <= 0.0 || width <= 0.0
        || width > (double)CP_ROUTE_MAX_SIZE_NM) {
        return false;
    }
    const double radius = first * second * width / (2.0 * cross);
    const double half = width / 2.0;
    const double rest = radius > half ? sqrt(radius * radius - half * half) : 0.0;
    /* The height is at most half of the width. */
    opening->width = width > 2.0 * (double)SPARE_NM ? (int32_t)width - (int32_t)SPARE_NM : 1;
    opening->height = (int32_t)(radius - rest) + (int32_t)SPARE_NM;
    return true;
}

uint32_t cp_route_arc_count(const CpBoardIndex *index)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        count += index->tracks[i].arc ? 1U : 0U;
    }
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        count += index->shapes[i].kind == CP_BOARD_SHAPE_ARC ? 1U : 0U;
    }
    return count;
}

/* item has the layers, the net and the clearance of the arc. */
static void put_opening(CpRouteBoard *work, const CpBoardPoint arc[3], CpRouteItem *item)
{
    Opening opening = {0, 0};
    if (item->layers == 0U || !find_opening(arc[0], arc[1], arc[2], &opening)) {
        return;
    }
    CpBoardPoint *line = &work->points[work->point_count];
    line[0] = arc[0];
    line[1] = arc[2];
    work->point_count += (uint32_t)POINTS_FOR_LINE;
    item->shape.points = line;
    item->shape.count = (uint32_t)POINTS_FOR_LINE;
    item->shape.radius = opening.height;
    item->opening = opening.width;
    cp_route_put_item(work, item);
}

/* The layers of the pad with this primitive. */
static uint32_t primitive_layers(const CpRouteBoard *work, uint32_t shape, const CpBoardPad *pad) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpBoardIndex *index = work->source.index;
    uint32_t layers = 0U;
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpBoardCopper *copper = &index->copper[pad->first_copper + i];
        if (shape >= copper->first_primitive
            && shape - copper->first_primitive < copper->primitive_count) {
            layers |= cp_route_layers(&copper->layers);
        }
    }
    return layers & cp_route_all_layers(work);
}

static void add_shape(CpRouteBoard *work, uint32_t number)
{
    const CpBoardIndex *index = work->source.index;
    const CpBoardShape *shape = &index->shapes[number];
    CpRouteItem item = {0};
    item.kind = CP_ROUTE_COPPER;
    item.net = shape->net;
    item.object = cp_route_object_number((uint32_t)CP_BOARD_KIND_SHAPE, number);
    if (shape->parent.kind == CP_BOARD_KIND_PAD) {
        const CpBoardPad *pad = &index->pads[shape->parent.index];
        const int32_t own = work->source.board->pad_clearances[shape->parent.index];
        item.layers = primitive_layers(work, number, pad);
        item.net = pad->net;
        item.object = cp_route_object_number((uint32_t)CP_BOARD_KIND_PAD, shape->parent.index);
        item.clearance = own;
    } else if (shape->layer < index->copper_count) {
        item.layers = 1U << shape->layer;
    } else if (shape->layer == cp_board_layer_find(index, "Edge.Cuts")
               || shape->layer == cp_board_layer_find(index, "Margin")) {
        item.kind = CP_ROUTE_EDGE;
        item.layers = cp_route_all_layers(work);
        item.clearance = work->job.edge_clearance;
    } else {
        return;
    }
    if (item.kind == CP_ROUTE_COPPER) {
        const int32_t least = cp_route_net_clearance(work, item.net);
        item.clearance = item.clearance > least ? item.clearance : least;
    }
    put_opening(work, &index->points[shape->first_point], &item);
}

void cp_route_add_arcs(CpRouteBoard *work)
{
    const CpBoardIndex *index = work->source.index;
    for (uint32_t i = 0U; i < index->counts.tracks; ++i) {
        const CpBoardSegment *track = &index->tracks[i];
        const CpBoardPoint arc[3] = {track->start, track->mid, track->end};
        CpRouteItem item = {0};
        item.kind = CP_ROUTE_COPPER;
        item.layers = 1U << track->layer;
        item.net = track->net;
        item.object = cp_route_object_number((uint32_t)CP_BOARD_KIND_TRACK, i);
        item.clearance = cp_route_net_clearance(work, track->net);
        if (track->arc) {
            put_opening(work, arc, &item);
        }
    }
    for (uint32_t i = 0U; i < index->counts.shapes; ++i) {
        if (index->shapes[i].kind == CP_BOARD_SHAPE_ARC) {
            add_shape(work, i);
        }
    }
}
