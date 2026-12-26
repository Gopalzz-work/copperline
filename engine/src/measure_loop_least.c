#include "measure_work.h"
#include <math.h>
#include "geom_math.h"

/* The lower bound of the inductance of one loop: the energy that no current can avoid.
 *
 * All of the current goes through some pieces of the copper: a trace from the pad to its only
 * via, and the two parts. The magnetic field around such a piece must have at least the energy
 * of a long trace in the same surroundings: cp_loop_least gives it for each mm. The field of
 * one mm of the way is in a thin slice across it. Two slices can cross, so each one ends where
 * the other piece of the way is nearer. The energy of the slices together is then not larger
 * than that of the loop.
 *
 * A via between two planes also has a field around it. If it is the only via of the copper of a
 * pad, all of the current goes through it, and the circles around it have at least the
 * energy of the field of a long wire. This counts only at depths where no slice is. */

static const double NM = 1e-6;
/* A slice next to a pad can have a little less energy than one of a long trace. */
static const double PART = 0.97;
static const double UNIT = 0.2;  /* The magnetic constant divided by 2 pi, in nH for each mm. */
static const double COAT = 0.05; /* More than the thickness of the copper in a hole. */

/* The surroundings of a place. planes are the layers of the nearest copper below and above, or
 * the own layer without copper. */
typedef struct {
    CpLoopSpace space;
    uint32_t planes[2];
    bool shared[2]; /* A place on that layer has the same field below or above. */
    bool covered;   /* The place is in a part, above copper of the nets on its layer. */
} Around;

/* ---- Copper of the two nets ----------------------------------------------------------------- */

/* The distance from the edge of a trace to the nearest copper on one side. first is the edge.
 * The openings of the cut start on the left side. */
static double next_copper(const CpMeasureLoopCut *cut, double edge, bool left)
{
    const double reach = CP_LOOP_REACH_MM;
    for (uint32_t i = 0U; i < cut->count; ++i) {
        const double near = left ? cut->to[i] : -cut->from[i];
        const double far = left ? cut->from[i] : -cut->to[i];
        if (near <= edge + 1e-5 && far > edge + 1e-5) {
            return fmin(far, reach) - edge;
        }
    }
    return edge >= reach - 1e-5 ? 1e-5 : 0.0;
}

/* Some copper is not farther than most from the middle of the line. */
static bool has_copper(const CpMeasureLoopCut *cut, double most)
{
    double open = 0.0;
    for (uint32_t i = 0U; i < cut->count; ++i) {
        open += fmax(0.0, fmin(cut->from[i], most) - fmax(cut->to[i], -most));
    }
    return (bool)(open < 2.0 * most - 1e-5);
}

/* Look for other copper of both nets on the own layer. */
static bool look_beside(CpMeasure *m, const CpLoopWay *way, const CpLoopPlace *place,
                        Around *around)
{
    for (uint32_t i = 0U; i < 2U; ++i) {
        CpMeasureLoopCut cut;
        const CpGeomNet *net = cp_measure_loop_net(m, (CpLoopSide)i);
        const CpGeomMesh *mesh = cp_measure_loop_mesh(net, place->layer);
        if (mesh == NULL || !cp_measure_loop_cut(m, mesh, place, &cut)) {
            return false;
        }
        if (way->side == CP_LOOP_PARTS && has_copper(&cut, fmin(place->left, CP_LOOP_REACH_MM))) {
            around->covered = true;
        }
        around->space.left = fmin(around->space.left, next_copper(&cut, place->left, true));
        around->space.right = fmin(around->space.right, next_copper(&cut, place->right, false));
    }
    return true;
}

/* One of the nets has copper on a layer, up to the largest distance that this file looks at. The
 * layer then counts as a complete plane. This makes the bound only smaller, because more copper
 * never makes the inductance larger. Without this copper, no wall is nearer than that distance. */
static bool layer_has_copper(CpMeasure *m, const CpLoopPlace *place, uint32_t layer, bool *found)
{
    *found = false;
    for (uint32_t i = 0U; i < 2U; ++i) {
        CpMeasureLoopCut cut;
        const CpGeomMesh *mesh = cp_measure_loop_mesh(cp_measure_loop_net(m, (CpLoopSide)i), layer);
        if (mesh == NULL || !cp_measure_loop_cut(m, mesh, place, &cut)) {
            return false;
        }
        *found = (bool)(*found || has_copper(&cut, CP_LOOP_REACH_MM));
    }
    return true;
}

