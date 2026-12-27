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

/* ---- Copper that can be removed ---------------------------------------- */

static bool is_ring(const CpSesItem *item)
{
    return (bool)(item->hole.count > 0U);
}

static int32_t larger(int32_t left, int32_t right)
{
    return left > right ? left : right;
}

/* The net of a piece. The tracks and vias without a net have a net of the job, but for KiCad
 * they have no net, as a pad. */
static uint32_t net_of(const CpSesSpace *space, const CpSesItem *item)
{
    return item->net == space->job->bare_net ? CP_BOARD_NONE : item->net;
}

/* KiCad needs a distance between these pieces. Two pieces without a net are different. */
static bool differs(const CpSesSpace *space, const CpSesItem *left, const CpSesItem *right)
{
    const uint32_t net = net_of(space, left);
    return (bool)(net == CP_BOARD_NONE || net != net_of(space, right));
}

/* The clearance of the net class, or of the piece if that is larger. */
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

/* All pieces of a pad have the box of the pad. So most pieces of two pads that are near each other
 * are far apart, and the first test finds that with little work. */
static bool near_shapes(const CpSesSpace *space, const CpSesShape *left,
                        const CpSesShape *right, double gap)
{
    const bool apart = cp_ses_apart(left, right, gap);
    const uint64_t steps = apart ? (uint64_t)left->count + right->count
        : (uint64_t)STEPS_PER_EDGE * left->count * right->count;
    return (bool)(spend(space->steps, steps) && !apart && cp_ses_closer(left, right, gap));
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

/* ---- Where the copper is possibly there -------------------------------- */

/* Is there a contact? Without sure, a contact that is possible is sufficient. The outline of
 * a polygon has an error, and a disc or a line has only the tolerance. */
static bool in_contact(const CpSesSpace *space, const CpSesShape *left,
                       const CpSesShape *right, bool sure)
{
    const double error = left->solid || right->solid
        ? (double)CP_DSN_OUTLINE_ERROR_NM : (double)CP_DSN_TOLERANCE_NM;
    return near_shapes(space, left, right, sure ? -error : error);
}

/* The copper that connects: only the hole, when KiCad can remove the other copper. */
static const CpSesShape *joint_of(const CpSesItem *item)
{
    return is_ring(item) ? &item->hole : &item->shape;
}

/* Does this piece touch the pad of the ring on one of its layers? Where the copper can be
 * removed, a pad has only its hole. */
static bool touches(const CpSesSpace *space, const CpSesItem *ring, const CpSesItem *item, // NOLINT(bugprone-easily-swappable-parameters)
                    bool sure)
{
    const CpDsnPad *pad = &space->job->pads[ring->pad];
    bool found = false;
    for (uint32_t i = 0U; !found && i < pad->copper_count; ++i) {
        const CpDsnCopper *copper = &space->job->copper[pad->first_copper + i];
        const CpSesShape shape = shape_at(space->job,
                                          copper->hole_only ? &pad->hole : &copper->shape);
        found = (bool)(cp_dsn_layers_overlap(&copper->layers, &item->layers)
                       && in_contact(space, &shape, joint_of(item), sure));
    }
    return found;
}

/* The distance for a possible connection. It contains the largest opening of the solder mask
 * around copper, because KiCad also looks for contacts there. */
static int32_t reach_of(const CpDsnJob *job)
{
    return (int32_t)CP_DSN_CONTACT_NM + job->contact_margin;
}

/* Is it possible that KiCad finds a connection between the pad of this ring and this piece? This
 * is wider than the rule of KiCad, so that an error in our knowledge of that rule gives no
 * missing copper. The box of a ring contains all copper of its pad and its holes. The caller
 * knows that the two boxes are near each other. */
static bool can_connect(const CpSesSpace *space, const CpSesItem *ring, const CpSesItem *item)
{
    const uint32_t net = net_of(space, item);
    const uint32_t own = net_of(space, ring);
    /* KiCad can give each net to a via without one. A pad keeps its net. */
    const bool any = (bool)(own == CP_BOARD_NONE && space->job->pads[ring->pad].via);
    if (net != CP_BOARD_NONE && net != own && !any) {
        return (bool)(item->kind != CP_SES_PLANE && touches(space, ring, item, false));
    }
    if (item->pad != CP_BOARD_NONE || item->arc) {
        return true;
    }
    const CpBoardBox *box = &ring->box;
    const CpBoardPoint corners[4] = {box->min, {box->max.x, box->min.y}, box->max,
                                     {box->min.x, box->max.y}};
    const CpSesShape around = {corners, 4U, 0.0, true, true};
    return near_shapes(space, &around, &item->shape, (double)reach_of(space->job));
}

/* The layers on which the pad of the ring is there with certainty, because of this piece. This is the
 * exact rule of KiCad (see ses_space.h), for forms that the job knows exactly. */
static uint64_t sure_layers(const CpSesSpace *space, const CpSesItem *ring,
                            const CpSesItem *item)
{
    const CpDsnPad *pad = item->pad == CP_BOARD_NONE ? NULL : &space->job->pads[item->pad];
    const bool pads = (bool)(ring->part != CP_BOARD_NONE && item->part != CP_BOARD_NONE);
    if (differs(space, ring, item) || ring->vague || item->vague || item->arc
        || (pads && (ring->part == item->part || space->job->pads[item->pad].removes))
        || !touches(space, ring, item, true)) {
        return 0U;
    }
    const uint64_t span = item->span.bits[0];
    /* A pad without plating is only on its first layer. */
    return pad == NULL || pad->plated ? span : span & (~span + 1U);
}

/* The item can connect to this ring on its layers. certain has the layers where the pad is
 * there with certainty. */
static void connect_ring(CpSesItem *ring, const CpSesItem *item, uint64_t certain)
{
    const uint64_t layers = ring->layers.bits[0] & item->span.bits[0];
    const uint64_t sure = layers & certain;
    ring->maybe |= layers;
    /* KiCad fills each zone again after the route, so its copper can be new too. */
    ring->changed |= item->fresh || item->kind == CP_SES_PLANE ? layers : 0U;
    ring->sure |= sure;
    if (item->fresh && sure != 0U) {
        ring->fresh_sure |= sure;
        ring->line = item->line;
    }
}

/* The pieces of a pad are one after the other. Return their number for the first one, and 0 for
 * each other piece and for copper that is not of a pad. */
static uint32_t pad_pieces(const CpSesSpace *space, uint32_t index)
{
    const uint32_t pad = space->items[index].pad;
    return pad == CP_BOARD_NONE || (index > 0U && space->items[index - 1U].pad == pad)
        ? 0U : space->job->pads[pad].copper_count;
}

/* Connect all rings of a pad with one other piece. All pieces of the pad have the same box, net
 * and part. Thus the contact is examined one time, at the first piece of the pad. A curve in a
 * pad can have hundreds of pieces, so the work must not grow with a pad for each of them. */
static void connect_pad(const CpSesSpace *space, uint32_t first, const CpSesItem *item)
{
    CpSesItem *pieces = &space->items[first];
    const uint32_t count = pad_pieces(space, first);
    uint64_t rings = 0U;
    if (count == 0U || item->pad == pieces->pad
        || far_away(&pieces->box, &item->box, reach_of(space->job)) || !spend(space->steps, count)) {
        return;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        rings |= is_ring(&pieces[i]) ? pieces[i].layers.bits[0] : 0U;
    }
    if ((rings & item->span.bits[0]) == 0U || !can_connect(space, pieces, item)) {
        return;
    }
    const uint64_t certain = sure_layers(space, pieces, item);
    for (uint32_t i = 0U; i < count; ++i) {
        if (is_ring(&pieces[i])) {
            connect_ring(&pieces[i], item, certain);
        }
    }
}

static void find_rings(const CpSesSpace *space)
{
    for (uint32_t i = 0U; i < space->count; ++i) {
        const uint32_t left = space->order[i];
        for (uint32_t k = i + 1U;
             in_reach(space, &space->items[left], k, reach_of(space->job)); ++k) {
            const uint32_t right = space->order[k];
            connect_pad(space, left, &space->items[right]);
            connect_pad(space, right, &space->items[left]);
        }
    }
}

/* ---- What is too near to it -------------------------------------------- */

/* The layers where a contact with the ring is an error with certainty. Before the route, that
 * is an error of the board. After it, only new copper can cause one. */
static uint64_t made_layers(const CpSesSpace *space, const CpSesItem *ring)
{
    return space->board ? ring->sure : ring->fresh_sure;
}

/* Is the overlap of the ring and the shape a certain contact? The copper of a pad that KiCad
 * does not see completely is no proof. */
static bool overlaps(const CpSesSpace *space, const CpSesItem *ring, const CpSesItem *item,
                     const CpSesShape *shape)
{
    const bool rough = (bool)(space->board || ring->shape.solid || shape->solid || item->arc);
    return (bool)(!item->vague
                  && near_shapes(space, &ring->shape, shape,
                                 rough ? -(double)CP_DSN_OUTLINE_ERROR_NM
                                       : -(double)CP_DSN_TOLERANCE_NM));
}

/* near is for copper that the route can have changed, and old for all other copper. */
typedef struct {
    bool near;
    bool old;
    bool shorted;
} Contact;

/* One comparison of a ring. layers has the layers where both are possibly there, sure those
 * where the other one is there with certainty, and changed those where the route can have
 * changed one of them. */
typedef struct {
    int32_t limit;
    uint64_t layers;
    uint64_t sure;
    uint64_t changed;
} Look;

static void note(Contact *contact, uint64_t layers, uint64_t changed) // NOLINT(bugprone-easily-swappable-parameters)
{
    contact->near = (bool)(contact->near || (layers & changed) != 0U);
    contact->old = (bool)(contact->old || (layers & changed) == 0U);
}

/* Compare the ring with one shape of different copper. */
static void compare_shape(const CpSesSpace *space, const CpSesItem *ring, const CpSesItem *item,
                          const CpSesShape *shape, const Look *look, Contact *contact)
{
    if (look->layers == 0U
        || !near_shapes(space, &ring->shape, shape,
                        (double)look->limit - (double)CP_DSN_TOLERANCE_NM)) {
        return;
    }
    note(contact, look->layers, look->changed);
    if ((look->layers & look->sure & made_layers(space, ring)) != 0U
        && overlaps(space, ring, item, shape)) {
        contact->shorted = true;
    }
}

/* Is the ring in a rule area without vias or without pads? */
static bool is_banned(const CpSesSpace *space, const CpSesItem *ring, const CpSesItem *area)
{
    const bool via = space->job->pads[ring->pad].via;
    return (bool)((via ? area->no_vias : area->no_pads)
                  && near_shapes(space, &ring->shape, &area->shape,
                                 (double)CP_DSN_OUTLINE_ERROR_NM));
}

/* Compare the ring with one piece of copper or one area. A zone keeps its distance when KiCad
 * fills it again. The other piece can be a ring too. Then its hole is there, and its copper
 * is possibly there. */
static void compare_item(const CpSesSpace *space, const CpSesItem *ring,
                         const CpSesItem *item, Contact *contact)
{
    const uint64_t both = ring->maybe & item->layers.bits[0];
    const int32_t limit = larger(clearance_of(space->job, ring), clearance_of(space->job, item));
    const int32_t to_hole = larger(limit, space->job->hole_clearance);
    if (both == 0U || item->kind == CP_SES_PLANE || item->pad == ring->pad
        || !differs(space, ring, item)
        || far_away(&ring->box, &item->box, to_hole)) {
        return;
    }
    if (item->no_vias || item->no_pads) {
        if (is_banned(space, ring, item)) {
            note(contact, both, ring->changed);
        }
    } else if (is_ring(item)) {
        const Look copper = {limit, both & item->maybe, item->sure, ring->changed | item->changed};
        const Look hole = {to_hole, both, UINT64_MAX, ring->changed};
        compare_shape(space, ring, item, &item->shape, &copper, contact);
        compare_shape(space, ring, item, &item->hole, &hole, contact);
    } else {
        const Look copper = {limit, both, UINT64_MAX, item->fresh ? UINT64_MAX : ring->changed};
        compare_shape(space, ring, item, &item->shape, &copper, contact);
    }
}

static bool near_edge(const CpSesSpace *space, const CpSesItem *ring)
{
    const CpDsnJob *job = space->job;
    const double limit = (double)job->edge_clearance - (double)CP_DSN_TOLERANCE_NM;
    bool near = false;
    for (uint32_t i = 0U; !near && i < job->contour_count; ++i) {
        const CpSesShape edge = {&job->points[job->contours[i].first_point],
                                 job->contours[i].point_count, 0.0, true, false};
        near = near_shapes(space, &ring->shape, &edge, limit);
    }
    return near;
}

/* The largest distance that two pieces need. */
static int32_t largest_clearance(const CpSesSpace *space)
{
    int32_t most = space->job->hole_clearance;
    for (uint32_t i = 0U; i < space->count; ++i) {
        most = larger(most, clearance_of(space->job, &space->items[i]));
    }
    return most;
}

/* Compare a ring that is possibly there with one other piece. Return true for a certain short
 * circuit, with its place. */
static bool look_at(const CpSesSpace *space, CpSesItem *ring, const CpSesItem *item,
                    CpSesRings *result)
{
    Contact contact = {false, false, false};
    if (ring->maybe != 0U) {
        compare_item(space, ring, item, &contact);
        ring->crowded = (bool)(ring->crowded || contact.near);
        ring->crowded_before = (bool)(ring->crowded_before || contact.old);
    }
    if (contact.shorted) {
        /* The track or via that made the contact. */
        result->line = ring->line;
        result->net = ring->net;
        result->shorted = true;
    }
    return contact.shorted;
}

/* Is new copper, or a ring that is possibly there, in this zone or too near to it? Then the
 * filling in the board file can be old. */
static bool needs_filling(const CpSesSpace *space, const CpSesItem *item, const CpSesItem *zone)
{
    const uint64_t layers = item->fresh ? item->layers.bits[0] : item->maybe;
    const int32_t limit = larger(clearance_of(space->job, item), clearance_of(space->job, zone));
    return (bool)(zone->kind == CP_SES_PLANE && (layers & zone->layers.bits[0]) != 0U
                  && differs(space, item, zone) && !far_away(&item->box, &zone->box, limit)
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
    const int32_t limit = largest_clearance(space);
    for (uint32_t i = 0U; i < space->count && !result->shorted; ++i) {
        CpSesItem *left = &space->items[space->order[i]];
        for (uint32_t k = i + 1U; !result->shorted && in_reach(space, left, k, limit); ++k) {
            look_at_both(space, left, &space->items[space->order[k]], result);
        }
    }
}

CpSesRings cp_ses_rings(const CpSesSpace *space)
{
    CpSesRings result = {0U, 0U, false, 0U, CP_BOARD_NONE, false};
    find_rings(space);
    compare_rings(space, &result);
    for (uint32_t i = 0U; i < space->count && !result.shorted; ++i) {
        const CpSesItem *ring = &space->items[i];
        const bool edge = (bool)(ring->maybe != 0U && near_edge(space, ring));
        const bool near = (bool)(ring->crowded || (edge && ring->changed != 0U));
        result.near += near ? 1U : 0U;
        result.old += !near && (edge || ring->crowded_before) ? 1U : 0U;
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
