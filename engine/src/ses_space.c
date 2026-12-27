#include "ses_space.h"
#include "ses_geom.h"

enum {
    /* The work for two edges, as in ses_check.c. */
    STEPS_PER_EDGE = 8,
    STEPS_PER_PAIR = 2
};

static bool spend(uint64_t *left, uint64_t steps)
{
    const bool enough = (bool)(steps < *left);
    *left = enough ? *left - steps : 0U;
    return enough;
}

/* ---- Rings that come back ---------------------------------------------- */

static bool is_ring(const CpSesItem *item)
{
    return (bool)(item->hole.count > 0U);
}

static int32_t larger(int32_t left, int32_t right)
{
    return left > right ? left : right;
}

/* The clearance of the net class, or of the pad if that is larger. */
static int32_t clearance_of(const CpDsnJob *job, const CpSesItem *item)
{
    const uint32_t rule = item->net == CP_BOARD_NONE
        ? job->default_class : job->nets[item->net].net_class;
    return larger(job->classes[rule].clearance, item->clearance);
}

static CpSesShape shape_at(const CpDsnJob *job, const CpDsnShape *shape)
{
    CpSesShape result = {&job->points[shape->first_point], shape->point_count,
                         (double)shape->width / 2.0, shape->filled, shape->filled};
    return result;
}

static bool near_shapes(const CpSesSpace *space, const CpSesShape *left,
                        const CpSesShape *right, double gap)
{
    return (bool)(spend(space->steps, (uint64_t)STEPS_PER_EDGE * left->count * right->count)
                  && cp_ses_closer(left, right, gap));
}

/* The space between two boxes is not less than the limit. This test is fast. */
static bool far_away(const CpBoardBox *left, const CpBoardBox *right, int32_t limit)
{
    const int64_t gap = limit;
    return (bool)((int64_t)left->max.x + gap < right->min.x
                  || (int64_t)right->max.x + gap < left->min.x
                  || (int64_t)left->max.y + gap < right->min.y
                  || (int64_t)right->max.y + gap < left->min.y);
}

/* Is there one more piece in the order of the left edges that starts before the right
 * edge of this one, or not farther away than the limit? */
static bool in_reach(const CpSesSpace *space, const CpSesItem *left, uint32_t next, int32_t limit) // NOLINT(bugprone-easily-swappable-parameters)
{
    return (bool)(next < space->count
                  && (int64_t)space->items[space->order[next]].box.min.x
                         <= (int64_t)left->box.max.x + limit
                  && spend(space->steps, (uint64_t)STEPS_PER_PAIR));
}

/* Is there a contact? Without sure, a contact that is possible is sufficient. The outline of
 * a polygon has an error, and a disc or a line has only the tolerance. */
static bool in_contact(const CpSesSpace *space, const CpSesShape *left,
                       const CpSesShape *right, bool sure)
{
    const double error = left->solid || right->solid
        ? (double)CP_DSN_OUTLINE_ERROR_NM : (double)CP_DSN_TOLERANCE_NM;
    return near_shapes(space, left, right, sure ? -error : error);
}

static const CpDsnPad *pad_of(const CpSesSpace *space, const CpSesItem *item)
{
    return item->pad == CP_BOARD_NONE ? NULL : &space->job->pads[item->pad];
}

/* The layers of a back drill. A pad without one has no such layers. */
static uint64_t drilled_of(const CpDsnPad *pad)
{
    return pad == NULL || pad->drill.point_count == 0U ? 0U : pad->drilled.bits[0];
}

/* The copper that connects: only the hole, when KiCad can remove the other copper. */
static const CpSesShape *joint_of(const CpSesItem *item)
{
    return is_ring(item) ? &item->hole : &item->shape;
}

/* Does this shape touch the pad on one of these layers? */
static bool touches_pad(const CpSesSpace *space, const CpDsnPad *pad, const CpSesShape *other,
                        uint64_t layers, bool sure)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i < pad->copper_count; ++i) {
        const CpDsnCopper *copper = &space->job->copper[pad->first_copper + i];
        const CpSesShape shape = shape_at(space->job,
                                          copper->hole_only ? &pad->hole : &copper->shape);
        found = (bool)((copper->layers.bits[0] & layers) != 0U
                       && in_contact(space, &shape, other, sure));
    }
    return found;
}

/* Possible connections on the layers of a back drill. The disc in the job is larger than what
 * KiCad uses, so a contact is never certain. */
