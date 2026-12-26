#include "measure_work.h"
#include <math.h>
#include "geom_math.h"

/* The way of the current between two pads, as straight pieces with the width of the copper
 * there.
 *
 * cp_geom_path gives the shortest way, which touches the corners of the copper. The current
 * uses all of the copper beside it. So at each place of the way this file looks to both sides
 * up to the edge of the copper, and puts the piece in the middle of the free copper. The
 * current of a pad or a via cannot use wide copper at once: the width grows by the distance on
 * each side, which is an angle of 45 degrees. */

enum {
    PLACE_STEP = 200000
};

static const double NM = 1e-6;    /* One nanometre in mm. */
static const double LEAST = 1e-3; /* The smallest width in mm. */

/* ---- The copper across a way --------------------------------------------------------------- */

CpBoardPoint cp_measure_loop_point(const CpMeasureLoop *loop, double x, double y)
{
    const CpBoardPoint point = {
        (int32_t)cp_geom_round(fmax(-1e9, fmin(1e9, x / NM + (double)loop->origin.x))),
        (int32_t)cp_geom_round(fmax(-1e9, fmin(1e9, y / NM + (double)loop->origin.y)))};
    return point;
}

CpGeomNet *cp_measure_loop_net(CpMeasure *m, CpLoopSide side)
{
    const uint32_t net = m->loop.nets[side];
    if (m->trial_on && net == m->loop.trials[0]) {
        return &m->trial_geom;
    }
    return m->trial_on && net == m->loop.trials[1] ? &m->trial_more : cp_measure_net(m, net);
}

const CpGeomMesh *cp_measure_loop_mesh(const CpGeomNet *net, uint32_t layer)
{
    return net != NULL && layer < net->layer_count ? &net->layers[layer] : NULL;
}

bool cp_measure_loop_cut(CpMeasure *m, const CpGeomMesh *mesh, const CpLoopPlace *place,
                         CpMeasureLoopCut *cut)
{
    CpGeomOpening openings[CP_LOOP_OPENINGS] = {{.part = 0}};
    CpGeomCover cover = {.openings = openings, .capacity = (uint32_t)CP_LOOP_OPENINGS};
    const double reach = CP_LOOP_REACH_MM;
    const CpBoardPoint points[2] = {
        cp_measure_loop_point(&m->loop, place->at[0] - place->along[1] * reach,
                              place->at[1] + place->along[0] * reach),
        cp_measure_loop_point(&m->loop, place->at[0] + place->along[1] * reach,
                              place->at[1] - place->along[0] * reach)};
    const CpGeomStatus status = cp_geom_cover(mesh, points, 2U, &cover);
    if (status != CP_GEOM_OK) {
        cp_measure_geom_failed(m, status == CP_GEOM_CUT ? CP_GEOM_FULL : status);
        return false;
    }
    cut->count = cover.count;
    for (uint32_t i = 0U; i < cover.count; ++i) {
        const CpGeomSide start = {points[0], openings[i].from};
        const CpGeomSide end = {points[0], openings[i].to};
        cut->from[i] = reach - cp_geom_span(start) * NM;
        cut->to[i] = reach - cp_geom_span(end) * NM;
        cut->parts[i] = openings[i].part;
    }
    return true;
}

/* The free copper on both sides of a place. same is true if the openings on the two sides are
 * one hole, or the area around all copper. */
typedef struct {
    double left;
    double right;
    bool same;
} Across;

static bool read_across(CpMeasure *m, const CpGeomMesh *mesh, const CpLoopPlace *place,
                        Across *across)
{
    CpMeasureLoopCut cut;
    int32_t parts[2] = {1, 2};
    across->left = CP_LOOP_REACH_MM;
    across->right = CP_LOOP_REACH_MM;
    if (!cp_measure_loop_cut(m, mesh, place, &cut)) {
        return false;
    }
    for (uint32_t i = 0U; i < cut.count; ++i) {
        if (cut.from[i] + cut.to[i] > 0.0) {
            across->left = fmax(0.0, cut.to[i]);
            parts[0] = cut.parts[i];
        } else if (-cut.from[i] < across->right) {
            across->right = fmax(0.0, -cut.from[i]);
            parts[1] = cut.parts[i];
        }
    }
    across->same = (bool)(parts[0] == parts[1]);
    return true;
}

