#include <math.h>
#include "geom_math.h"
#include "measure_work.h"

/* What the edges and the openings of two planes add to the upper bound of the inductance, for vias
 * between them.
 *
 * Between two large planes the field of the vias has a closed formula. A current that stays on the
 * common copper of both planes is also possible if there are openings. Its energy between the planes is
 * never less than the real one, and it is the energy in a sheet with these openings. For this sheet:
 *
 * - The sheet has at least the rectangle around two vias up to the nearest edge, on all sides. An exact
 *   calculation of this rectangle with the images of the vias adds 0.767 to 2 log(distance / radius) if
 *   the edge is as far away as the distance of the vias, and 0.083 if it is 3 times as far. So
 *   0.85 (distance / edge)^2 is never too small. An edge that is nearer than the largest distance between
 *   two of the vias is not permitted. See docs/measurements/loop-inductance.md.
 * - An opening in a circle with the radius r, with other openings at a distance, adds not more than
 *   r^2 D^2 / ((a - r)^2 (b - r)^2 (1 - 1 / t^2)). D is the distance of the two vias, and a and b are
 *   the distances of the middle of the circle from them. t is the smallest distance to another circle or
 *   via as a part of the largest permitted radii.
 *
 * In all other cases the current between the planes is not known, and this file gives no value. */

static const double NM = 1e-6;
/* All in mm. The clearance hole of a via of the loop itself is part of the model for vias. */
static const double OWN_HOLE = 1.0;
/* An opening in a circle with a larger radius is an edge of the plane. */
static const double SMALL_HOLE = 2.0;
static const double SAME = 0.25;
static const double EDGES_MORE = 0.85;
static const double HOLES_MORE = 1.5;
/* The holes are nearer to each other than this part of their radii: the formula is not valid. */
static const double NEAREST = 1.05;

/* ---- The circles around the openings ------------------------------------------------------- */

static double from_middle(const CpMeasure *m, CpBoardPoint point, double place[2])
{
    place[0] = ((double)point.x - (double)m->loop.origin.x) * NM;
    place[1] = ((double)point.y - (double)m->loop.origin.y) * NM;
    return hypot(place[0], place[1]);
}

static double between(const double one[2], const double two[2])
{
    return hypot(one[0] - two[0], one[1] - two[1]);
}

static void add_to_box(CpLoopRound *round, const double place[2])
{
    for (int axis = 0; axis < 2; ++axis) {
        round->low[axis] = fmin(round->low[axis], place[axis]);
        round->high[axis] = fmax(round->high[axis], place[axis]);
    }
}

/* The boxes of the openings of one plane. low and high are the corners. */
static void read_boxes(const CpMeasure *m, const CpGeomMesh *mesh, CpLoopRound *rounds)
{
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        const CpGeomTriangle *triangle = &mesh->triangles[i];
        for (int32_t k = 0; triangle->part < 0 && k < 3; ++k) {
            double place[2];
            (void)from_middle(m, mesh->vertices[triangle->vertex[k]].at, place);
            add_to_box(&rounds[-(triangle->part + 1)], place);
        }
    }
}

static void read_radii(const CpMeasure *m, const CpGeomMesh *mesh, CpLoopRound *rounds)
{
    for (uint32_t i = 0U; i < mesh->triangle_count; ++i) {
        const CpGeomTriangle *triangle = &mesh->triangles[i];
        for (int32_t k = 0; triangle->part < 0 && k < 3; ++k) {
            CpLoopRound *round = &rounds[-(triangle->part + 1)];
            double place[2];
            (void)from_middle(m, mesh->vertices[triangle->vertex[k]].at, place);
            round->radius = fmax(round->radius, between(place, round->at));
        }
    }
}

/* Add the circles of the openings of one plane to the list. closed gets a mark for each small one. */
static bool add_rounds(CpMeasure *m, const CpGeomMesh *mesh)
{
    CpMeasureLoop *loop = &m->loop;
    CpLoopRound *rounds = &loop->rounds[loop->round_count];
    const uint32_t count = (uint32_t)mesh->hole_count;
    if (count > (uint32_t)CP_LOOP_ROUNDS - loop->round_count) {
        return false;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        rounds[i] = (CpLoopRound){.low = {INFINITY, INFINITY}, .high = {-INFINITY, -INFINITY}};
    }
    read_boxes(m, mesh, rounds);
    for (uint32_t i = 0U; i < count; ++i) {
        rounds[i].at[0] = (rounds[i].low[0] + rounds[i].high[0]) / 2.0;
        rounds[i].at[1] = (rounds[i].low[1] + rounds[i].high[1]) / 2.0;
    }
    read_radii(m, mesh, rounds);
    for (uint32_t i = 0U; i < count; ++i) {
        loop->closed[i] = rounds[i].radius <= SMALL_HOLE ? 1U : 0U;
    }
    loop->round_count += count;
    return true;
}

/* Keep only the small openings that are not farther from the vias than most. A via goes through both
 * planes, so its two openings are one. */
static void keep_near(CpMeasureLoop *loop, const CpLoopVias *vias, double most)
{
    uint32_t kept = 0U;
    for (uint32_t i = 0U; i < loop->round_count; ++i) {
        CpLoopRound round = loop->rounds[i];
        double nearest = INFINITY;
        bool joined = false;
        for (uint32_t k = 0U; k < vias->count; ++k) {
            nearest = fmin(nearest, between(vias->at[k], round.at));
        }
        for (uint32_t k = 0U; k < kept && !joined; ++k) {
            CpLoopRound *other = &loop->rounds[k];
            const double apart = between(other->at, round.at);
            joined = (bool)(apart <= SAME * fmax(other->radius, round.radius));
            other->radius = joined ? fmax(other->radius, apart + round.radius) : other->radius;
        }
        if (!joined && round.radius <= SMALL_HOLE && nearest - round.radius < most) {
            loop->rounds[kept] = round;
            kept++;
        }
    }
    loop->round_count = kept;
}