static bool touches_drill(const CpSesSpace *space, const CpSesItem *ring, const CpSesItem *item)
{
    const CpDsnPad *pad = pad_of(space, ring);
    const CpDsnPad *second = pad_of(space, item);
    const uint64_t left = drilled_of(pad);
    const uint64_t right = drilled_of(second);
    const CpSesShape none = {NULL, 0U, 0.0, false, false};
    const CpSesShape one = left != 0U ? shape_at(space->job, &pad->drill) : none;
    const CpSesShape two = right != 0U ? shape_at(space->job, &second->drill) : none;
    return (bool)((right != 0U && touches_pad(space, pad, &two, UINT64_MAX, false))
                  || ((left & item->layers.bits[0]) != 0U
                      && in_contact(space, &one, joint_of(item), false))
                  || ((left & right) != 0U && in_contact(space, &one, &two, false)));
}

/* KiCad also looks for contacts on the layers of the solder mask. There the pad of a ring has
 * only its hole, also when it keeps its copper on the first and last layer. This is of interest
 * only when a part of the hole is outside that copper. Not each item has an opening in
 * the mask, so a contact is never certain. */
static bool touches_at_mask(const CpSesSpace *space, const CpSesItem *ring, const CpSesItem *item)
{
    const uint64_t outer = (uint64_t)1U | (uint64_t)1U << (space->job->layer_count - 1U);
    return (bool)((item->layers.bits[0] & outer) != 0U
                  && in_contact(space, &ring->hole, &item->shape, false));
}

/* Does a track, via or pad touch the pad of this ring on one of its layers? A zone must
 * be at the hole. Where the copper can be removed, a pad has only its hole. */
static bool touches(const CpSesSpace *space, const CpSesItem *ring, const CpSesItem *item,
                    bool sure)
{
    if (item->kind == CP_SES_PLANE) {
        return in_contact(space, &ring->hole, &item->shape, sure);
    }
    return touches_pad(space, pad_of(space, ring), joint_of(item), item->layers.bits[0], sure);
}

/* The layers that the pad of this piece goes through for KiCad. */
static uint64_t span_of(const CpSesSpace *space, const CpSesItem *item)
{
    return item->pad == CP_BOARD_NONE ? item->layers.bits[0]
                                      : space->job->pads[item->pad].span.bits[0];
}

/* Is there possibly a contact at the solder mask or at a back drill? */
static bool can_touch(const CpSesSpace *space, const CpSesItem *ring, const CpSesItem *item)
{
    return (bool)(item->kind != CP_SES_PLANE
                  && (touches_at_mask(space, ring, item) || touches_drill(space, ring, item)));
}

/* Can this piece bring the ring back, if they touch? See the rule in ses_space.h. */
static bool can_connect(const CpSesSpace *space, const CpSesItem *ring, const CpSesItem *item)
{
    if (!is_ring(ring) || item->net != ring->net || ring->net == CP_BOARD_NONE
        || item->pad == ring->pad) {
        return false;
    }
    const bool pads = (bool)(ring->part != CP_BOARD_NONE && item->part != CP_BOARD_NONE);
    return (bool)!(pads && (ring->part == item->part || space->job->pads[item->pad].removes));
}

/* Find the layers on which this piece of copper of the same net brings the ring back. */
static void connect_ring(const CpSesSpace *space, CpSesItem *ring, const CpSesItem *item)
{
    const uint64_t layers = ring->layers.bits[0] & span_of(space, item);
    if (layers == 0U || !can_connect(space, ring, item)
        || far_away(&ring->box, &item->box, CP_DSN_OUTLINE_ERROR_NM)) {
        return;
    }
    const bool contact = touches(space, ring, item, false);
    if (!contact && !can_touch(space, ring, item)) {
        return;
    }
    if (item->fresh && contact) {
        ring->fresh_layers |= layers;
        ring->line = item->line;
    } else if (item->kind != CP_SES_PLANE && !item->arc && touches(space, ring, item, true)) {
        ring->old_layers |= layers;
    } else {
        /* It is not certain that KiCad has a connection. KiCad fills a zone again after the
         * route, and it does not see the contact of some short arcs in a pad. */
        ring->zone_layers |= layers;
    }
}

/* The box of a ring contains all copper of its pad. So a pair of pieces that touch has
 * boxes that touch, or almost. */
static void find_rings(const CpSesSpace *space)
{
    for (uint32_t i = 0U; i < space->count; ++i) {
        CpSesItem *left = &space->items[space->order[i]];
        for (uint32_t k = i + 1U; in_reach(space, left, k, CP_DSN_OUTLINE_ERROR_NM); ++k) {
            CpSesItem *right = &space->items[space->order[k]];
            connect_ring(space, left, right);
            connect_ring(space, right, left);
        }
    }
}

/* The layers with the ring after the route, and those where the route can bring it back.
 * On the others, the board is as before. old_layers has only layers where the copper that
 * stays on the board is sufficient. */
static uint64_t all_layers(const CpSesItem *ring)
{
    return ring->old_layers | ring->fresh_layers | ring->zone_layers;
}