/* ---- Flat pieces --------------------------------------------------------------------------- */

/* A line of points on one layer, from the place first in CpMeasure.stops. */
typedef struct {
    const CpGeomStop *stops;
    uint32_t count;
    double widths[2]; /* The width of the current at its two ends. */
    bool all; /* No other via connects the copper: see CpLoopPlace. */
} Line;

static double line_length(const Line *line)
{
    double length = 0.0;
    for (uint32_t i = 0U; i + 1U < line->count; ++i) {
        const CpGeomSide side = {line->stops[i].at, line->stops[i + 1U].at};
        length += cp_geom_span(side) * NM;
    }
    return length;
}

/* The place at a distance from the start of the line. */
static CpLoopPlace place_at(const CpMeasureLoop *loop, const Line *line, double along)
{
    CpLoopPlace place = {.layer = line->stops[0].layer, .along = {1.0, 0.0}};
    double rest = along;
    for (uint32_t i = 0U; i + 1U < line->count; ++i) {
        const CpGeomSide side = {line->stops[i].at, line->stops[i + 1U].at};
        const double length = cp_geom_span(side) * NM;
        if (length <= 0.0) {
            continue;
        }
        const double part = fmin(1.0, rest / length);
        place.along[0] = ((double)side.to.x - (double)side.from.x) * NM / length;
        place.along[1] = ((double)side.to.y - (double)side.from.y) * NM / length;
        place.at[0] = ((double)side.from.x - (double)loop->origin.x) * NM
            + part * length * place.along[0];
        place.at[1] = ((double)side.from.y - (double)loop->origin.y) * NM
            + part * length * place.along[1];
        if (rest <= length) {
            break;
        }
        rest -= length;
    }
    return place;
}

/* Limit the widths of the places from first so that they grow by the distance on each side, from
 * both ends. The first place stands for half of a step. */
static void limit_widths(const CpLoopWay *way, uint32_t first, double *widths)
{
    const uint32_t count = way->place_count - first;
    const double more = 4.0 * way->places[first].step;
    for (uint32_t i = 1U; i < count; ++i) {
        widths[i] = fmin(widths[i], widths[i - 1U] + more);
    }
    for (uint32_t i = count - 1U; i > 0U; --i) {
        widths[i - 1U] = fmin(widths[i - 1U], widths[i] + more);
    }
}

/* Add a flat piece. Make the last piece longer if both are one straight piece. */
static bool add_piece(CpLoopWay *way, const CpLoopPiece *piece, bool more)
{
    CpLoopPiece *last = way->count > 0U && more ? &way->pieces[way->count - 1U] : NULL;
    if (last != NULL && fabs(last->width - piece->width) <= 0.02 * piece->width) {
        const double x = last->to[0] - last->from[0];
        const double y = last->to[1] - last->from[1];
        const double turn = x * (piece->to[1] - piece->from[1])
            - y * (piece->to[0] - piece->from[0]);
        if (fabs(turn) <= 0.01 * hypot(x, y)
                              * hypot(piece->to[0] - piece->from[0],
                                      piece->to[1] - piece->from[1])) {
            last->to[0] = piece->to[0];
            last->to[1] = piece->to[1];
            return true;
        }
    }
    if (way->count >= (uint32_t)CP_LOOP_PIECES) {
        return false;
    }
    way->pieces[way->count] = *piece;
    way->count++;
    return true;
}

/* The middle of the current at a place: as near to the way as the free copper permits. */
static void middle_of(const CpLoopPlace *place, double width, double middle[2])
{
    const double most = place->left - width / 2.0;
    const double least = width / 2.0 - place->right;
    const double shift = most < least ? (most + least) / 2.0 : fmax(least, fmin(most, 0.0));
    middle[0] = place->at[0] - shift * place->along[1];
    middle[1] = place->at[1] + shift * place->along[0];
}