/* ---- The conditions ------------------------------------------------------------------------ */

static double largest_distance(const CpLoopVias *vias)
{
    double largest = 0.0;
    for (uint32_t i = 0U; i < vias->count * vias->count; ++i) {
        largest = fmax(largest, between(vias->at[i / vias->count], vias->at[i % vias->count]));
    }
    return largest;
}

/* The distance from the lines between the vias to the nearest edge or large opening of the plane. */
static double edge_of(const CpMeasure *m, const CpGeomMesh *mesh, const CpLoopVias *vias)
{
    double edge = INFINITY;
    for (uint32_t i = 0U; edge > 0.0 && i < vias->count * vias->count; ++i) {
        const double *one = vias->at[i / vias->count];
        const double *two = vias->at[i % vias->count];
        const CpBoardPoint ends[2] = {cp_measure_loop_point(&m->loop, one[0], one[1]),
                                      cp_measure_loop_point(&m->loop, two[0], two[1])};
        const CpGeomSide side = {ends[0], ends[1]};
        const CpGeomShape line = {ends, cp_geom_is_point(side) ? 1U : 2U, 0, false};
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        int32_t beside = 0;
        const bool good = (bool)(cp_geom_plane_edge(mesh, &line, m->loop.closed, &gap, &beside)
                                 == CP_GEOM_OK);
        edge = good ? fmin(edge, (double)gap.distance * NM) : 0.0;
    }
    return edge;
}

/* The distance from the vias to the edge of the area that was read. */
static double edge_of_area(const CpMeasure *m, const CpLoopVias *vias)
{
    const CpBoardBox *area = &m->loop.area;
    double edge = INFINITY;
    for (uint32_t i = 0U; m->loop.cut && i < vias->count; ++i) {
        const CpBoardPoint at = cp_measure_loop_point(&m->loop, vias->at[i][0], vias->at[i][1]);
        const double x = fmin((double)at.x - (double)area->min.x, (double)area->max.x - (double)at.x);
        const double y = fmin((double)at.y - (double)area->min.y, (double)area->max.y - (double)at.y);
        edge = fmin(edge, fmin(x, y) * NM);
    }
    return edge;
}

/* How far the nearest other opening or via is, as a part of the radii. own is true for the opening of a
 * via of the loop. */
static double room_of(const CpMeasureLoop *loop, const CpLoopVias *vias, uint32_t number, bool *own)
{
    const CpLoopRound *round = &loop->rounds[number];
    double room = INFINITY;
    *own = false;
    for (uint32_t i = 0U; i < vias->count; ++i) {
        const double apart = between(vias->at[i], round->at);
        *own = (bool)(*own || (apart < round->radius && round->radius <= OWN_HOLE));
        room = fmin(room, apart / round->radius);
    }
    room = *own ? INFINITY : room;
    for (uint32_t i = 0U; i < loop->round_count; ++i) {
        const CpLoopRound *other = &loop->rounds[i];
        room = i == number ? room : fmin(room, between(other->at, round->at)
                                                   / (other->radius + round->radius));
    }
    return room;
}

/* Calculate the room of each opening. Return false if one of them is too near to another one. */
static bool read_rooms(CpMeasureLoop *loop, const CpLoopVias *vias)
{
    bool good = true;
    for (uint32_t i = 0U; good && i < loop->round_count; ++i) {
        bool own = false;
        const double room = room_of(loop, vias, i, &own);
        loop->rounds[i].factor = own ? 0.0 : 1.0 / (1.0 - 1.0 / (room * room));
        good = (bool)(own || room >= NEAREST);
    }
    return good;
}

/* ---- The result ---------------------------------------------------------------------------- */

bool cp_measure_loop_planes(CpMeasure *m, const CpGeomMesh *const planes[2], const CpLoopVias *vias)
{
    const double most = largest_distance(vias);
    double edge = edge_of_area(m, vias);
    m->loop.round_count = 0U;
    m->loop.outside = (bool)(m->loop.outside || edge < most);
    for (int i = 0; edge >= most && i < 2; ++i) {
        const bool good = (bool)(planes[i] != NULL && add_rounds(m, planes[i]));
        edge = good ? fmin(edge, edge_of(m, planes[i], vias)) : -1.0;
    }
    m->loop.edge = edge;
    if (edge < most) {
        return false;
    }
    keep_near(&m->loop, vias, edge);
    return read_rooms(&m->loop, vias);
}

double cp_measure_loop_pair(const CpMeasureLoop *loop, const double one[2], const double two[2])
{
    const double apart = between(one, two);
    double sum = 0.0;
    for (uint32_t i = 0U; i < loop->round_count; ++i) {
        const CpLoopRound *round = &loop->rounds[i];
        const double near = between(one, round->at) - round->radius;
        const double far = between(two, round->at) - round->radius;
        if (round->factor > 0.0) {
            const double part = round->radius * apart / (near * far);
            sum += round->factor * part * part;
        }
    }
    return EDGES_MORE * (apart / loop->edge) * (apart / loop->edge) + HOLES_MORE * sum;
}
