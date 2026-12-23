#include "measure_current.h"
#include <math.h>

/* The narrowest place of a way: the object there, the width and its error.
 *
 * The width of a neck in a mesh has the errors of geom.h. A person gives a track the same
 * width as the limit, and an error would then hide the result. So if the two edges of one
 * track are the neck, the result is the width of the track from the file. */

enum {
    /* The edges of one track in a mesh: the error of two curved edges and two corners. A step
     * between two tracks that is smaller than this does not show. */
    SAME = 2 * CP_GEOM_ROUND_ERROR_NM + 2 * CP_GEOM_GRID_ERROR_NM,
    /* The positions beside a pad are this much farther from its edge: see
     * cp_geom_board_exits. */
    BESIDE = 3,
    /* The ends of a line through a track are this much outside of it. This is more than the
     * error of an edge. */
    OUTSIDE = 3000
};

CpBoardPoint cp_measure_middle(CpBoardPoint one, CpBoardPoint two)
{
    const CpBoardPoint middle = {(int32_t)(((int64_t)one.x + two.x) / 2),
                                 (int32_t)(((int64_t)one.y + two.y) / 2)};
    return middle;
}

/* ---- The copper of an end ----------------------------------------------------------------- */

/* Put the copper of all pads of an end on this layer into CpMeasure.others. */
static bool read_end(CpMeasure *m, uint32_t end, CpBoardLayer layer)
{
    cp_geom_shapes_clear(&m->others);
    for (uint32_t pad = 0U; cp_measure_end_next(m, &m->passages.ends[end], &pad); ++pad) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
        if (!cp_measure_trial_shapes(m, ref, layer, &m->others)) {
            return false;
        }
    }
    return true;
}

static bool has_point(CpBoardBox box, CpBoardPoint at)
{
    return (bool)((int64_t)at.x >= (int64_t)box.min.x - (int64_t)SAME
                  && (int64_t)at.x <= (int64_t)box.max.x + (int64_t)SAME
                  && (int64_t)at.y >= (int64_t)box.min.y - (int64_t)SAME
                  && (int64_t)at.y <= (int64_t)box.max.y + (int64_t)SAME);
}

/* The point is in the box around one of the pads. A net can have hundreds of ends, and this
 * is faster than their copper. */
static bool is_near_end(const CpMeasure *m, uint32_t end, CpBoardPoint at)
{
    for (uint32_t pad = 0U; cp_measure_end_next(m, &m->passages.ends[end], &pad); ++pad) {
        const CpBoardRef ref = {CP_BOARD_KIND_PAD, pad};
        CpBoardBox box;
        if (cp_measure_trial_box(m, ref, &box) && has_point(box, at)) {
            return true;
        }
    }
    return false;
}

bool cp_measure_in_end(CpMeasure *m, uint32_t end, CpBoardLayer layer, CpBoardPoint at)
{
    if (!is_near_end(m, end, at) || !read_end(m, end, layer)) {
        return false;
    }
    for (uint32_t i = 0U; i < m->others.shape_count; ++i) {
        int64_t depth = -1;
        if (cp_geom_depth(&m->others.shapes[i], at, &depth) == CP_GEOM_OK
            && depth >= -(int64_t)SAME) {
            return true;
        }
    }
    return false;
}

bool cp_measure_touches_end(CpMeasure *m, uint32_t end, CpBoardLayer layer, CpGeomSide line)
{
    const CpBoardPoint points[2] = {line.from, line.to};
    const CpGeomShape shape = {points, 2U, 0, false};
    if (!read_end(m, end, layer)) {
        return true;
    }
    for (uint32_t i = 0U; i < m->others.shape_count; ++i) {
        CpGeomGap gap = {0, {0, 0}, {0, 0}};
        if (cp_geom_distance(&shape, &m->others.shapes[i], &gap) != CP_GEOM_OK
            || gap.distance == 0) {
            return true;
        }
    }
    return false;
}

/* ---- One track --------------------------------------------------------------------------- */

static bool is_near(int64_t value, int64_t other)
{
    return (bool)(value - other <= (int64_t)SAME && other - value <= (int64_t)SAME);
}

static bool depth_is(const CpGeomShape *shape, CpBoardPoint at, int64_t wanted)
{
    int64_t depth = 0;
    return (bool)(cp_geom_depth(shape, at, &depth) == CP_GEOM_OK && is_near(depth, wanted));
}

/* Both side lines of a straight track go into the pads in CpMeasure.others. */
static bool enters_pad(const CpMeasure *m, const CpBoardSegment *track, int32_t width)
{
    const double x = (double)track->end.x - (double)track->start.x;
    const double y = (double)track->end.y - (double)track->start.y;
    const double length = sqrt(x * x + y * y);
    if (track->arc || !(length > 0.0)) {
        return false;
    }
    const double part = 0.5 * (double)width / length;
    for (int side = -1; side <= 1; side += 2) {
        const CpBoardPoint by = {(int32_t)lround(-y * part * (double)side),
                                 (int32_t)lround(x * part * (double)side)};
        const CpBoardPoint ends[2] = {cp_measure_moved(track->start, by),
                                      cp_measure_moved(track->end, by)};
        const CpGeomShape line = {ends, 2U, 0, false};
        bool touches = false;
        for (uint32_t i = 0U; i < m->others.shape_count; ++i) {
            CpGeomGap gap = {0, {0, 0}, {0, 0}};
            touches = (bool)(touches || (cp_geom_distance(&line, &m->others.shapes[i], &gap)
                                         == CP_GEOM_OK && gap.distance == 0));
        }
        if (!touches) {
            return false;
        }
    }
    return true;
}

