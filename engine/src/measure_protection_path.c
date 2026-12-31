#include "measure_protection.h"
#include <math.h>
#include "geom_math.h"

/* The path of a signal along the copper, and the middle line of its traces. */

static CpBoardRef pad_ref(uint32_t pad)
{
    const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
    return ref;
}

/* ---- A path -------------------------------------------------------------------------- */

/* The shape touches the copper of the pad on this layer. */
static bool touches(CpMeasure *m, const CpGeomShape *shape, CpBoardLayer layer, uint32_t pad)
{
    if (!cp_board_layer_has(m->index->pads[pad].layers, layer)) {
        return false;
    }
    cp_geom_shapes_clear(&m->others);
    bool found = false;
    const bool good = cp_measure_shapes(m, pad_ref(pad), layer, &m->others);
    for (uint32_t i = 0U; good && i < m->others.shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        found = (bool)(found || (cp_geom_distance(shape, &m->others.shapes[i], &gap) == CP_GEOM_OK
                                 && gap.distance == 0));
    }
    return found;
}

bool cp_protect_goes_over(CpMeasure *m, const CpProtectPath *path, uint32_t pad)
{
    for (uint32_t i = 0U; i < path->count; ++i) {
        const CpGeomStop next = path->stops[i + 1U < path->count ? i + 1U : i];
        const CpBoardPoint points[2] = {path->stops[i].at, next.at};
        const CpGeomShape line = {points, 2U, 0, false};
        if (next.layer == path->stops[i].layer
            && touches(m, &line, (CpBoardLayer)next.layer, pad)) {
            return true;
        }
    }
    return false;
}

static double step_length(const CpProtectPath *path, uint32_t i)
{
    const CpGeomStop *stop = &path->stops[i];
    const CpGeomSide side = {stop[0].at, stop[1].at};
    return stop[0].layer == stop[1].layer ? cp_geom_span(side) : 0.0;
}

double cp_protect_path_length(const CpProtectPath *path)
{
    double length = 0.0;
    for (uint32_t i = 0U; i + 1U < path->count; ++i) {
        length += step_length(path, i);
    }
    return length;
}

CpGeomStop cp_protect_path_at(const CpProtectPath *path, double along)
{
    double rest = along;
    for (uint32_t i = 0U; i + 1U < path->count; ++i) {
        const double length = step_length(path, i);
        const CpGeomSide side = {path->stops[i].at, path->stops[i + 1U].at};
        if (rest <= length && length > 0.0) {
            const CpGeomStop stop = {cp_geom_at(side, fmax(rest, 0.0) / length),
                                     path->stops[i].layer};
            return stop;
        }
        rest -= length;
    }
    return path->stops[path->count > 0U ? path->count - 1U : 0U];
}

/* ---- The middle of a path ------------------------------------------------------------ */

/* A way can be anywhere in the width of its traces. So the branch starts at the middle line: a
 * person measures from there too.
 *
 * One straight part of the way can go over many tracks that are one straight trace. So only the
 * two tracks at a stop of the way have an effect on the middle there: the last one before the
 * stop, and the first one after it. At a corner in a pad or in the ring of a via, the way goes
 * from one track to the other without a track. */
enum {
    BESIDE = 100000, /* From a stop to the place where its track is known. */
    SAME = 1000,     /* More than the error of a place on a middle line. */
    CORNER = 4       /* A middle line can go on by this number of half widths. */
};

/* Two lines with a smaller sine of their angle are parallel. */
static const double PARALLEL = 0.01;
/* A track with a smaller cosine of the angle to the path crosses the path. */
static const double ALONG = 0.9;

static uint32_t track_at(const CpMeasure *m, const CpBoardNet *record, uint32_t i)
{
    return m->index->net_items[record->first_item + record->pad_count + i].index;
}

static CpGeomSide middle_of(const CpBoardSegment *segment)
{
    const CpGeomSide middle = {segment->start, segment->end};
    return middle;
}

