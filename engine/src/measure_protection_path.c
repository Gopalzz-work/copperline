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
 * person measures from there too. One track of each part between two stops, or CP_BOARD_NONE. */
typedef struct {
    uint32_t before;
    uint32_t after;
} Tracks;

/* The track that has the middle of the part of the path from stop i. The best one has the
 * smallest distance from its middle line to both ends. */
static uint32_t track_of(const CpMeasure *m, uint32_t net, const CpGeomStop *stop)
{
    const CpBoardNet *record = &m->index->nets[net];
    const CpGeomSide part = {stop[0].at, stop[1].at};
    const CpBoardPoint middle = cp_geom_at(part, 0.5);
    uint32_t best = CP_BOARD_NONE;
    int64_t nearest = INT64_MAX;
    for (uint32_t i = 0U; stop[0].layer == stop[1].layer && i < record->track_count; ++i) {
        const uint32_t track =
            m->index->net_items[record->first_item + record->pad_count + i].index;
        const CpBoardSegment *segment = &m->index->tracks[track];
        const CpBoardPoint points[2] = {segment->start, segment->end};
        const CpGeomShape line = {points, 2U, segment->width / 2, false};
        int64_t depths[3] = {-1, -1, -1};
        if (segment->layer != (CpBoardLayer)stop[0].layer || segment->arc
            || !cp_measure_box_has(segment->box, middle)
            || cp_geom_depth(&line, middle, &depths[0]) != CP_GEOM_OK || depths[0] < 0
            || cp_geom_depth(&line, stop[0].at, &depths[1]) != CP_GEOM_OK
            || cp_geom_depth(&line, stop[1].at, &depths[2]) != CP_GEOM_OK) {
            continue;
        }
        const int64_t from_middle = segment->width - depths[1] - depths[2];
        if (from_middle < nearest) {
            nearest = from_middle;
            best = track;
        }
    }
    return best;
}

/* The point of the middle line of a track that is nearest to a point, or to the middle line of
 * another track. */
static CpBoardPoint nearest_point(const CpMeasure *m, uint32_t track, const CpGeomShape *to)
{
    const CpBoardSegment *segment = &m->index->tracks[track];
    const CpBoardPoint points[2] = {segment->start, segment->end};
    const CpGeomShape line = {points, 2U, 0, false};
    CpGeomGap gap = {0, points[0], points[0]};
    (void)cp_geom_distance(&line, to, &gap);
    return gap.from;
}

static CpBoardPoint middle_stop(const CpMeasure *m, Tracks tracks, CpBoardPoint at)
{
    const CpGeomShape point = {&at, 1U, 0, false};
    const uint32_t track = tracks.before != CP_BOARD_NONE ? tracks.before : tracks.after;
    if (track == CP_BOARD_NONE) {
        return at;
    }
    if (tracks.after == CP_BOARD_NONE || tracks.after == track) {
        return nearest_point(m, track, &point);
    }
    const CpBoardSegment *next = &m->index->tracks[tracks.after];
    const CpBoardPoint points[2] = {next->start, next->end};
    const CpGeomShape line = {points, 2U, 0, false};
    return nearest_point(m, track, &line);
}

void cp_protect_keep_path(CpMeasure *m, uint32_t net, uint32_t count)
{
    Tracks tracks = {CP_BOARD_NONE, CP_BOARD_NONE};
    for (uint32_t i = 0U; i < count; ++i) {
        tracks.before = tracks.after;
        tracks.after = i + 1U < count ? track_of(m, net, &m->stops[i]) : CP_BOARD_NONE;
        m->kept[i].at = middle_stop(m, tracks, m->stops[i].at);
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

bool cp_protect_touches_trace(CpMeasure *m, uint32_t net, const CpProtectPath *path,
                              uint32_t pad)
{
    for (uint32_t i = 0U; i + 1U < path->count; ++i) {
        const uint32_t track = track_of(m, net, &path->stops[i]);
        const CpBoardPoint points[2] = {path->stops[i].at, path->stops[i + 1U].at};
        const CpGeomShape line = {
            points, 2U, track != CP_BOARD_NONE ? m->index->tracks[track].width / 2 : 0, false};
        if (path->stops[i].layer == path->stops[i + 1U].layer
            && touches(m, &line, (CpBoardLayer)path->stops[i].layer, pad)) {
            return true;
        }
    }
    return false;
}
