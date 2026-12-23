#include "measure_stretch.h"
#include <math.h>

static const double PI = 3.14159265358979323846;
/* The sine of 1 degree. Two lines with a smaller angle are parallel. */
static const double PARALLEL = 0.017452406437283512;
/* An arc with a smaller angle, 1 degree, is a straight line. */
static const double FLAT = 0.017453292519943295;
/* A shorter part is only an effect of the rounding of the points. */
static const double SHORTEST = 10.0;

/* ---- One piece ------------------------------------------------------------------------- */

static double cross(CpMeasurePosition one, CpMeasurePosition two)
{
    return one.x * two.y - one.y * two.x;
}

static double dot(CpMeasurePosition one, CpMeasurePosition two)
{
    return one.x * two.x + one.y * two.y;
}

static CpMeasurePosition minus(CpMeasurePosition from, CpMeasurePosition what)
{
    const CpMeasurePosition result = {from.x - what.x, from.y - what.y};
    return result;
}

static CpMeasurePosition spot_of(CpBoardPoint point)
{
    const CpMeasurePosition spot = {(double)point.x, (double)point.y};
    return spot;
}

double cp_measure_position_distance(CpMeasurePosition one, CpMeasurePosition two)
{
    return hypot(one.x - two.x, one.y - two.y);
}

CpBoardPoint cp_measure_position_point(CpMeasurePosition spot)
{
    const double limit = (double)INT32_MAX;
    const CpBoardPoint point = {(int32_t)fmax(-limit, fmin(limit, floor(spot.x + 0.5))),
                                (int32_t)fmax(-limit, fmin(limit, floor(spot.y + 0.5)))};
    return point;
}

/* The angle from 0 to a full circle. */
static double positive(double angle)
{
    const double rest = fmod(angle, 2.0 * PI);
    return rest < 0.0 ? rest + 2.0 * PI : rest;
}

/* Find the circle through the three points of the arc. A flat arc is false. */
static bool find_circle(const CpBoardSegment *track, CpMeasureStretch *piece)
{
    const CpMeasurePosition start = spot_of(track->start);
    const CpMeasurePosition mid = minus(spot_of(track->mid), start);
    const CpMeasurePosition end = minus(spot_of(track->end), start);
    const double turn = 2.0 * cross(mid, end);
    CpMeasurePosition center = {start.x + mid.x / 2.0, start.y + mid.y / 2.0};
    if (track->start.x != track->end.x || track->start.y != track->end.y) {
        if (fabs(turn) < 1.0) {
            return false;
        }
        center.x = start.x + (end.y * dot(mid, mid) - mid.y * dot(end, end)) / turn;
        center.y = start.y + (mid.x * dot(end, end) - end.x * dot(mid, mid)) / turn;
    }
    const bool grows = (bool)(turn >= 0.0);
    piece->ends[0] = grows ? track->start : track->end;
    piece->ends[1] = grows ? track->end : track->start;
    const CpMeasurePosition first = minus(spot_of(piece->ends[0]), center);
    const CpMeasurePosition last = minus(spot_of(piece->ends[1]), center);
    const double sweep = positive(atan2(last.y, last.x) - atan2(first.y, first.x));
    piece->base = center;
    piece->radius = hypot(first.x, first.y);
    piece->from = atan2(first.y, first.x);
    piece->length = (sweep > 0.0 ? sweep : 2.0 * PI) * piece->radius;
    return (bool)(sweep <= 0.0 || sweep >= FLAT);
}

CpMeasureStretch cp_measure_stretch(const CpBoardIndex *index, CpBoardRef track)
{
    const CpBoardSegment *record = &index->tracks[track.index];
    CpMeasureStretch piece = {.ref = track, .layer = record->layer, .width = record->width,
                            .arc = false};
    if (record->arc && find_circle(record, &piece)) {
        piece.arc = true;
        return piece;
    }
    piece.ends[0] = record->start;
    piece.ends[1] = record->end;
    piece.base = spot_of(record->start);
    piece.radius = 0.0;
    piece.from = 0.0;
    piece.length = cp_measure_position_distance(piece.base, spot_of(record->end));
    if (piece.length > 0.0) {
        const CpMeasurePosition whole = minus(spot_of(record->end), piece.base);
        piece.along.x = whole.x / piece.length;
        piece.along.y = whole.y / piece.length;
    }
    return piece;
}

CpMeasurePosition cp_measure_stretch_at(const CpMeasureStretch *piece, double position)
{
    CpMeasurePosition spot = piece->base;
    if (piece->arc) {
        const double angle = piece->from + position / piece->radius;
        spot.x += piece->radius * cos(angle);
        spot.y += piece->radius * sin(angle);
    } else {
        spot.x += position * piece->along.x;
        spot.y += position * piece->along.y;
    }
    return spot;
}

double cp_measure_stretch_nearest(const CpMeasureStretch *piece, CpMeasurePosition point)
{
    const CpMeasurePosition apart = minus(point, piece->base);
    if (!piece->arc) {
        return fmax(0.0, fmin(piece->length, dot(apart, piece->along)));
    }
    /* Outside the angle of the arc, one of its ends is the nearest place. */
    const double angle = positive(atan2(apart.y, apart.x) - piece->from);
    const double sweep = piece->length / piece->radius;
    const double most = (sweep + 2.0 * PI) / 2.0;
    return angle <= sweep ? angle * piece->radius : (angle < most ? piece->length : 0.0);
}

