#include "dsn_job.h"
#include "ses_geom.h"

enum {
    LAYER_WORD_BITS = 64
};

static bool fail(CpError *error, const char *reason, const char *message)
{
    cp_error_set(error, CP_STATUS_INPUT, "invalid_input", reason, message,
        "Correct the board, or route this board without the external router.");
    return false;
}

int32_t cp_dsn_grid(int32_t nm)
{
    int32_t half = (int32_t)CP_DSN_GRID_NM / 2;
    int64_t moved = (int64_t)nm + (nm < 0 ? -(int64_t)half : (int64_t)half);
    return (int32_t)(moved / (int64_t)CP_DSN_GRID_NM);
}

bool cp_dsn_layer_has(const CpBoardLayerSet *set, uint32_t layer)
{
    if (layer >= (uint32_t)CP_BOARD_MAX_LAYERS) {
        return false;
    }
    return (bool)(((set->bits[layer / LAYER_WORD_BITS]
                    >> (layer % LAYER_WORD_BITS)) & 1U) != 0U);
}

bool cp_dsn_layers_overlap(const CpBoardLayerSet *left,
                           const CpBoardLayerSet *right)
{
    return (bool)((left->bits[0] & right->bits[0]) != 0U
                  || (left->bits[1] & right->bits[1]) != 0U);
}

CpBoardLayerSet cp_dsn_layer_only(uint32_t layer)
{
    CpBoardLayerSet set = {{0U, 0U}};
    if (layer < (uint32_t)CP_BOARD_MAX_LAYERS) {
        set.bits[layer / LAYER_WORD_BITS] = (uint64_t)1U << (layer % LAYER_WORD_BITS);
    }
    return set;
}

/* A set must have a layer, and only copper layers of the job. */
static bool layers_ok(const CpDsnJob *job, const CpBoardLayerSet *set)
{
    uint64_t known = ((uint64_t)1U << job->layer_count) - 1U;
    return (bool)(set->bits[1] == 0U && set->bits[0] != 0U
                  && (set->bits[0] & ~known) == 0U);
}

static bool range_ok(uint32_t first, uint32_t count, uint32_t total) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(first <= total && count <= total - first);
}

static bool length_ok(int32_t length)
{
    return (bool)(length >= 0 && length <= CP_DSN_MAX_NM);
}

static bool width_ok(int32_t width)
{
    return (bool)(width >= CP_DSN_MIN_WIDTH_NM && width <= CP_DSN_MAX_NM);
}

static bool in_reach(int32_t value, int32_t origin) // NOLINT(bugprone-easily-swappable-parameters)
{
    int64_t distance = (int64_t)value - (int64_t)origin;
    return (bool)(value >= -CP_DSN_MAX_NM && value <= CP_DSN_MAX_NM
                  && distance >= -(int64_t)CP_DSN_REACH_NM
                  && distance <= (int64_t)CP_DSN_REACH_NM);
}

static bool point_ok(const CpDsnJob *job, CpBoardPoint point)
{
    return (bool)(in_reach(point.x, job->origin.x) && in_reach(point.y, job->origin.y));
}

static bool origin_ok(const CpDsnJob *job)
{
    return (bool)(point_ok(job, job->origin)
                  && job->origin.x % CP_DSN_GRID_NM == 0
                  && job->origin.y % CP_DSN_GRID_NM == 0);
}

static bool net_ok(const CpDsnJob *job, uint32_t net)
{
    return (bool)(net < job->net_count);
}

static bool shape_ok(const CpDsnJob *job, const CpDsnShape *shape)
{
    if (!range_ok(shape->first_point, shape->point_count, job->point_count)
        || shape->point_count > (uint32_t)CP_DSN_MAX_SHAPE_POINTS) {
        return false;
    }
    /* The router makes one large area of a wide line with more than two points. */
    return shape->filled ? (bool)(shape->point_count >= 3U && shape->width == 0)
                         : (bool)(shape->point_count >= 1U && shape->point_count <= 2U
                                  && width_ok(shape->width));
}

static bool counts_ok(const CpDsnJob *job)
{
    const uint32_t counts[] = {
        job->class_count, job->net_count, job->via_type_count,
        job->component_count, job->pad_count, job->copper_count,
        job->wire_count, job->via_count, job->keepout_count,
        job->contour_count, job->plane_count, job->point_count
    };
    const void *const arrays[] = {
        job->classes, job->nets, job->via_types, job->components, job->pads,
        job->copper, job->wires, job->vias, job->keepouts, job->contours,
        job->planes, job->points
    };
    for (size_t i = 0U; i < sizeof counts / sizeof counts[0]; ++i) {
        if (counts[i] > (uint32_t)CP_DSN_MAX_RECORDS
            || (counts[i] > 0U && arrays[i] == NULL)) {
            return false;
        }
    }
    return true;
}