static double apart(CpBoardPoint one, CpBoardPoint two)
{
    const CpGeomSide side = {one, two};
    return cp_geom_span(side);
}

/* The distance from a point to the middle line of a track. */
static double line_distance(const CpBoardSegment *segment, CpBoardPoint at)
{
    return apart(at, cp_geom_nearest(middle_of(segment), at));
}

/* The track of the way beside a stop, on the straight part that goes from there to next. Where
 * traces cross, the best one has the smallest distance from its middle line to the stop and to
 * the place beside it. */
static uint32_t track_beside(const CpMeasure *m, uint32_t net, CpGeomStop stop, CpGeomStop next)
{
    const CpBoardNet *record = &m->index->nets[net];
    const CpGeomSide part = {stop.at, next.at};
    const double length = cp_geom_span(part);
    uint32_t best = CP_BOARD_NONE;
    double nearest = INFINITY;
    if (stop.layer != next.layer || !(length > 0.0)) {
        return CP_BOARD_NONE;
    }
    const CpBoardPoint beside = cp_geom_at(part, fmin((double)BESIDE / length, 0.5));
    for (uint32_t i = 0U; i < record->track_count; ++i) {
        const uint32_t track = track_at(m, record, i);
        const CpBoardSegment *segment = &m->index->tracks[track];
        if (segment->layer != (CpBoardLayer)stop.layer || segment->arc
            || !cp_measure_box_has(cp_measure_larger_box(segment->box, (int64_t)SAME), beside)) {
            continue;
        }
        const double away = line_distance(segment, beside);
        const double sum = away + line_distance(segment, stop.at);
        if (away <= 0.5 * (double)segment->width + (double)SAME && sum < nearest) {
            nearest = sum;
            best = track;
        }
    }
    return best;
}

/* The point is on the middle line of a track. */
static bool on_middle(const CpMeasure *m, uint32_t net, CpGeomStop at)
{
    const CpBoardNet *record = &m->index->nets[net];
    bool found = false;
    for (uint32_t i = 0U; !found && i < record->track_count; ++i) {
        const CpBoardSegment *segment = &m->index->tracks[track_at(m, record, i)];
        found = (bool)(segment->layer == (CpBoardLayer)at.layer && !segment->arc
                       && cp_measure_box_has(segment->box, at.at)
                       && line_distance(segment, at.at) <= (double)SAME);
    }
    return found;
}

/* A straight line without ends, in a direction with the length 1. */
typedef struct {
    CpBoardPoint start;
    double x;
    double y;
} Line;

static Line line_of(const CpBoardSegment *segment)
{
    const double length = fmax(cp_geom_span(middle_of(segment)), 1.0);
    const Line line = {segment->start,
                       ((double)segment->end.x - (double)segment->start.x) / length,
                       ((double)segment->end.y - (double)segment->start.y) / length};
    return line;
}

/* The point of the line at a distance from its start. */
static CpBoardPoint point_of(const Line *line, double along)
{
    const CpBoardPoint by = {(int32_t)cp_geom_round(line->x * along),
                             (int32_t)cp_geom_round(line->y * along)};
    return cp_measure_moved(line->start, by);
}

/* A track of the way, and the next one after a stop, or the same one again. space is the length
 * of the way without a track between them. */
typedef struct {
    const CpBoardSegment *track;
    const CpBoardSegment *next;
    double space;
} Corner;

/* Where the middle lines of the two tracks cross, or the point of the first line beside the stop
 * if they are parallel. A line goes on over the end of its track, because the next track of the
 * trace can start directly before the corner. */
