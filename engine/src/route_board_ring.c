#include "route_board_inner.h"

/* The unused copper of the pads of the net.
 *
 * KiCad removes the copper of a pad or via on a layer where nothing connects to it, and other
 * copper can be in that place. When new copper touches the pad there, KiCad brings the copper
 * back. ses_space.h has the exact rule. The check after the route refuses such a route, or its
 * answer is not complete.
 *
 * So the search does not go to a place where this copper has no space: on such a layer, new
 * tracks keep away from the complete pad. A new via goes through all layers, so it keeps away from
 * the pad when one layer has no space. The distance is the one at which KiCad possibly sees a
 * connection. The unused copper of the pads of other nets is in the scene as copper that is
 * there. */

static int32_t larger(int32_t first, int32_t second)
{
    return first > second ? first : second;
}

/* The distance that copper of the pad needs to an area of the job, or a negative value. own is the
 * clearance of the pad. */
static int32_t space_to_area(const CpRouteBoard *work, const CpDsnPad *pad, uint32_t index, int32_t own) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpDsnJob *job = &work->job;
    const CpDsnKeepout *area = &job->keepouts[index];
    if (area->clearance > 0) {
        return area->net == pad->net ? -1
            : larger(own, larger(work->area_clearances[index],
                                 cp_route_class_clearance(job, area->net)));
    }
    const bool rule = (bool)(area->drill == 0 && (pad->via ? area->vias : area->pads));
    return rule ? (int32_t)CP_DSN_OUTLINE_ERROR_NM : -1;
}

/* The same for an item. KiCad fills the zones again with their distance. */
static int32_t space_to(const CpRouteBoard *work, const CpDsnPad *pad, uint32_t index, int32_t own) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpDsnJob *job = &work->job;
    const CpRouteItem *item = &work->items[index];
    const uint32_t kind = item->object >> (uint32_t)CP_ROUTE_OBJECT_SHIFT;
    if (item->kind == CP_ROUTE_EDGE) {
        return item->clearance;
    }
    if (item->kind == CP_ROUTE_AREA) {
        return index < work->area_count ? space_to_area(work, pad, index, own) : -1;
    }
    return item->net == pad->net || kind == (uint32_t)CP_BOARD_KIND_ZONE ? -1
        : larger(own, larger(item->clearance, cp_route_class_clearance(job, item->net)));
}

static bool is_far(const CpBoardBox *first, const CpBoardBox *second, int32_t space)
{
    return (bool)((int64_t)first->min.x - second->max.x > space
                  || (int64_t)second->min.x - first->max.x > space
                  || (int64_t)first->min.y - second->max.y > space
                  || (int64_t)second->min.y - first->max.y > space);
}

/* The unused copper of a pad. */
typedef struct {
    CpGeomShape shape;
    CpBoardBox box;
    int32_t clearance;
} Ring;

/* Is this item too near to the copper? The distance from the middle line of the copper decides if the
 * opening of an arc is closed. */
static bool is_too_near(CpRouteBoard *work, const CpDsnPad *pad, const Ring *ring, uint32_t index)
{
    const int32_t space = space_to(work, pad, index, ring->clearance);
    const double needed = (double)space + (double)ring->shape.radius;
    int64_t gap = 0;
    if (space < 0 || is_far(&ring->box, &work->boxes[index], space)) {
        return false;
    }
    work->steps += (uint64_t)CP_ROUTE_STEPS_PER_PAIR * ring->shape.count * work->items[index].shape.count;
    return (bool)(cp_route_item_gap(&ring->shape, &work->items[index], needed, &gap) != CP_GEOM_OK
                  || gap < space);
}

/* The layers on which this unused copper of the pad has no space. At the limit of the work, that
 * is each layer: then no way goes to the pad there. */