static uint64_t changed_layers(const CpSesItem *ring)
{
    return (ring->fresh_layers | ring->zone_layers) & ~ring->old_layers;
}

/* The layers of the ring to compare. */
static uint64_t layers_of(const CpSesSpace *space, const CpSesItem *ring)
{
    return space->board ? ring->old_layers : changed_layers(ring);
}

typedef struct {
    bool near;
    bool shorted;
} Contact;

/* Compare the ring with one shape of different copper on these layers. Copper of the route
 * on a pad is refused before (is_short in ses_check.c). So a contact here is a result of the
 * route only when new copper brought the ring back. */
static void compare_shape(const CpSesSpace *space, const CpSesItem *ring,
                          const CpSesItem *item, const CpSesShape *shape, int32_t limit,
                          uint64_t layers, Contact *contact)
{
    const uint64_t made = space->board ? layers : layers & ring->fresh_layers;
    const double overlap = space->board
        ? (double)CP_DSN_OUTLINE_ERROR_NM : (double)CP_DSN_TOLERANCE_NM;
    if (layers == 0U || far_away(&ring->box, &item->box, limit)
        || !near_shapes(space, &ring->shape, shape, (double)limit - (double)CP_DSN_TOLERANCE_NM)) {
        return;
    }
    contact->near = true;
    if (made != 0U && near_shapes(space, &ring->shape, shape, -overlap)) {
        contact->shorted = true;
    }
}

/* Compare the ring with one piece of copper. A zone keeps its distance when KiCad fills
 * it again. The other piece can be a ring that does not come back, and then only its hole
 * is there. When it comes back too, look_at compares the two in both directions. */
static void compare_item(const CpSesSpace *space, const CpSesItem *ring,
                         const CpSesItem *item, Contact *contact)
{
    const uint64_t both = all_layers(ring) & item->layers.bits[0];
    if (both == 0U || item->kind == CP_SES_PLANE
        || (item->net == ring->net && ring->net != CP_BOARD_NONE)) {
        return;
    }
    const int32_t limit = larger(clearance_of(space->job, ring), clearance_of(space->job, item));
    if (!is_ring(item)) {
        const uint64_t layers = both & (item->fresh ? UINT64_MAX : layers_of(space, ring));
        compare_shape(space, ring, item, &item->shape, limit, layers, contact);
        return;
    }
    const uint64_t changed = both & layers_of(space, ring);
    compare_shape(space, ring, item, &item->shape, limit, changed & all_layers(item), contact);
    compare_shape(space, ring, item, &item->hole, larger(limit, space->job->hole_clearance),
                  changed & ~all_layers(item), contact);
}

/* Compare the ring with the areas for drawn copper, texts and holes, and with the edge.
 * An area without a clearance is not copper. An area can be larger than its copper, so
 * this never proves a contact. */
static bool near_area(const CpSesSpace *space, const CpSesItem *ring)
{
    const CpDsnJob *job = space->job;
    const CpBoardLayerSet layers = {{changed_layers(ring), 0U}};
    const int32_t own = clearance_of(job, ring);
    const double tolerance = (double)CP_DSN_TOLERANCE_NM;
    if (layers.bits[0] == 0U
        || !spend(space->steps, (uint64_t)job->keepout_count + job->contour_count)) {
        return false;
    }
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        const CpDsnKeepout *area = &job->keepouts[i];
        const CpSesShape shape = shape_at(job, &area->shape);
        if (area->tracks && area->clearance > 0 && cp_dsn_layers_overlap(&area->layers, &layers)
            && near_shapes(space, &ring->shape, &shape,
                           (double)larger(own, area->clearance) - tolerance)) {
            return true;
        }
    }
    for (uint32_t i = 0U; i < job->contour_count; ++i) {
        const CpSesShape edge = {&job->points[job->contours[i].first_point],
                                 job->contours[i].point_count, 0.0, true, false};
        if (near_shapes(space, &ring->shape, &edge, (double)job->edge_clearance - tolerance)) {
            return true;
        }
    }
    return false;
}

/* The largest clearance of the job. */
static int32_t largest_clearance(const CpDsnJob *job)
{
    int32_t most = job->hole_clearance;
    for (uint32_t i = 0U; i < job->class_count; ++i) {
        most = larger(most, job->classes[i].clearance);
    }
    for (uint32_t i = 0U; i < job->pad_count; ++i) {
        most = larger(most, job->pads[i].clearance);
    }
    for (uint32_t i = 0U; i < job->plane_count; ++i) {
        most = larger(most, job->planes[i].clearance);
    }
    return most;
}

/* Compare a ring that comes back with one other piece. Return true for a short circuit,
 * with its place. */