static CpBoardPoint corner_of(const Corner *corner, CpBoardPoint stop)
{
    const Line line = line_of(corner->track);
    const Line other = line_of(corner->next);
    const double sine = line.x * other.y - line.y * other.x;
    const double foot = ((double)stop.x - (double)line.start.x) * line.x
        + ((double)stop.y - (double)line.start.y) * line.y;
    if (fabs(sine) < PARALLEL) {
        return point_of(&line, foot);
    }
    const double along = (((double)other.start.x - (double)line.start.x) * other.y
                          - ((double)other.start.y - (double)line.start.y) * other.x) / sine;
    const double most = corner->space + 0.5 * (double)CORNER
        * ((double)corner->track->width + (double)corner->next->width);
    return fabs(along - foot) <= most ? point_of(&line, along) : stop;
}

/* The point of the middle line of the first track that is nearest to the other middle line, or to
 * the stop for only one track. */
static CpBoardPoint nearest_point(const Corner *corner, CpBoardPoint stop)
{
    const CpBoardPoint ends[4] = {corner->track->start, corner->track->end, corner->next->start,
                                  corner->next->end};
    const CpGeomShape line = {&ends[0], 2U, 0, false};
    const CpGeomShape other = {&ends[2], 2U, 0, false};
    CpGeomGap gap = {0, stop, stop};
    if (corner->track == corner->next || corner->space > 0.0) {
        return cp_geom_nearest(middle_of(corner->track), stop);
    }
    (void)cp_geom_distance(&line, &other, &gap);
    return gap.from;
}

/* The tracks at stop number i of the way. Return false if there is no track before or after it. */
static bool read_corner(const CpMeasure *m, uint32_t net, uint32_t count, uint32_t i,
                        Corner *corner)
{
    const CpGeomStop *stops = m->stops;
    const uint32_t before = i > 0U ? track_beside(m, net, stops[i], stops[i - 1U])
                                   : CP_BOARD_NONE;
    const uint32_t after = i + 1U < count ? track_beside(m, net, stops[i], stops[i + 1U])
                                          : CP_BOARD_NONE;
    uint32_t next = after;
    if (before == CP_BOARD_NONE && after == CP_BOARD_NONE) {
        return false;
    }
    corner->track = &m->index->tracks[before != CP_BOARD_NONE ? before : after];
    corner->space = 0.0;
    if (after == CP_BOARD_NONE && i + 2U < count && stops[i + 1U].layer == stops[i].layer) {
        next = track_beside(m, net, stops[i + 1U], stops[i + 2U]);
        corner->space = apart(stops[i].at, stops[i + 1U].at);
    } else if (before == CP_BOARD_NONE && i > 1U && stops[i - 1U].layer == stops[i].layer) {
        next = track_beside(m, net, stops[i - 1U], stops[i - 2U]);
        corner->space = apart(stops[i].at, stops[i - 1U].at);
    }
    corner->next = next != CP_BOARD_NONE ? &m->index->tracks[next] : corner->track;
    return true;
}

/* The place on the middle line for stop number i of the way. */
static CpBoardPoint middle_stop(const CpMeasure *m, uint32_t net, uint32_t count, uint32_t i)
{
    CpGeomStop stop = m->stops[i];
    const CpBoardPoint at = stop.at;
    Corner corner;
    if (!read_corner(m, net, count, i, &corner)) {
        return at;
    }
    stop.at = corner_of(&corner, at);
    return on_middle(m, net, stop) ? stop.at : nearest_point(&corner, at);
}

void cp_protect_keep_path(CpMeasure *m, uint32_t net, uint32_t count)
{
    for (uint32_t i = 0U; i < count; ++i) {
        m->kept[i].at = middle_stop(m, net, count, i);
        m->kept[i].layer = m->stops[i].layer;
    }
}

/* A path along an arc is not on its middle line. The start of a branch then has an error of half
 * the width of the arc. At the opening of the branch the path is a little outside the arc. */