static bool rules_ok(const CpDsnJob *job)
{
    for (uint32_t i = 0U; i < job->via_type_count; ++i) {
        const int32_t drill = job->via_types[i].drill;
        if (!width_ok(job->via_types[i].size) || drill <= 0 || !length_ok(drill)
            || !layers_ok(job, &job->via_types[i].layers)) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < job->class_count; ++i) {
        const CpDsnClass *item = &job->classes[i];
        bool no_via = (bool)(item->via == CP_BOARD_NONE
                             && (!item->routed || job->via_type_count == 0U));
        if (!width_ok(item->width) || !length_ok(item->clearance)
            || (!no_via && item->via >= job->via_type_count)) {
            return false;
        }
    }
    if (job->class_count > 0U && job->default_class >= job->class_count) {
        return false;
    }
    if (job->bare_net != CP_BOARD_NONE
        && (!net_ok(job, job->bare_net) || job->nets[job->bare_net].net_class >= job->class_count
            || job->classes[job->nets[job->bare_net].net_class].routed)) {
        return false;
    }
    for (uint32_t i = 0U; i < job->net_count; ++i) {
        if (job->nets[i].net_class >= job->class_count) {
            return false;
        }
    }
    return true;
}

static bool pad_ok(const CpDsnJob *job, const CpDsnPad *pad)
{
    if ((pad->net != CP_BOARD_NONE && !net_ok(job, pad->net))
        || !point_ok(job, pad->position) || pad->copper_count == 0U
        || !range_ok(pad->first_copper, pad->copper_count, job->copper_count)
        || !length_ok(pad->clearance) || !layers_ok(job, &pad->span)
        || (pad->drill.point_count > 0U && !shape_ok(job, &pad->drill))) {
        return false;
    }
    if (pad->hole.point_count > 0U) {
        return shape_ok(job, &pad->hole);
    }
    for (uint32_t i = 0U; i < pad->copper_count; ++i) {
        if (job->copper[pad->first_copper + i].hole_only) {
            return false;
        }
    }
    return true;
}

/* Is the point in the copper, and not at its edge? */
static bool well_in(const CpBoardPoint *points, const CpDsnShape *copper, CpBoardPoint point)
{
    CpSesShape centre = {&point, 1U, 0.0, false, false};
    CpSesShape shape = {&points[copper->first_point], copper->point_count,
                        (double)copper->width / 2.0, copper->filled, copper->filled};
    CpSesShape edge = {shape.points, shape.count, 0.0, true, false};
    if (!copper->filled) {
        return cp_ses_closer(&centre, &shape, -(double)CP_DSN_TOLERANCE_NM);
    }
    return (bool)(cp_ses_closer(&centre, &shape, 0.0)
                  && !cp_ses_closer(&centre, &edge, (double)CP_DSN_TOLERANCE_NM));
}

bool cp_dsn_pad_holds(const CpDsnCopper *copper, uint32_t count,
                      const CpBoardPoint *points, CpBoardPoint position)
{
    uint64_t used = 0U;
    uint64_t good = 0U;
    for (uint32_t i = 0U; i < count; ++i) {
        used |= copper[i].layers.bits[0];
        if ((copper[i].layers.bits[0] & ~good) != 0U
            && well_in(points, &copper[i].shape, position)) {
            good |= copper[i].layers.bits[0];
        }
    }
    return (bool)(used == good);
}

/* Freerouting moves the centre of a pad that is not inside its copper. Then the
 * locked tracks to that centre are at a place that the check does not know. */
static bool centres_ok(const CpDsnJob *job)
{
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        const CpDsnPad *pad = &job->pads[i];
        if (!cp_dsn_pad_holds(&job->copper[pad->first_copper], pad->copper_count,
                              job->points, pad->position)) {
            return false;
        }
    }
    return true;
}

/* Each pad must be in one component, in the order of the records. */
static bool pads_ok(const CpDsnJob *job)
{
    uint32_t next = 0U;
    for (uint32_t i = 0U; i < job->component_count; ++i) {
        const CpDsnComponent *item = &job->components[i];
        if (item->first_pad != next || item->pad_count == 0U
            || !range_ok(item->first_pad, item->pad_count, job->pad_count)) {
            return false;
        }
        next += item->pad_count;
    }
    if (next != job->pad_count) {
        return false;
    }
    for (uint32_t i = 0U; i < job->copper_count; ++i) {
        if (!layers_ok(job, &job->copper[i].layers)
            || !shape_ok(job, &job->copper[i].shape)) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        if (!pad_ok(job, &job->pads[i])) {
            return false;
        }
    }
    return true;
}

/* The router returns every unlocked track, and it must not touch a net that is
 * not for it. So all copper of such a net must be locked. */
static bool lock_ok(const CpDsnJob *job, uint32_t net, bool locked)
{
    return (bool)(net_ok(job, net)
                  && (locked || job->classes[job->nets[net].net_class].routed));
}