/* Add the pieces between the places from first to the last one. */
static bool add_pieces(CpLoopWay *way, uint32_t first, const double *widths)
{
    CpLoopPiece piece = {.first = way->places[first].layer, .last = way->places[first].layer};
    middle_of(&way->places[first], 0.0, piece.from);
    for (uint32_t i = first + 1U; i < way->place_count; ++i) {
        const double width = i + 1U < way->place_count ? widths[i - first] : 0.0;
        middle_of(&way->places[i], width, piece.to);
        piece.width = sqrt(widths[i - first - 1U] * widths[i - first]);
        if (hypot(piece.to[0] - piece.from[0], piece.to[1] - piece.from[1]) > LEAST
            && !add_piece(way, &piece, (bool)(i > first + 1U))) {
            return false;
        }
        piece.from[0] = piece.to[0];
        piece.from[1] = piece.to[1];
    }
    return true;
}

/* A long line has a larger step, and the places can then miss its corners. */
static bool is_followed(const CpLoopWay *way, uint32_t first, double length)
{
    double sum = 0.0;
    for (uint32_t i = first + 1U; i < way->place_count; ++i) {
        sum += hypot(way->places[i].at[0] - way->places[i - 1U].at[0],
                     way->places[i].at[1] - way->places[i - 1U].at[1]);
    }
    return (bool)(2.0 * way->places[first].step <= (double)PLACE_STEP * NM * 1.001
                  || sum >= 0.95 * length);
}

/* Add a line on one layer. */
static bool add_line(CpMeasure *m, CpLoopWay *way, const Line *line)
{
    double widths[CP_LOOP_PLACES] = {0.0};
    const double length = line_length(line);
    const uint32_t first = way->place_count;
    const uint32_t free = (uint32_t)CP_LOOP_PLACES - first;
    const CpGeomMesh *mesh =
        cp_measure_loop_mesh(cp_measure_loop_net(m, way->side), line->stops[0].layer);
    if (length <= LEAST) {
        return true;
    }
    if (mesh == NULL || free < 4U) {
        return false;
    }
    const double count = ceil(length / ((double)PLACE_STEP * NM)) + 1.0;
    const uint32_t most = free / 2U;
    const uint32_t places = (uint32_t)fmin(count, (double)most);
    const double step = length / (double)(places - 1U);
    for (uint32_t i = 0U; i < places; ++i) {
        CpLoopPlace *place = &way->places[first + i];
        Across across;
        *place = place_at(&m->loop, line, step * (double)i);
        if (!read_across(m, mesh, place, &across)) {
            return false;
        }
        place->left = across.left;
        place->right = across.right;
        place->all = (bool)(line->all && across.same);
        place->step = i == 0U || i + 1U == places ? step / 2.0 : step;
        widths[i] = fmax(LEAST, across.left + across.right);
    }
    widths[0] = fmin(widths[0], line->widths[0]);
    widths[places - 1U] = fmin(widths[places - 1U], line->widths[1]);
    way->place_count += places;
    if (!is_followed(way, first, length)) {
        return false;
    }
    limit_widths(way, first, widths);
    return add_pieces(way, first, widths);
}

/* ---- Vias ------------------------------------------------------------------------------------ */

/* The hole that connects the two layers at a position. */
static const CpGeomLink *link_at(const CpGeomNet *net, const CpGeomStop *from, uint32_t to)
{
    const uint32_t layers = (1U << from->layer) | (1U << to);
    const CpGeomLink *best = NULL;
    for (uint32_t i = 0U; i < net->link_count; ++i) {
        const CpGeomLink *link = &net->links[i];
        if (link->at.x == from->at.x && link->at.y == from->at.y
            && (link->layers & layers) == layers && (best == NULL || link->width > best->width)) {
            best = link;
        }
    }
    return best;
}

bool cp_measure_loop_via(const CpMeasureLoop *loop, CpLoopWay *way, const CpGeomStop *from,
                         uint32_t to, double radius)
{
    const double x = ((double)from->at.x - (double)loop->origin.x) * NM;
    const double y = ((double)from->at.y - (double)loop->origin.y) * NM;
    const CpLoopPiece piece = {{x, y}, {x, y}, 0.0, radius, from->layer, to, {0.0, 0.0}};
    if (way->count >= (uint32_t)CP_LOOP_PIECES) {
        return false;
    }
    if (from->layer != to) {
        way->pieces[way->count] = piece;
        way->count++;
    }
    return true;
}