int64_t cp_protect_arc_error(CpMeasure *m, uint32_t net, CpGeomStop at)
{
    const CpBoardNet *record = &m->index->nets[net];
    int64_t error = 0;
    for (uint32_t i = 0U; i < record->track_count; ++i) {
        const CpBoardRef ref = m->index->net_items[record->first_item + record->pad_count + i];
        const CpBoardSegment *track = &m->index->tracks[ref.index];
        int64_t depth = -1;
        if (!track->arc || track->layer != (CpBoardLayer)at.layer
            || !cp_measure_box_has(track->box, at.at)) {
            continue;
        }
        cp_geom_shapes_clear(&m->others);
        if (cp_measure_shapes(m, ref, track->layer, &m->others) && m->others.shape_count > 0U
            && cp_geom_depth(&m->others.shapes[0], at.at, &depth) == CP_GEOM_OK
            && depth >= -track->width / 2 && track->width / 2 > error) {
            error = track->width / 2;
        }
    }
    return error;
}

/* The part of a track that goes along a straight part of the path. ends gets its middle line. */
static bool goes_along(const CpBoardSegment *segment, CpGeomSide part, CpBoardPoint ends[2])
{
    ends[0] = cp_geom_nearest(middle_of(segment), part.from);
    ends[1] = cp_geom_nearest(middle_of(segment), part.to);
    const double most = 0.5 * (double)segment->width;
    const double size = apart(ends[0], ends[1]) * cp_geom_span(part);
    const double dot = ((double)ends[1].x - (double)ends[0].x)
            * ((double)part.to.x - (double)part.from.x)
        + ((double)ends[1].y - (double)ends[0].y) * ((double)part.to.y - (double)part.from.y);
    return (bool)(size > 0.0 && dot >= ALONG * size
                  && apart(ends[0], cp_geom_nearest(part, ends[0])) <= most
                  && apart(ends[1], cp_geom_nearest(part, ends[1])) <= most);
}

/* The point that is this far before the end of the line, or its start. */
static CpBoardPoint before_end(CpGeomSide side, double distance)
{
    const double length = cp_geom_span(side);
    return length > distance ? cp_geom_at(side, 1.0 - distance / length) : side.from;
}

/* The pad touches a track of this straight part of the path. With before, the round end of the track does not go farther than
 * the part. */
static bool touches_part(CpMeasure *m, uint32_t net, const CpGeomStop *stop, uint32_t pad, bool before)
{
    const CpBoardNet *record = &m->index->nets[net];
    const CpGeomSide part = {stop[0].at, stop[1].at};
    const CpBoardLayer layer = (CpBoardLayer)stop[0].layer;
    CpBoardPoint ends[2] = {part.from, part.to};
    const CpGeomShape middle = {ends, 2U, 0, false};
    bool found = touches(m, &middle, layer, pad);
    for (uint32_t i = 0U; !found && i < record->track_count; ++i) {
        const CpBoardSegment *segment = &m->index->tracks[track_at(m, record, i)];
        const CpGeomShape line = {ends, 2U, segment->width / 2, false};
        if (segment->layer != layer || segment->arc || !goes_along(segment, part, ends)) {
            continue;
        }
        if (before) {
            const CpGeomSide side = {ends[0], ends[1]};
            ends[1] = before_end(side, 0.5 * (double)segment->width);
        }
        found = touches(m, &line, layer, pad);
    }
    return found;
}

bool cp_protect_touches_trace(CpMeasure *m, uint32_t net, const CpProtectPath *path,
                              uint32_t pad)
{
    bool found = false;
    for (uint32_t i = 0U; !found && i + 1U < path->count; ++i) {
        found = (bool)(path->stops[i].layer == path->stops[i + 1U].layer
                       && touches_part(m, net, &path->stops[i], pad, false));
    }
    return found;
}

bool cp_protect_comes_first(CpMeasure *m, uint32_t net, const CpProtectPath *path, uint32_t pad)
{
    bool found = cp_protect_goes_over(m, path, pad);
    for (uint32_t i = 0U; !found && i + 1U < path->count; ++i) {
        found = (bool)(path->stops[i].layer == path->stops[i + 1U].layer
                       && touches_part(m, net, &path->stops[i], pad, true));
    }
    return found;
}