/* The box of the board outline. */
static CpBoardBox outline_box(const CpDsnJob *job)
{
    CpBoardBox box = {{INT32_MAX, INT32_MAX}, {INT32_MIN, INT32_MIN}};
    for (uint32_t i = 0U; i < job->contour_count; ++i) {
        for (uint32_t k = 0U; k < job->contours[i].point_count; ++k) {
            CpBoardPoint point = job->points[job->contours[i].first_point + k];
            box.min.x = point.x < box.min.x ? point.x : box.min.x;
            box.min.y = point.y < box.min.y ? point.y : box.min.y;
            box.max.x = point.x > box.max.x ? point.x : box.max.x;
            box.max.y = point.y > box.max.y ? point.y : box.max.y;
        }
    }
    return box;
}

/* Freerouting ignores a track that has an end beyond the box of the outline. Then
 * a locked track is not in its session. */
static bool place_ok(const CpDsnJob *job, const CpBoardBox *box, CpBoardPoint point)
{
    return (bool)(point_ok(job, point) && point.x >= box->min.x && point.x <= box->max.x
                  && point.y >= box->min.y && point.y <= box->max.y);
}

static bool tracks_ok(const CpDsnJob *job)
{
    const CpBoardBox box = outline_box(job);
    for (uint32_t i = 0U; i < job->wire_count; ++i) {
        const CpDsnWire *wire = &job->wires[i];
        if (!lock_ok(job, wire->net, wire->locked) || !width_ok(wire->width)
            || !length_ok(wire->opening)
            || wire->layer >= job->layer_count
            || !place_ok(job, &box, wire->ends[0]) || !place_ok(job, &box, wire->ends[1])) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < job->via_count; ++i) {
        const CpDsnVia *via = &job->vias[i];
        if (!lock_ok(job, via->net, via->locked) || via->type >= job->via_type_count
            || !place_ok(job, &box, via->position)) {
            return false;
        }
    }
    return true;
}

static bool areas_ok(const CpDsnJob *job)
{
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        const CpDsnKeepout *area = &job->keepouts[i];
        if (!layers_ok(job, &area->layers) || !shape_ok(job, &area->shape)
            || (!area->tracks && !area->vias && !area->pads) || !length_ok(area->clearance)
            || !length_ok(area->drill) || (area->net != CP_BOARD_NONE && !net_ok(job, area->net))
            || (area->span.bits[0] != 0U && !layers_ok(job, &area->span))) {
            return false;
        }
    }
    for (uint32_t i = 0U; i < job->plane_count; ++i) {
        const CpDsnPlane *plane = &job->planes[i];
        CpDsnShape shape = {plane->first_point, plane->point_count, 0, true};
        const bool apart = (bool)(plane->use == CP_DSN_PLANE_APART
                                  && plane->net == CP_BOARD_NONE);
        if ((!apart && !net_ok(job, plane->net)) || plane->layer >= job->layer_count
            || !shape_ok(job, &shape) || !length_ok(plane->clearance)) {
            return false;
        }
    }
    return true;
}

static bool outline_ok(const CpDsnJob *job)
{
    uint32_t outer = 0U;
    for (uint32_t i = 0U; i < job->contour_count; ++i) {
        const CpDsnContour *contour = &job->contours[i];
        CpDsnShape shape = {contour->first_point, contour->point_count, 0, true};
        if (!shape_ok(job, &shape)) {
            return false;
        }
        outer += contour->hole ? 0U : 1U;
    }
    return (bool)(outer == 1U);
}

bool cp_dsn_job_check(const CpDsnJob *job, CpError *error)
{
    if (job == NULL || !counts_ok(job) || job->layer_count == 0U
        || job->layer_count > (uint32_t)CP_DSN_MAX_LAYERS
        || !layers_ok(job, &job->routed_layers)) {
        return fail(error, "invalid_route_job",
            "The router job has a wrong number of layers or records.");
    }
    bool near = origin_ok(job);
    for (uint32_t i = 0U; near && i < job->point_count; ++i) {
        near = point_ok(job, job->points[i]);
    }
    if (!near) {
        return fail(error, "limit_exceeded",
            "The router job has a point more than 600 millimetres from its origin.");
    }
    if (!length_ok(job->edge_clearance) || !length_ok(job->hole_clearance)
        || !length_ok(job->hole_to_hole) || !length_ok(job->contact_margin) || !rules_ok(job)) {
        return fail(error, "invalid_route_rules",
            "The router job has an incomplete net class, via or clearance.");
    }
    if (!outline_ok(job)) {
        return fail(error, "invalid_route_outline",
            "The router needs a board with one closed outline.");
    }
    if (!pads_ok(job) || !tracks_ok(job) || !areas_ok(job)) {
        return fail(error, "invalid_route_job",
            "A pad, track, via or area of the router job is not valid.");
    }
    if (!centres_ok(job)) {
        return fail(error, "invalid_route_pad",
            "The position of a pad is not inside its copper on each layer.");
    }
    return true;
}