static bool look_at(const CpSesSpace *space, CpSesItem *ring, const CpSesItem *item,
                    CpSesRings *result)
{
    Contact contact = {false, false};
    if (is_ring(ring) && all_layers(ring) != 0U) {
        compare_item(space, ring, item, &contact);
        ring->crowded = (bool)(ring->crowded || contact.near);
    }
    if (contact.shorted) {
        /* The track or via that made the contact. */
        result->line = ring->line > 0U ? ring->line : item->line;
        result->net = ring->net;
        result->shorted = true;
    }
    return contact.shorted;
}

/* Is new copper, or a ring that comes back, in this zone or too near to it? Then the filling
 * in the board file is old. */
static bool needs_filling(const CpSesSpace *space, const CpSesItem *item, const CpSesItem *zone)
{
    const uint64_t layers = item->fresh ? item->layers.bits[0] : changed_layers(item);
    const int32_t limit = larger(clearance_of(space->job, item), clearance_of(space->job, zone));
    return (bool)(zone->kind == CP_SES_PLANE && (layers & zone->layers.bits[0]) != 0U
                  && (item->net != zone->net || item->net == CP_BOARD_NONE)
                  && !far_away(&item->box, &zone->box, limit)
                  && near_shapes(space, &item->shape, &zone->shape, (double)limit));
}

static void look_at_both(const CpSesSpace *space, CpSesItem *left, CpSesItem *right,
                         CpSesRings *result)
{
    result->refill = (bool)(result->refill || needs_filling(space, left, right)
                            || needs_filling(space, right, left));
    if (!look_at(space, left, right, result)) {
        (void)look_at(space, right, left, result);
    }
}

static void compare_rings(const CpSesSpace *space, CpSesRings *result)
{
    const int32_t limit = largest_clearance(space->job);
    for (uint32_t i = 0U; i < space->count && !result->shorted; ++i) {
        CpSesItem *left = &space->items[space->order[i]];
        for (uint32_t k = i + 1U; !result->shorted && in_reach(space, left, k, limit); ++k) {
            look_at_both(space, left, &space->items[space->order[k]], result);
        }
    }
}

CpSesRings cp_ses_rings(const CpSesSpace *space)
{
    CpSesRings result = {0U, false, 0U, CP_BOARD_NONE, false};
    find_rings(space);
    compare_rings(space, &result);
    for (uint32_t i = 0U; i < space->count; ++i) {
        const CpSesItem *ring = &space->items[i];
        const bool near = (bool)(is_ring(ring) && !result.shorted
                                 && (ring->crowded || near_area(space, ring)));
        result.near += near ? 1U : 0U;
    }
    return result;
}

/* ---- Holes of new vias ------------------------------------------------- */

/* The hole of a via as a disc. */
typedef struct {
    CpBoardPoint position;
    int32_t drill;
} Drill;

static bool near_holes(const CpDsnJob *job, const Drill *left, const Drill *right)
{
    const CpSesShape one = {&left->position, 1U, (double)left->drill / 2.0, false, false};
    const CpSesShape two = {&right->position, 1U, (double)right->drill / 2.0, false, false};
    return cp_ses_closer(&one, &two,
                         (double)job->hole_to_hole - (double)CP_DSN_TOLERANCE_NM);
}

static bool near_a_via(const CpDsnJob *job, const CpRouterSession *session, uint32_t index)
{
    const CpSesVia *via = &session->vias[index];
    const Drill hole = {via->position, job->via_types[via->type].drill};
    for (uint32_t i = 0U; i < session->via_count; ++i) {
        const CpSesVia *other = &session->vias[i];
        const Drill second = {other->position, job->via_types[other->type].drill};
        if (i != index && other->added && near_holes(job, &hole, &second)) {
            return true;
        }
    }
    for (uint32_t i = 0U; i < job->via_count; ++i) {
        const CpDsnVia *other = &job->vias[i];
        const Drill second = {other->position, job->via_types[other->type].drill};
        if (other->locked && near_holes(job, &hole, &second)) {
            return true;
        }
    }
    /* The holes of pads and of special vias. */
    for (uint32_t i = 0U; i < job->keepout_count; ++i) {
        const CpDsnKeepout *area = &job->keepouts[i];
        const Drill second = {job->points[area->shape.first_point], area->drill};
        if (area->drill > 0 && near_holes(job, &hole, &second)) {
            return true;
        }
    }
    return false;
}

uint32_t cp_ses_near_vias(const CpDsnJob *job, const CpRouterSession *session,
                          uint64_t *steps)
{
    const uint64_t others = (uint64_t)session->via_count + job->via_count + job->keepout_count;
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < session->via_count; ++i) {
        const CpSesVia *via = &session->vias[i];
        if (via->added && !via->kept && spend(steps, others * (uint64_t)STEPS_PER_EDGE / 2U)) {
            count += near_a_via(job, session, i) ? 1U : 0U;
        }
    }
    return count;
}