static uint32_t crowded_part(CpRouteBoard *work, const CpDsnPad *pad, const CpDsnCopper *copper)
{
    Ring ring = {cp_route_shape(&work->job, &copper->shape), {{0, 0}, {0, 0}},
                 larger(cp_route_class_clearance(&work->job, pad->net), pad->clearance)};
    const uint32_t used = cp_route_layers(&copper->layers);
    uint32_t layers = cp_geom_box(&ring.shape, &ring.box) == CP_GEOM_OK ? 0U : used;
    for (uint32_t i = 0U; i < work->board_items && layers != used
         && work->steps < work->step_limit; ++i) {
        const uint32_t open = used & ~layers & work->items[i].layers;
        work->steps++;
        layers |= open != 0U && is_too_near(work, pad, &ring, i) ? open : 0U;
    }
    return work->steps < work->step_limit ? layers : used;
}

/* The same for all unused copper of the pad. */
static uint32_t crowded_layers(CpRouteBoard *work, const CpDsnPad *pad)
{
    uint32_t layers = 0U;
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        const CpDsnCopper *copper = &work->job.copper[pad->first_copper + i];
        layers |= copper->hole_only ? crowded_part(work, pad, copper) : 0U;
    }
    return layers;
}

static void include(CpBoardBox *box, const CpDsnJob *job, const CpDsnShape *shape)
{
    const CpGeomShape part = cp_route_shape(job, shape);
    CpBoardBox around = {{0, 0}, {0, 0}};
    if (shape->point_count == 0U || cp_geom_box(&part, &around) != CP_GEOM_OK) {
        return;
    }
    box->min.x = around.min.x < box->min.x ? around.min.x : box->min.x;
    box->min.y = around.min.y < box->min.y ? around.min.y : box->min.y;
    box->max.x = around.max.x > box->max.x ? around.max.x : box->max.x;
    box->max.y = around.max.y > box->max.y ? around.max.y : box->max.y;
}

/* The box around all copper and holes of the pad. For a pad with a form that KiCad possibly sees in
 * a different way, it is larger by its longer side (widen_pad in ses_check.c). */
static CpBoardBox box_of(const CpDsnJob *job, const CpDsnPad *pad)
{
    CpBoardBox box = {pad->position, pad->position};
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        include(&box, job, &job->copper[pad->first_copper + i].shape);
    }
    include(&box, job, &pad->hole);
    include(&box, job, &pad->drill);
    const int32_t wide = box.max.x - box.min.x;
    const int32_t high = box.max.y - box.min.y;
    const int32_t more = pad->vague ? larger(wide, high) : 0;
    box.min.x -= more;
    box.min.y -= more;
    box.max.x += more;
    box.max.y += more;
    return box;
}

/* Close the place around the pad: for tracks on these layers, and for vias. */
static void close_place(CpRouteBoard *work, uint32_t index, uint32_t layers) // NOLINT(bugprone-easily-swappable-parameters)
{
    const CpDsnPad *pad = &work->job.pads[index];
    const CpBoardRef source = work->source.board->pad_sources[index];
    const CpBoardBox box = box_of(&work->job, pad);
    CpBoardPoint *corners = &work->points[work->point_count];
    CpRouteItem item = {0};
    corners[0] = box.min;
    corners[1].x = box.max.x;
    corners[1].y = box.min.y;
    corners[2] = box.max;
    corners[3].x = box.min.x;
    corners[3].y = box.max.y;
    work->point_count += (uint32_t)CP_ROUTE_RING_POINTS;
    item.kind = CP_ROUTE_AREA;
    item.layers = layers;
    item.net = pad->net;
    item.object = cp_route_object_number((uint32_t)source.kind, source.index);
    item.shape.points = corners;
    item.shape.count = (uint32_t)CP_ROUTE_RING_POINTS;
    item.shape.filled = true;
    /* The check rounds the box up. */
    item.clearance = (int32_t)CP_DSN_CONTACT_NM + work->job.contact_margin + 2;
    item.no_tracks = true;
    item.no_vias = true;
    cp_route_put_item(work, &item);
}

void cp_route_close_rings(CpRouteBoard *work)
{
    for (uint32_t i = 0U; i < work->job.pad_count; ++i) {
        const CpDsnPad *pad = &work->job.pads[i];
        const uint32_t layers = pad->net == work->rule.net ? crowded_layers(work, pad) : 0U;
        if (layers != 0U) {
            close_place(work, i, layers);
        }
    }
}