/* Look for the nearest layer with copper of one of the nets below or above the place. */
static bool look_across(CpMeasure *m, const CpLoopPlace *place, bool down, Around *around)
{
    const uint32_t steps = down ? m->index->copper_count - 1U - place->layer : place->layer;
    bool found = false;
    for (uint32_t i = 1U; !found && i <= steps; ++i) {
        const uint32_t layer = down ? place->layer + i : place->layer - i;
        if (!layer_has_copper(m, place, layer, &found)) {
            return false;
        }
        if (found) {
            *(down ? &around->space.below : &around->space.above) = fmax(
                1e-3, (double)cp_measure_stack_between(&m->stack, place->layer, layer) * NM);
            around->planes[down ? 0 : 1] = layer;
        }
    }
    return true;
}

/* ---- Other places of the way ----------------------------------------------------------------- */

/* The largest distance from the first place that belongs to its slice, because farther places
 * are nearer to the second one. */
static double slice_end(const CpLoopPlace *one, const CpLoopPlace *two)
{
    const double x = two->at[0] - one->at[0];
    const double y = two->at[1] - one->at[1];
    const double turn = one->along[0] * two->along[1] - one->along[1] * two->along[0];
    const double ahead = x * two->along[0] + y * two->along[1];
    if (fabs(turn) < 0.02) {
        const double side = fabs(x * one->along[1] - y * one->along[0]);
        return fabs(ahead) < 0.35 * (one->step + two->step) && side > 1e-6 ? side / 2.0
                                                                           : INFINITY;
    }
    const double cross = ahead / turn;
    const double left = one->at[0] - cross * one->along[1] - two->at[0];
    const double up = one->at[1] + cross * one->along[0] - two->at[1];
    return hypot(left, up) < fabs(cross) ? fabs(cross) : INFINITY;
}

/* Copper of the nets is between the two layers, so the fields are separate. */
static bool is_behind(const Around *around, uint32_t own, uint32_t other)
{
    return other > own ? (bool)(around->planes[0] > own && around->planes[0] < other)
                       : (bool)(around->planes[1] < own && around->planes[1] > other);
}

/* The slice of a place on another layer ends in the middle between both places. */
static void limit_across(const CpMeasure *m, const CpLoopPlace *place, const CpLoopPlace *other,
                         Around *around)
{
    const double high =
        (double)cp_measure_stack_between(&m->stack, place->layer, other->layer) * NM;
    const double far = hypot(hypot(other->at[0] - place->at[0], other->at[1] - place->at[1]),
                             high);
    around->space.reach = fmin(around->space.reach, fmax(1e-3, far / 2.0));
    around->shared[0] = (bool)(around->shared[0] || other->layer == around->planes[0]);
    around->shared[1] = (bool)(around->shared[1] || other->layer == around->planes[1]);
}

/* Limit the slice of one place by the other places of a way. */
static void limit_slice(const CpMeasure *m, const CpLoopWay *way, const CpLoopPlace *place,
                        Around *around)
{
    for (uint32_t i = 0U; i < way->place_count; ++i) {
        const CpLoopPlace *other = &way->places[i];
        if (!other->all || other == place) {
            continue;
        }
        if (other->layer == place->layer) {
            around->space.reach = fmin(around->space.reach, slice_end(place, other));
        } else if (!is_behind(around, place->layer, other->layer)) {
            limit_across(m, place, other, around);
        }
    }
}

/* ---- The lower bound ---------------------------------------------------------------------- */

/* Add the depths between the two planes of a place. Bit i is that below layer i. */
static void use_depths(const CpMeasure *m, const Around *around, uint32_t layer, uint32_t *used)
{
    const uint32_t top = around->planes[1] == layer ? 0U : around->planes[1];
    const uint32_t end = around->planes[0] == layer ? m->index->copper_count : around->planes[0];
    for (uint32_t i = top; i < end; ++i) {
        *used |= 1U << i;
    }
}

/* Add the energy in the slice of one place of a way. */
static bool add_place(CpMeasure *m, CpMeasureLoopSum *sum, const CpLoopWay *way, uint32_t index,
                      uint32_t *used)
{
    const CpLoopPlace *place = &way->places[index];
    Around around = {{place->left + place->right,
                      (double)m->stack.copper[place->layer] * NM, 0.0, 0.0, CP_LOOP_REACH_MM,
                      CP_LOOP_REACH_MM, 4.0 * CP_LOOP_REACH_MM},
                     {place->layer, place->layer}, {false, false}, false};
    if (!look_beside(m, way, place, &around) || !look_across(m, place, true, &around)
        || !look_across(m, place, false, &around)) {
        return false;
    }
    for (uint32_t i = 0U; i < 3U; ++i) {
        limit_slice(m, sum->ways[i], place, &around);
    }
    /* Both slices have the field between the two layers, so each one gets half of it. */
    around.space.below *= around.shared[0] ? 0.5 : 1.0;
    around.space.above *= around.shared[1] ? 0.5 : 1.0;
    if (!around.covered) {
        use_depths(m, &around, place->layer, used);
        sum->least += PART * place->step * cp_loop_least(&around.space);
    }
    return true;
}