void cp_measure_stretch_cut(CpMeasureStretch *piece, const double part[2])
{
    const CpMeasurePosition first = cp_measure_stretch_at(piece, part[0]);
    const CpMeasurePosition last = cp_measure_stretch_at(piece, part[1]);
    piece->ends[0] = cp_measure_position_point(first);
    piece->ends[1] = cp_measure_position_point(last);
    if (piece->arc) {
        piece->from += part[0] / piece->radius;
    } else {
        piece->base = first;
    }
    piece->length = part[1] - part[0];
}

CpGeomShape cp_measure_stretch_shape(const CpMeasureStretch *piece, CpBoardPoint *points)
{
    CpGeomShape shape = {points, 2U, piece->width / 2, false};
    points[0] = piece->ends[0];
    points[1] = piece->ends[1];
    if (piece->arc) {
        /* The line between two points of a circle is at most this far from the circle. */
        const double part = (double)CP_GEOM_ROUND_ERROR_NM / fmax(piece->radius, 2000.0);
        const double step = 2.0 * acos(1.0 - fmin(part, 0.5));
        const double sides = ceil(piece->length / piece->radius / step);
        const int32_t count = (int32_t)fmin(sides, (double)CP_MEASURE_STRETCH_POINTS - 1.0);
        for (int32_t i = 1; i < count; ++i) {
            points[i] = cp_measure_position_point(
                cp_measure_stretch_at(piece, piece->length * (double)i / (double)count));
        }
        points[count > 1 ? count : 1] = piece->ends[1];
        shape.count = (uint32_t)(count > 1 ? count : 1) + 1U;
    }
    return shape;
}

/* ---- Two pieces beside each other --------------------------------------------------------- */

bool cp_measure_stretch_parallel(const CpMeasureStretch *piece, const CpMeasureStretch *other)
{
    return (bool)(!piece->arc && !other->arc && piece->length > 0.0 && other->length > 0.0
                  && fabs(cross(piece->along, other->along)) <= PARALLEL);
}

static bool straight_face(const CpMeasureStretch *piece, const CpMeasureStretch *other,
                          CpMeasureFace *face)
{
    const double same = dot(piece->along, other->along);
    const double turn = cross(piece->along, other->along);
    if (!cp_measure_stretch_parallel(piece, other)) {
        return false;
    }
    const CpMeasurePosition apart = minus(other->base, piece->base);
    const double start = dot(piece->along, apart);
    const double end = start + other->length * same;
    face->at[0] = fmax(0.0, fmin(start, end));
    face->at[1] = fmin(piece->length, fmax(start, end));
    for (int i = 0; i < 2; ++i) {
        face->other[i] = (face->at[i] - start) / same;
        /* At a right angle to the other piece. */
        face->side[i] = (cross(piece->along, apart) + face->other[i] * turn) * fabs(same);
    }
    face->error = 0.0;
    return (bool)(face->at[1] - face->at[0] >= SHORTEST);
}

/* The distance from the middle of the first circle to the second circle in one direction. Return
 * false if the second circle has another direction there. */
static bool circle_at(const CpMeasureStretch *other, CpMeasurePosition apart, double angle,
                      double *out)
{
    const CpMeasurePosition ray = {cos(angle), sin(angle)};
    const double across = cross(ray, apart);
    *out = dot(ray, apart) + sqrt(fmax(0.0, other->radius * other->radius - across * across));
    return (bool)(fabs(across) <= PARALLEL * other->radius);
}

/* The angles of the other arc around the middle of the first one: from the start of the piece
 * to the start of the other arc, and the angle of the other arc. */
static void see_arc(const CpMeasureStretch *piece, const CpMeasureStretch *other, double seen[2])
{
    const CpMeasurePosition first = minus(spot_of(other->ends[0]), piece->base);
    const CpMeasurePosition last = minus(spot_of(other->ends[1]), piece->base);
    const double from = atan2(first.y, first.x);
    const double turn = positive(atan2(last.y, last.x) - from);
    seen[0] = positive(from - piece->from);
    seen[1] = other->length > PI * other->radius && turn < FLAT ? turn + 2.0 * PI : turn;
}

/* Two arcs around almost the same middle. If two parts of them are opposite to each other, only
 * the longer part counts. */
static bool arc_face(const CpMeasureStretch *piece, const CpMeasureStretch *other,
                     CpMeasureFace *face)
{
    const CpMeasurePosition apart = minus(other->base, piece->base);
    const double away = hypot(apart.x, apart.y);
    double seen[2] = {0.0, 0.0};
    double best = 0.0;
    double from = 0.0;
    double offset = 0.0;
    see_arc(piece, other, seen);
    for (int i = -1; i <= 0; ++i) {
        const double first = seen[0] + 2.0 * PI * (double)i;
        const double low = fmax(0.0, first);
        const double length = fmin(piece->length / piece->radius, first + seen[1]) - low;
        if (length > best) {
            best = length;
            from = low;
            offset = first;
        }
    }
    bool good = (bool)(best * piece->radius >= SHORTEST
                       && away < fmin(piece->radius, other->radius) / 2.0);
    for (int i = 0; good && i < 2; ++i) {
        const double angle = from + (i == 0 ? 0.0 : best);
        good = circle_at(other, apart, piece->from + angle, &face->side[i]);
        face->at[i] = angle * piece->radius;
        face->other[i] = (angle - offset) / seen[1] * other->length;
        face->side[i] -= piece->radius;
    }
    /* The distance is a part of a cosine with this height. */
    face->error = away * best * best / 8.0 + away * away / piece->radius;
    return good;
}

bool cp_measure_stretch_face(const CpMeasureStretch *piece, const CpMeasureStretch *other,
                           CpMeasureFace *face)
{
    if (piece->arc != other->arc || piece->layer != other->layer) {
        return false;
    }
    return piece->arc ? arc_face(piece, other, face) : straight_face(piece, other, face);
}
