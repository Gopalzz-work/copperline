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
    CpMeasureStretch piece = {.ref = track, .net = record->net, .layer = record->layer,
                              .width = record->width, .arc = false};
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

CpMeasurePosition cp_measure_stretch_sees(const CpMeasureStretch *piece, CpMeasurePosition point)
{
    const CpMeasurePosition by = minus(point, piece->base);
    CpMeasurePosition result = {dot(piece->along, by), cross(piece->along, by)};
    if (piece->arc) {
        const double after = positive(atan2(by.y, by.x) - piece->from);
        const double most = piece->length / piece->radius / 2.0 + PI;
        result.x = piece->radius * (after > most ? after - 2.0 * PI : after);
        result.y = hypot(by.x, by.y) - piece->radius;
    }
    return result;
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

/* Two arcs around almost the same middle. As in KiCad, the middles can be apart by less than the
 * width. If two parts of the arcs are opposite to each other, only the longer part counts. */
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
    const bool near = away < (double)(piece->width > other->width ? piece->width : other->width);
    for (int i = 0; good && i < 2; ++i) {
        const double angle = from + (i == 0 ? 0.0 : best);
        good = (bool)(circle_at(other, apart, piece->from + angle, &face->side[i]) || near);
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

/* ---- Two arcs as in KiCad ------------------------------------------------------------------- */

/* The numbers here must be those of KiCad 10.0.9, also in their rounding, because one nanometre
 * decides if two arcs are coupled. See CalcArcCenter, SHAPE_ARC and the test of coupled pairs in
 * its source. Angles are in degrees, and a positive one turns from x to y. */

static const double DEGREE = 3.14159265358979323846 / 180.0;
static const double HALF_ROOT = 0.70710678118654752440;
static const double SMALLEST = 2.2204460492503131e-16;

typedef struct {
    CpMeasurePosition start;
    CpMeasurePosition mid;
    CpMeasurePosition end;
} ArcPoints;

/* A number, and how much the rounding of the points can change it. */
typedef struct {
    double value;
    double error;
} Estimate;

static bool is_zero(double value)
{
    return (bool)(fabs(value) <= 0.0);
}

static bool is_same(CpMeasurePosition one, CpMeasurePosition two)
{
    return (bool)(is_zero(one.x - two.x) && is_zero(one.y - two.y));
}

static double whole(double value)
{
    return trunc(value < 0.0 ? value - 0.5 : value + 0.5);
}

static CpMeasurePosition whole_point(CpMeasurePosition point)
{
    const CpMeasurePosition result = {whole(point.x), whole(point.y)};
    return result;
}

static CpMeasurePosition halfway(CpMeasurePosition one, CpMeasurePosition two)
{
    const CpMeasurePosition result = {(one.x + two.x) / 2.0, (one.y + two.y) / 2.0};
    return result;
}

static double divided(double value, double by)
{
    return is_zero(by) ? HUGE_VAL : value / by;
}

/* The slope of a line. Without a change of x, the small number is the change. */
static Estimate slope_of(CpMeasurePosition by, double small)
{
    const double x = is_zero(by.x) ? small : by.x;
    const double slope = by.y / x;
    const Estimate result = {slope, slope * hypot(divided(0.5, by.y), 0.5 / x)};
    return result;
}

/* The relative error of a slope, and of the sum of two rounded numbers, as a square. */
static double slope_part(Estimate slope)
{
    const double part = slope.error / slope.value;
    return part * part;
}

static double sum_part(double sum)
{
    const double part = divided(HALF_ROOT, sum);
    return part * part;
}

/* The point where the lines at a right angle to the two slopes meet. */
static void meet(const ArcPoints *arc, Estimate one, Estimate two, Estimate at[2])
{
    const double rise = arc->start.y - arc->end.y;
    const double first = arc->start.x + arc->mid.x;
    const double last = arc->mid.x + arc->end.x;
    const double terms[3] = {one.value * two.value * rise, two.value * first, one.value * last};
    const double errors[3] = {
        terms[0] * sqrt(slope_part(one) + slope_part(two) + sum_part(rise)),
        terms[1] * sqrt(slope_part(two) + sum_part(first)),
        terms[2] * sqrt(slope_part(one) + sum_part(last))};
    const double across = terms[0] + terms[1] - terms[2];
    const double across_error = sqrt(errors[0] * errors[0] + errors[1] * errors[1]
                                     + errors[2] * errors[2]);
    const double turn = 2.0 * (two.value - one.value);
    const double turn_error = 2.0 * sqrt(two.error * two.error + one.error * one.error);
    const double parts[2] = {divided(across_error, across), divided(turn_error, turn)};
    at[0].value = divided(across, turn);
    at[0].error = at[0].value * sqrt(parts[0] * parts[0] + parts[1] * parts[1]);
    const double up = first / 2.0 - at[0].value;
    const double up_part = divided(sqrt(1.0 / 8.0 + at[0].error * at[0].error), up);
    const double term = up / one.value;
    const double term_error = term * sqrt(up_part * up_part + slope_part(one));
    at[1].value = term + (arc->start.y + arc->mid.y) / 2.0;
    at[1].error = sqrt(term_error * term_error + 1.0 / 8.0);
}

/* A multiple of 100 nm or 10 nm is better, if it is inside the error. */
static CpMeasurePosition round_middle(const Estimate at[2])
{
    static const double steps[2] = {100.0, 10.0};
    for (uint32_t i = 0U; i < 2U; ++i) {
        const double step = steps[i];
        const CpMeasurePosition round = {floor((at[0].value + step / 2.0) / step) * step,
                                         floor((at[1].value + step / 2.0) / step) * step};
        if (fabs(round.x - at[0].value) < at[0].error
            && fabs(round.y - at[1].value) < at[1].error) {
            return round;
        }
    }
    const double most = (double)INT32_MAX - 100.0;
    const CpMeasurePosition middle = {fmax(-most, fmin(most, at[0].value)),
                                      fmax(-most, fmin(most, at[1].value))};
    return whole_point(middle);
}

static CpMeasurePosition middle_of(const ArcPoints *arc)
{
    const CpMeasurePosition first = minus(arc->mid, arc->start);
    const CpMeasurePosition last = minus(arc->end, arc->mid);
    if ((is_zero(first.x) && is_zero(last.y)) || (is_zero(first.y) && is_zero(last.x))) {
        return whole_point(halfway(arc->start, arc->end));
    }
    Estimate one = slope_of(first, SMALLEST);
    Estimate two = slope_of(last, -SMALLEST);
    Estimate at[2];
    if (is_zero(one.value - two.value)) {
        if (is_same(arc->start, arc->end)) {
            return whole_point(halfway(arc->start, arc->mid));
        }
        one.value += SMALLEST;
        two.value -= SMALLEST;
    }
    one.value = is_zero(one.value) ? 1e-10 : one.value;
    two.value = is_zero(two.value) ? 1e-10 : two.value;
    meet(arc, one, two, at);
    return round_middle(at);
}

/* From 0 to less than 360 degrees. */
static double normal(double angle)
{
    double result = angle;
    for (int i = 0; i < 3 && result < 0.0; ++i) {
        result += 360.0;
    }
    for (int i = 0; i < 3 && result >= 360.0; ++i) {
        result -= 360.0;
    }
    return result;
}

/* The direction from the middle to a point. A multiple of 45 degrees is exact. */
static double direction(CpMeasurePosition middle, CpMeasurePosition point)
{
    const CpMeasurePosition by = minus(point, middle);
    const double angle = atan2(by.y, by.x) / DEGREE;
    return is_zero(by.x) || is_zero(by.y) || is_zero(fabs(by.x) - fabs(by.y))
        ? 45.0 * whole(angle / 45.0) : angle;
}

/* The cosine and the sine. */
static CpMeasurePosition ray_of(double angle)
{
    static const double exact[8] = {0.0, 0.70710678118654752440, 1.0, 0.70710678118654752440,
                                    0.0, -0.70710678118654752440, -1.0,
                                    -0.70710678118654752440};
    const double steps = normal(angle) / 45.0;
    CpMeasurePosition ray = {cos(angle * DEGREE), sin(angle * DEGREE)};
    if (is_zero(steps - floor(steps))) {
        const uint32_t step = (uint32_t)steps;
        ray.x = exact[(step + 2U) % 8U];
        ray.y = exact[step % 8U];
    }
    return ray;
}

/* Turn a point around the middle, against the direction of the angles. */
static CpMeasurePosition turned(CpMeasurePosition point, CpMeasurePosition middle, double angle)
{
    const CpMeasurePosition ray = ray_of(normal(angle));
    const CpMeasurePosition by = minus(point, middle);
    const CpMeasurePosition result = {by.y * ray.y + by.x * ray.x + middle.x,
                                      by.y * ray.x - by.x * ray.y + middle.y};
    return whole_point(result);
}

static bool goes_up(const ArcPoints *arc)
{
    return (bool)(cross(minus(arc->end, arc->start), minus(arc->mid, arc->start)) < 0.0);
}

static ArcPoints points_of(const CpBoardSegment *track)
{
    const ArcPoints arc = {spot_of(track->start), spot_of(track->mid), spot_of(track->end)};
    return arc;
}

/* The same arc with growing angles. */
static ArcPoints upward(const ArcPoints *arc)
{
    const ArcPoints back = {arc->end, arc->mid, arc->start};
    return goes_up(arc) ? *arc : back;
}

static double arc_length(const ArcPoints *arc)
{
    const CpMeasurePosition middle = middle_of(arc);
    const double radius = cp_measure_position_distance(middle, arc->start);
    const double turn = direction(middle, arc->end) - direction(middle, arc->start);
    if (is_same(arc->start, arc->end)) {
        return radius * 360.0 * DEGREE;
    }
    return radius * normal(goes_up(arc) ? turn : -turn) * DEGREE;
}

double cp_measure_arc_length(const CpBoardSegment *track)
{
    const ArcPoints arc = points_of(track);
    return arc_length(&arc);
}

/* The part of an arc between two angles. */
static double part_length(const ArcPoints *arc, const double angles[2])
{
    const CpMeasurePosition middle = middle_of(arc);
    const double radius = cp_measure_position_distance(middle, arc->start);
    const bool up = goes_up(arc);
    const CpMeasurePosition ray = ray_of(angles[up ? 0 : 1]);
    const CpMeasurePosition start = {middle.x + whole(radius * ray.x),
                                     middle.y + whole(radius * ray.y)};
    const double turn = up ? angles[1] - angles[0] : angles[0] - angles[1];
    const ArcPoints part = {start, turned(start, middle, -turn / 2.0),
                            turned(start, middle, -turn)};
    return arc_length(&part);
}

double cp_measure_arcs_coupled(const CpBoardSegment *one, const CpBoardSegment *two)
{
    static const double least = 0.001;
    const ArcPoints arcs[2] = {points_of(one), points_of(two)};
    const CpMeasurePosition middles[2] = {middle_of(&arcs[0]), middle_of(&arcs[1])};
    const double radius[2] = {cp_measure_position_distance(middles[0], arcs[0].start),
                              cp_measure_position_distance(middles[1], arcs[1].start)};
    const double large = fmax(radius[0], radius[1]);
    const double away = cp_measure_position_distance(middles[0], middles[1]);
    if (away >= (double)one->width || away > large * 0.5
        || fabs(radius[0] - radius[1]) > large * 0.5) {
        return 0.0;
    }
    ArcPoints up[2] = {upward(&arcs[0]), upward(&arcs[1])};
    const double from = normal(direction(middle_of(&up[0]), up[0].start));
    double ends[2][2];
    for (uint32_t i = 0U; i < 2U; ++i) {
        up[i].start = turned(up[i].start, middles[i], from);
        up[i].mid = turned(up[i].mid, middles[i], from);
        up[i].end = turned(up[i].end, middles[i], from);
        const CpMeasurePosition middle = middle_of(&up[i]);
        ends[i][0] = i == 0U ? 0.0 : normal(direction(middle, up[i].start));
        ends[i][1] = normal(direction(middle, up[i].end));
    }
    const double low = ends[1][0];
    const double high = fmin(ends[0][1], ends[1][1]);
    const double angles[2] = {normal(low + from), normal(low + from) + high - low};
    return high - low <= least ? 0.0 : part_length(&arcs[1], angles);
}

/* ---- Tracks in wider tracks ----------------------------------------------------------------- */

/* The part of the line that is farthest from the other track is one of its ends. */
static bool is_covered(const CpBoardSegment *track, const CpBoardSegment *other)
{
    const CpBoardPoint line[2] = {other->start, other->end};
    const CpBoardPoint ends[2] = {track->start, track->end};
    const CpGeomShape wide = {line, 2U, 0, false};
    bool inside = true;
    for (uint32_t i = 0U; inside && i < 2U; ++i) {
        const CpGeomShape point = {&ends[i], 1U, 0, false};
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        inside = (bool)(cp_geom_distance(&point, &wide, &gap) == CP_GEOM_OK
                        && 2 * gap.distance <= (int64_t)other->width - (int64_t)track->width);
    }
    return inside;
}

bool cp_measure_is_hidden(const CpBoardIndex *index, CpBoardRef ref)
{
    const CpBoardLayerSet all = {{UINT64_MAX, UINT64_MAX}};
    if (ref.kind != CP_BOARD_KIND_TRACK || index->tracks[ref.index].arc) {
        return false;
    }
    const CpBoardSegment *track = &index->tracks[ref.index];
    const CpBoardSearch search = {all, track->box};
    CpBoardRef next = {CP_BOARD_KIND_NONE, 0U};
    while (cp_board_search_next(index, &search, &next)) {
        const CpBoardSegment *other = next.kind == CP_BOARD_KIND_TRACK ? &index->tracks[next.index] : track;
        if (other->net == track->net && other->layer == track->layer && !other->arc
            && other->width > track->width && other->mask_open == track->mask_open
            && is_covered(track, other)) {
            return true;
        }
    }
    return false;
}