bool cp_measure_track_section(CpMeasure *m, CpBoardRef track, uint32_t eighths,
                              CpBoardPoint line[2])
{
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_measure_trial_shapes(m, track, m->index->tracks[track.index].layer, &m->shapes)
        || m->shapes.shape_count != 1U || m->shapes.shapes[0].count < 2U) {
        return false;
    }
    /* An arc is a line with many points. */
    const CpGeomShape *shape = &m->shapes.shapes[0];
    const double part = 0.125 * (double)eighths * (double)(shape->count - 1U);
    const uint32_t first = (uint32_t)floor(part);
    const CpBoardPoint start = shape->points[first];
    const CpBoardPoint end = shape->points[first + 1U];
    const double x = (double)end.x - (double)start.x;
    const double y = (double)end.y - (double)start.y;
    const double length = sqrt(x * x + y * y);
    if (!(length > 0.0)) {
        return false;
    }
    const double along = part - (double)first;
    const double side = ((double)shape->radius + (double)OUTSIDE) / length;
    const CpBoardPoint by = {(int32_t)lround(-y * side), (int32_t)lround(x * side)};
    const CpBoardPoint back = {(int32_t)lround(y * side), (int32_t)lround(-x * side)};
    const CpBoardPoint to = {(int32_t)lround(x * along), (int32_t)lround(y * along)};
    line[0] = cp_measure_moved(cp_measure_moved(start, to), by);
    line[1] = cp_measure_moved(cp_measure_moved(start, to), back);
    return true;
}

/* The two points of the neck are on opposite edges of this track, or the complete width of
 * the track goes into the pad. The shape of the track is the last one in the list. */
static bool is_track_neck(const CpMeasure *m, const CpMeasureNeck *neck,
                          const CpBoardSegment *track, const CpGeomShape *shape)
{
    if (neck->end != CP_BOARD_NONE) {
        int64_t depth = -1;
        return (bool)(cp_geom_depth(shape, neck->from, &depth) == CP_GEOM_OK && depth >= 0
                      && enters_pad(m, track, shape->radius * 2));
    }
    return (bool)(depth_is(shape, neck->from, 0) && depth_is(shape, neck->to, 0)
                  && depth_is(shape, cp_measure_middle(neck->from, neck->to), shape->radius));
}

static bool find_track(CpMeasure *m, uint32_t net, const CpMeasureNeck *neck,
                       CpMeasureNarrowest *narrow)
{
    const CpBoardNet *record = &m->index->nets[net];
    const uint32_t first = record->first_item + record->pad_count;
    for (uint32_t i = first; i < first + record->track_count; ++i) {
        const CpBoardRef ref = m->index->net_items[i];
        const CpBoardSegment *track = &m->index->tracks[ref.index];
        const int32_t width = cp_measure_trial_width(m, ref.index);
        cp_geom_shapes_clear(&m->shapes);
        if (track->layer != neck->layer || !is_near((int64_t)llround(neck->width), width)) {
            continue;
        }
        if (!cp_measure_trial_shapes(m, ref, neck->layer, &m->shapes)) {
            return false;
        }
        if (m->shapes.shape_count > 0U && is_track_neck(m, neck, track, &m->shapes.shapes[0])) {
            narrow->object = ref;
            narrow->track = true;
            narrow->width = width;
            narrow->error = 0;
            return true;
        }
    }
    return true;
}

/* ---- The error --------------------------------------------------------------------------- */

/* The edges at one point of a neck. */
typedef struct {
    CpBoardPoint at;
    bool contact; /* The point is in the middle of a contact: see all copper at it. */
    uint32_t edges;
    bool curved;
    double radius; /* The smallest one of the curved edges. */
} Corner;

static double distance_of(CpBoardPoint one, CpBoardPoint two)
{
    const double x = (double)two.x - (double)one.x;
    const double y = (double)two.y - (double)one.y;
    return sqrt(x * x + y * y);
}

/* The point is beside the straight part of a track or of an oval pad. */
static bool is_beside(const CpGeomShape *shape, CpBoardPoint at)
{
    if (shape->count != 2U || shape->filled) {
        return false;
    }
    const double x = (double)shape->points[1].x - (double)shape->points[0].x;
    const double y = (double)shape->points[1].y - (double)shape->points[0].y;
    const double along = ((double)at.x - (double)shape->points[0].x) * x
        + ((double)at.y - (double)shape->points[0].y) * y;
    return (bool)(along > 0.0 && along < x * x + y * y);
}