/* The radius of a hole in mm. The width of a link is the circumference of its hole. */
double cp_measure_loop_radius(const CpGeomLink *link)
{
    return link != NULL ? fmax(0.05, (double)link->width * NM / 6.283185307179586) : 0.15;
}

/* ---- Other ways ------------------------------------------------------------------------------ */

bool cp_measure_loop_one_link(const CpMeasureLoop *loop, const CpGeomNet *net,
                              const CpGeomStop *stop)
{
    const CpGeomMesh *mesh = &net->layers[stop->layer];
    int32_t own = 0;
    uint32_t count = 0U;
    if (cp_geom_part_at(mesh, stop->at, &own) != CP_GEOM_OK || own <= 0) {
        return false;
    }
    for (uint32_t i = 0U; count < 2U && i < net->link_count; ++i) {
        const int32_t triangle = net->state[i * net->layer_count + stop->layer].triangle;
        count += (net->links[i].layers & (1U << stop->layer)) != 0U && triangle >= 0
            && mesh->triangles[triangle].part == own ? 1U : 0U;
    }
    return (bool)(count < 2U && !(loop->cut && cp_measure_leaves_area(mesh, own, &loop->area)));
}

/* ---- A way ---------------------------------------------------------------------------------- */

bool cp_measure_loop_add(CpMeasure *m, CpLoopWay *way, const CpMeasureLoopEnds *ends,
                         uint32_t stop_count)
{
    const CpGeomNet *net = cp_measure_loop_net(m, way->side);
    uint32_t first = 0U;
    double width = ends->widths[0];
    for (uint32_t i = 1U; net != NULL && i <= stop_count; ++i) {
        const bool last = (bool)(i == stop_count);
        const CpGeomStop *start = &m->stops[first];
        const CpGeomStop *end = &m->stops[i - 1U];
        if (!last && m->stops[i].layer == start->layer) {
            continue;
        }
        const double radius =
            cp_measure_loop_radius(last ? NULL : link_at(net, end, m->stops[i].layer));
        /* At a pad, the current has no other way if the copper has no second via. */
        const bool pad = (bool)((first == 0U && ends->pads[0]) || (last && ends->pads[1]));
        const Line line = {start, i - first, {width, last ? ends->widths[1] : 2.0 * radius},
                           (bool)(pad && cp_measure_loop_one_link(&m->loop, net, start))};
        if (!add_line(m, way, &line)
            || (!last && !cp_measure_loop_via(&m->loop, way, end, m->stops[i].layer, radius))) {
            return false;
        }
        width = 2.0 * radius;
        first = i;
    }
    return (bool)(net != NULL);
}

bool cp_measure_loop_part(const CpMeasureLoop *loop, CpLoopWay *way, const CpGeomStop ends[2],
                          double width)
{
    const Line line = {ends, 2U, {width, width}, true};
    const double length = line_length(&line);
    const uint32_t free = (uint32_t)CP_LOOP_PLACES - way->place_count;
    const double count = ceil(length / ((double)PLACE_STEP * NM));
    if (length <= LEAST) {
        return true;
    }
    if (free < 2U || way->count >= (uint32_t)CP_LOOP_PIECES) {
        return false;
    }
    const uint32_t most = free / 2U;
    const uint32_t places = (uint32_t)fmin(count, (double)most);
    const double step = length / (double)places;
    CpLoopPiece piece = {.width = width, .first = ends[0].layer, .last = ends[0].layer};
    for (uint32_t i = 0U; i < places; ++i) {
        CpLoopPlace *place = &way->places[way->place_count];
        *place = place_at(loop, &line, step * ((double)i + 0.5));
        place->left = width / 2.0;
        place->right = width / 2.0;
        place->all = true;
        place->step = step;
        way->place_count++;
    }
    middle_of(&way->places[way->place_count - places], 0.0, piece.from);
    middle_of(&way->places[way->place_count - 1U], 0.0, piece.to);
    for (int i = 0; i < 2; ++i) {
        const double half = step / 2.0 * way->places[way->place_count - 1U].along[i];
        piece.from[i] -= half;
        piece.to[i] += half;
    }
    way->pieces[way->count] = piece;
    way->count++;
    return true;
}