/* The first layer where the current of a hole can go to other copper, on the way from one layer
 * to another one. An inner layer without a second hole in its copper has no current. */
static uint32_t next_layer(const CpMeasureLoop *loop, const CpGeomNet *net,
                           const CpGeomStop *start, uint32_t to)
{
    const uint32_t from = start->layer;
    const uint32_t steps = to > from ? to - from : from - to;
    for (uint32_t i = 1U; i < steps; ++i) {
        const CpGeomStop stop = {start->at, to > from ? from + i : from - i};
        if (!cp_measure_loop_one_link(loop, net, &stop)) {
            return stop.layer;
        }
    }
    return to;
}

/* The distance to the edge of the area in mm. Farther away, the copper is not known. */
static double to_edge(const CpMeasureLoop *loop, CpBoardPoint at)
{
    const double x = fmin((double)at.x - (double)loop->area.min.x,
                          (double)loop->area.max.x - (double)at.x);
    const double y = fmin((double)at.y - (double)loop->area.min.y,
                          (double)loop->area.max.y - (double)at.y);
    return loop->cut ? fmax(0.0, fmin(x, y) * NM) : INFINITY;
}

/* Half of the distance from a hole to the nearest other hole of both nets, in mm. */
static double half_way(CpMeasure *m, CpBoardPoint at)
{
    double least = fmin(2.0 * CP_LOOP_REACH_MM, to_edge(&m->loop, at));
    for (uint32_t i = 0U; i < 2U; ++i) {
        const CpGeomNet *net = cp_measure_loop_net(m, (CpLoopSide)i);
        for (uint32_t k = 0U; net != NULL && k < net->link_count; ++k) {
            const CpGeomSide side = {at, net->links[k].at};
            const double far = cp_geom_span(side) * NM;
            least = far > 0.0 ? fmin(least, far) : least;
        }
    }
    return least / 2.0;
}

/* The energy around a via that is the only one of the copper at its layer from. */
static double around_via(CpMeasure *m, const CpLoopWay *way, const CpLoopPiece *piece,
                         bool back, uint32_t used)
{
    const uint32_t from = back ? piece->last : piece->first;
    const CpGeomStop stop = {cp_measure_loop_point(&m->loop, piece->from[0], piece->from[1]),
                             from};
    const CpGeomNet *net = cp_measure_loop_net(m, way->side);
    if (net == NULL || !cp_measure_loop_one_link(&m->loop, net, &stop)) {
        return 0.0;
    }
    const uint32_t to = next_layer(&m->loop, net, &stop, back ? piece->first : piece->last);
    const double ratio = half_way(m, stop.at) / (piece->radius + COAT);
    double high = 0.0;
    for (uint32_t i = from < to ? from : to; i < (from < to ? to : from); ++i) {
        high += (used & (1U << i)) == 0U
            ? (double)cp_measure_stack_between(&m->stack, i, i + 1U) * NM : 0.0;
    }
    return ratio > 1.0 ? UNIT * high * log(ratio) : 0.0;
}

/* The first and the last via of a way are at the copper of its two pads. */
static double around_vias(CpMeasure *m, const CpLoopWay *way, uint32_t used)
{
    uint32_t first = 0U;
    uint32_t last = way->count;
    while (first < way->count && way->pieces[first].width > 0.0) {
        first++;
    }
    while (last > first + 1U && way->pieces[last - 1U].width > 0.0) {
        last--;
    }
    if (first >= way->count) {
        return 0.0;
    }
    return around_via(m, way, &way->pieces[first], false, used)
        + (last > first + 1U ? around_via(m, way, &way->pieces[last - 1U], true, used) : 0.0);
}

bool cp_measure_loop_least(CpMeasure *m, CpMeasureLoopSum *sum)
{
    uint32_t used = 0U;
    bool good = true;
    sum->least = 0.0;
    for (uint32_t i = 0U; i < 3U; ++i) {
        const CpLoopWay *way = sum->ways[i];
        for (uint32_t k = 0U; good && k < way->place_count; ++k) {
            good = (bool)(!way->places[k].all || add_place(m, sum, way, k, &used));
        }
    }
    sum->least += around_vias(m, sum->ways[0], used) + around_vias(m, sum->ways[1], used);
    return good;
}