/* The radius of the outer edge of a shape: that of its ends, or that of an arc. */
static double radius_of(const CpGeomShape *shape)
{
    if (shape->filled || shape->count <= 2U) {
        return (double)shape->radius;
    }
    const CpBoardPoint start = shape->points[0];
    const CpBoardPoint middle = shape->points[shape->count / 2U];
    const CpBoardPoint end = shape->points[shape->count - 1U];
    const double sides[3] = {distance_of(start, middle), distance_of(middle, end),
                             distance_of(end, start)};
    const double x[2] = {(double)middle.x - (double)start.x, (double)end.x - (double)start.x};
    const double y[2] = {(double)middle.y - (double)start.y, (double)end.y - (double)start.y};
    const double area = fabs(x[0] * y[1] - y[0] * x[1]);
    const double most = (double)CP_GEOM_MAX_RADIUS_NM;
    return area > 0.0 ? fmin(sides[0] * sides[1] * sides[2] / (2.0 * area), most)
            + (double)shape->radius : most;
}

static void add_edges(const CpGeomShapes *list, Corner *corner)
{
    for (uint32_t i = 0U; i < list->shape_count; ++i) {
        const CpGeomShape *shape = &list->shapes[i];
        int64_t depth = 0;
        if (cp_geom_depth(shape, corner->at, &depth) != CP_GEOM_OK
            || !(is_near(depth, 0) || (corner->contact && depth > 0))) {
            continue;
        }
        corner->edges++;
        if (shape->radius > 0 && (corner->contact || !is_beside(shape, corner->at))) {
            const double radius = radius_of(shape);
            corner->radius = corner->curved ? fmin(corner->radius, radius) : radius;
            corner->curved = true;
        }
    }
}

/* Add an object of the net if one of the two points is on its edge. */
static bool look_at_object(CpMeasure *m, CpBoardRef ref, const CpMeasureNeck *neck,
                           Corner corners[2], CpMeasureNarrowest *narrow)
{
    CpBoardBox box;
    if (!cp_measure_trial_box(m, ref, &box)
        || (!has_point(box, corners[0].at) && !has_point(box, corners[1].at))) {
        return true;
    }
    cp_geom_shapes_clear(&m->shapes);
    if (!cp_measure_trial_shapes(m, ref, neck->layer, &m->shapes)) {
        return false;
    }
    const uint32_t before = corners[0].edges + corners[1].edges;
    add_edges(&m->shapes, &corners[0]);
    add_edges(&m->shapes, &corners[1]);
    /* The pads come first. A track or a zone says more about the place. */
    if (corners[0].edges + corners[1].edges > before
        && (narrow->object.kind == CP_BOARD_KIND_NONE
            || narrow->object.kind == CP_BOARD_KIND_PAD
            || narrow->object.kind == CP_BOARD_KIND_VIA)) {
        narrow->object = ref;
    }
    return true;
}

static double corner_error(const Corner *corner)
{
    const double round = (double)CP_GEOM_ROUND_ERROR_NM;
    const double grid = (double)CP_GEOM_GRID_ERROR_NM;
    if (!corner->curved) {
        return grid;
    }
    return corner->edges > 1U ? grid + 2.0 * sqrt(round * corner->radius) : grid + round;
}

/* See the list of the errors in geom.h. Two points where the same two edges cross can both
 * move far. The two ends of a contact are always such points. */
static int64_t neck_error(const CpMeasureNeck *neck, const Corner corners[2])
{
    const double round = (double)CP_GEOM_ROUND_ERROR_NM;
    const double radius = fmin(corners[0].curved ? corners[0].radius : corners[1].radius,
                               corners[1].curved ? corners[1].radius : corners[0].radius);
    const double both = 8.0 * round * radius / fmax(neck->width, 1.0);
    if (neck->end != CP_BOARD_NONE) {
        return 2 * (int64_t)CP_GEOM_GRID_ERROR_NM + (int64_t)ceil((double)BESIDE * both);
    }
    double error = corner_error(&corners[0]) + corner_error(&corners[1]);
    if (corners[0].curved && corners[0].edges > 1U && corners[1].curved
        && corners[1].edges > 1U) {
        error = fmax(error, both);
    }
    return (int64_t)ceil(error);
}

bool cp_measure_look_at_neck(CpMeasure *m, uint32_t net, const CpMeasureNeck *neck,
                             CpMeasureNarrowest *narrow)
{
    const CpBoardNet *record = &m->index->nets[net];
    const bool contact = (bool)(neck->end != CP_BOARD_NONE);
    Corner corners[2] = {{.at = neck->from, .contact = contact},
                         {.at = neck->to, .contact = contact}};
    const CpMeasureNarrowest none = {(int64_t)llround(neck->width), 0, {CP_BOARD_KIND_NONE, 0U},
                                  false};
    *narrow = none;
    if ((contact && !read_end(m, neck->end, neck->layer))
        || !find_track(m, net, neck, narrow)) {
        return false;
    }
    if (narrow->track) {
        return true;
    }
    for (uint32_t i = 0U; i < record->item_count; ++i) {
        if (!look_at_object(m, m->index->net_items[record->first_item + i], neck, corners,
                            narrow)) {
            return false;
        }
    }
    narrow->error = neck_error(neck, corners);
    return true;
}
